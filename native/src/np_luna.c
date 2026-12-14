#include "np_luna.h"
#include "np_json.h"

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#ifdef NP_PLATFORM_WEBOS
#include "np_ls2_abi.h"
#endif

#define LUNA_QUEUE_CAP 16

typedef struct {
    np_luna_req_kind kind;
    char uri[128];
    char payload[512];
    char fallback_uri[128];
    char fallback_payload[512];
    char title[64];
    bool opened_store;
} luna_job;

struct np_luna_ctx {
    pthread_t worker;
    pthread_mutex_t mu;
    pthread_cond_t cv;
    bool stop;

    luna_job jobs[LUNA_QUEUE_CAP];
    int job_head;
    int job_tail;
    int job_count;

    np_luna_result results[LUNA_QUEUE_CAP];
    int res_head;
    int res_tail;
    int res_count;

#ifdef NP_PLATFORM_WEBOS
    GMainContext *gctx;
    GMainLoop *gloop;
    LSHandle *ls;
    bool use_ls2;
#endif
};

static void json_escape(const char *src, char *dst, size_t dst_sz) {
    size_t o = 0;
    if (!dst || dst_sz == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    for (const char *p = src; *p && o + 2 < dst_sz; p++) {
        if (*p == '"' || *p == '\\') {
            if (o + 3 >= dst_sz) break;
            dst[o++] = '\\';
            dst[o++] = *p;
        } else if ((unsigned char)*p >= 0x20) {
            dst[o++] = *p;
        }
    }
    dst[o] = '\0';
}

static void push_result(np_luna_ctx *ctx, const luna_job *job, char *body, size_t len) {
    np_luna_result res;
    memset(&res, 0, sizeof(res));
    res.kind = job->kind;
    strncpy(res.title, job->title, sizeof(res.title) - 1);
    res.json_body = body;
    res.json_len = len;
    res.opened_store = job->opened_store;

    if (body && len > 0) {
        np_json_val *root = np_json_parse(body, len);
        if (root && root->type == NP_JSON_OBJECT) {
            res.ok = np_json_as_bool(np_json_obj_get(root, "returnValue"), false);
            if (!res.opened_store) {
                res.opened_store = np_json_as_bool(np_json_obj_get(root, "openedStore"), false);
            }
        }
        np_json_free(root);
    }

    pthread_mutex_lock(&ctx->mu);
    if (ctx->res_count < LUNA_QUEUE_CAP) {
        ctx->results[ctx->res_tail] = res;
        ctx->res_tail = (ctx->res_tail + 1) % LUNA_QUEUE_CAP;
        ctx->res_count++;
    } else {
        free(res.json_body);
    }
    pthread_mutex_unlock(&ctx->mu);
}

/* Fallback IPC: fork + exec luna-send-pub (or luna-send) without invoking a shell. */
static const char *find_luna_send_bin(void) {
    if (access("/usr/bin/luna-send-pub", X_OK) == 0) return "/usr/bin/luna-send-pub";
    if (access("/usr/bin/luna-send", X_OK) == 0) return "/usr/bin/luna-send";
    return NULL;
}

static char *exec_luna_send(const char *uri, const char *payload, size_t *out_len) {
    if (out_len) *out_len = 0;
    const char *bin = find_luna_send_bin();
    if (!bin) {
        return NULL;
    }

    int pipefd[2];
    if (pipe(pipefd) != 0) return NULL;

    pid_t pid = fork();
    if (pid < 0) {
        close(pipefd[0]);
        close(pipefd[1]);
        return NULL;
    }

    if (pid == 0) {
        close(pipefd[0]);
        dup2(pipefd[1], STDOUT_FILENO);
        close(pipefd[1]);
        char *const argv[] = {
            (char *)bin,
            (char *)"-n",
            (char *)"1",
            (char *)uri,
            (char *)payload,
            NULL
        };
        execv(bin, argv);
        _exit(127);
    }

    close(pipefd[1]);
    size_t cap = 4096;
    size_t len = 0;
    char *buf = (char *)malloc(cap);
    if (!buf) {
        close(pipefd[0]);
        waitpid(pid, NULL, 0);
        return NULL;
    }

    for (;;) {
        if (len + 1024 >= cap) {
            if (cap >= 2 * 1024 * 1024) break;
            cap *= 2;
            char *nb = (char *)realloc(buf, cap);
            if (!nb) break;
            buf = nb;
        }
        ssize_t n = read(pipefd[0], buf + len, cap - len - 1);
        if (n > 0) {
            len += (size_t)n;
        } else if (n < 0 && errno == EINTR) {
            continue;
        } else {
            break;
        }
    }

    close(pipefd[0]);
    int status = 0;
    waitpid(pid, &status, 0);

    buf[len] = '\0';
    if (out_len) *out_len = len;
    return buf;
}

#ifdef NP_PLATFORM_WEBOS
typedef struct {
    np_luna_ctx *ctx;
    luna_job job;
    bool used_fallback;
} ls2_call_ctx;

static bool ls2_reply_cb(LSHandle *sh, LSMessage *reply, void *userdata) {
    ls2_call_ctx *cc = (ls2_call_ctx *)userdata;
    if (!cc) return true;

    const char *raw = reply ? LSMessageGetPayload(reply) : NULL;
    size_t len = raw ? strlen(raw) : 0;
    bool ok = false;
    if (raw && len > 0) {
        np_json_val *root = np_json_parse(raw, len);
        if (root && root->type == NP_JSON_OBJECT) {
            ok = np_json_as_bool(np_json_obj_get(root, "returnValue"), false);
        }
        np_json_free(root);
    }

    /* If direct applicationManager/launch was denied or failed, fall back to our elevated service */
    if (!ok && !cc->used_fallback && cc->job.fallback_uri[0]) {
        cc->used_fallback = true;
        LSError err;
        LSErrorInit(&err);
        if (LSCallOneReply(sh, cc->job.fallback_uri, cc->job.fallback_payload,
                           ls2_reply_cb, cc, NULL, &err)) {
            LSErrorFree(&err);
            return true;
        }
        LSErrorFree(&err);
    }

    char *copy = NULL;
    if (raw && len > 0) {
        copy = (char *)malloc(len + 1);
        if (copy) {
            memcpy(copy, raw, len + 1);
        } else {
            len = 0;
        }
    }
    push_result(cc->ctx, &cc->job, copy, len);
    free(cc);
    return true;
}

static int ls2_drain_jobs_cb(void *userdata) {
    np_luna_ctx *ctx = (np_luna_ctx *)userdata;
    for (;;) {
        pthread_mutex_lock(&ctx->mu);
        if (ctx->stop) {
            pthread_mutex_unlock(&ctx->mu);
            if (ctx->gloop) g_main_loop_quit(ctx->gloop);
            return 0;
        }
        if (ctx->job_count == 0) {
            pthread_mutex_unlock(&ctx->mu);
            return 0;
        }
        luna_job job = ctx->jobs[ctx->job_head];
        ctx->job_head = (ctx->job_head + 1) % LUNA_QUEUE_CAP;
        ctx->job_count--;
        pthread_mutex_unlock(&ctx->mu);

        ls2_call_ctx *cc = (ls2_call_ctx *)calloc(1, sizeof(ls2_call_ctx));
        if (!cc) continue;
        cc->ctx = ctx;
        cc->job = job;

        LSError err;
        LSErrorInit(&err);
        if (!LSCallOneReply(ctx->ls, job.uri, job.payload, ls2_reply_cb, cc, NULL, &err)) {
            LSErrorFree(&err);
            /* Try fallback URI via LS2, else exec_luna_send */
            if (job.fallback_uri[0]) {
                cc->used_fallback = true;
                LSErrorInit(&err);
                if (LSCallOneReply(ctx->ls, job.fallback_uri, job.fallback_payload,
                                   ls2_reply_cb, cc, NULL, &err)) {
                    LSErrorFree(&err);
                    continue;
                }
                LSErrorFree(&err);
            }
            size_t len = 0;
            const char *u = job.fallback_uri[0] ? job.fallback_uri : job.uri;
            const char *p = job.fallback_uri[0] ? job.fallback_payload : job.payload;
            char *body = exec_luna_send(u, p, &len);
            push_result(ctx, &job, body, len);
            free(cc);
        } else {
            LSErrorFree(&err);
        }
    }
}

static bool init_ls2_on_worker(np_luna_ctx *ctx) {
    LSError err;
    LSErrorInit(&err);

    char svc_name[64];
    snprintf(svc_name, sizeof(svc_name), "com.webosinc.launcher-%d", (int)getpid());

    LSHandle *sh = NULL;
    if (!LSRegisterApplicationService(svc_name, "com.webosinc.launcher", &sh, &err)) {
        LSErrorFree(&err);
        LSErrorInit(&err);
        if (!LSRegister(svc_name, &sh, &err)) {
            LSErrorFree(&err);
            return false;
        }
    }
    LSErrorFree(&err);

    GMainContext *gctx = g_main_context_new();
    GMainLoop *gloop = g_main_loop_new(gctx, 0);
    if (!gctx || !gloop) {
        if (gloop) g_main_loop_unref(gloop);
        if (gctx) g_main_context_unref(gctx);
        LSErrorInit(&err);
        LSUnregister(sh, &err);
        LSErrorFree(&err);
        return false;
    }

    LSErrorInit(&err);
    if (!LSGmainContextAttach(sh, gctx, &err)) {
        LSErrorFree(&err);
        g_main_loop_unref(gloop);
        g_main_context_unref(gctx);
        LSErrorInit(&err);
        LSUnregister(sh, &err);
        LSErrorFree(&err);
        return false;
    }
    LSErrorFree(&err);

    pthread_mutex_lock(&ctx->mu);
    ctx->ls = sh;
    ctx->gctx = gctx;
    ctx->gloop = gloop;
    ctx->use_ls2 = true;
    pthread_mutex_unlock(&ctx->mu);
    return true;
}
#endif

static void *worker_main(void *arg) {
    np_luna_ctx *ctx = (np_luna_ctx *)arg;

#ifdef NP_PLATFORM_WEBOS
    if (init_ls2_on_worker(ctx)) {
        /* Drain any jobs queued before worker finished LSRegister */
        g_main_context_invoke(ctx->gctx, ls2_drain_jobs_cb, ctx);
        g_main_loop_run(ctx->gloop);

        LSError err;
        LSErrorInit(&err);
        if (ctx->ls) LSUnregister(ctx->ls, &err);
        LSErrorFree(&err);
        g_main_loop_unref(ctx->gloop);
        g_main_context_unref(ctx->gctx);
        pthread_mutex_lock(&ctx->mu);
        ctx->ls = NULL;
        ctx->gloop = NULL;
        ctx->gctx = NULL;
        ctx->use_ls2 = false;
        pthread_mutex_unlock(&ctx->mu);
        return NULL;
    }
#endif

    for (;;) {
        pthread_mutex_lock(&ctx->mu);
        while (!ctx->stop && ctx->job_count == 0) {
            pthread_cond_wait(&ctx->cv, &ctx->mu);
        }
        if (ctx->stop) {
            pthread_mutex_unlock(&ctx->mu);
            break;
        }
        luna_job job = ctx->jobs[ctx->job_head];
        ctx->job_head = (ctx->job_head + 1) % LUNA_QUEUE_CAP;
        ctx->job_count--;
        pthread_mutex_unlock(&ctx->mu);

        size_t len = 0;
        const char *u = job.fallback_uri[0] ? job.fallback_uri : job.uri;
        const char *p = job.fallback_uri[0] ? job.fallback_payload : job.payload;
        char *body = exec_luna_send(u, p, &len);
        push_result(ctx, &job, body, len);
    }

    return NULL;
}

static bool enqueue_job(np_luna_ctx *ctx, const luna_job *job) {
    if (!ctx || !job) return false;
    pthread_mutex_lock(&ctx->mu);
    if (ctx->job_count >= LUNA_QUEUE_CAP) {
        pthread_mutex_unlock(&ctx->mu);
        return false;
    }
    ctx->jobs[ctx->job_tail] = *job;
    ctx->job_tail = (ctx->job_tail + 1) % LUNA_QUEUE_CAP;
    ctx->job_count++;
#ifdef NP_PLATFORM_WEBOS
    GMainContext *gctx = ctx->use_ls2 ? ctx->gctx : NULL;
#endif
    pthread_cond_signal(&ctx->cv);
    pthread_mutex_unlock(&ctx->mu);
#ifdef NP_PLATFORM_WEBOS
    if (gctx) {
        g_main_context_invoke(gctx, ls2_drain_jobs_cb, ctx);
    }
#endif
    return true;
}

np_luna_ctx *np_luna_create(void) {
    np_luna_ctx *ctx = (np_luna_ctx *)calloc(1, sizeof(np_luna_ctx));
    if (!ctx) return NULL;
    pthread_mutex_init(&ctx->mu, NULL);
    pthread_cond_init(&ctx->cv, NULL);
    if (pthread_create(&ctx->worker, NULL, worker_main, ctx) != 0) {
        pthread_cond_destroy(&ctx->cv);
        pthread_mutex_destroy(&ctx->mu);
        free(ctx);
        return NULL;
    }
    return ctx;
}

void np_luna_destroy(np_luna_ctx *ctx) {
    if (!ctx) return;
    pthread_mutex_lock(&ctx->mu);
    ctx->stop = true;
#ifdef NP_PLATFORM_WEBOS
    GMainContext *gctx = ctx->use_ls2 ? ctx->gctx : NULL;
#endif
    pthread_cond_broadcast(&ctx->cv);
    pthread_mutex_unlock(&ctx->mu);
#ifdef NP_PLATFORM_WEBOS
    if (gctx) {
        g_main_context_invoke(gctx, ls2_drain_jobs_cb, ctx);
    }
#endif
    pthread_join(ctx->worker, NULL);

    while (ctx->res_count > 0) {
        free(ctx->results[ctx->res_head].json_body);
        ctx->res_head = (ctx->res_head + 1) % LUNA_QUEUE_CAP;
        ctx->res_count--;
    }
    pthread_cond_destroy(&ctx->cv);
    pthread_mutex_destroy(&ctx->mu);
    free(ctx);
}

bool np_luna_request_state(np_luna_ctx *ctx) {
    luna_job j;
    memset(&j, 0, sizeof(j));
    j.kind = NP_LUNA_REQ_STATE;
    snprintf(j.uri, sizeof(j.uri), "luna://com.webosinc.launcher.service/state");
    snprintf(j.payload, sizeof(j.payload), "{}");
    return enqueue_job(ctx, &j);
}

bool np_luna_request_backdrops(np_luna_ctx *ctx, bool force) {
    luna_job j;
    memset(&j, 0, sizeof(j));
    j.kind = NP_LUNA_REQ_BACKDROPS;
    snprintf(j.uri, sizeof(j.uri), "luna://com.webosinc.launcher.service/backdrops");
    snprintf(j.payload, sizeof(j.payload), "{\"force\":%s}", force ? "true" : "false");
    return enqueue_job(ctx, &j);
}

bool np_luna_request_launch(np_luna_ctx *ctx, const char *app_id, const char *title,
                            bool fallback_store, const char *store_query) {
    if (!app_id || !app_id[0]) return false;
    char esc_id[192];
    char esc_q[128];
    json_escape(app_id, esc_id, sizeof(esc_id));
    json_escape(store_query ? store_query : "", esc_q, sizeof(esc_q));

    luna_job j;
    memset(&j, 0, sizeof(j));
    j.kind = NP_LUNA_REQ_LAUNCH;

    /* Primary path: direct LS2 call to SAM (~2ms, skips fork + Node.js service wake).
       Fallback path: elevated com.webosinc.launcher.service/launch. */
    snprintf(j.uri, sizeof(j.uri), "luna://com.webos.applicationManager/launch");
    snprintf(j.fallback_uri, sizeof(j.fallback_uri), "luna://com.webosinc.launcher.service/launch");

    if (fallback_store) {
        j.opened_store = true;
        if (esc_q[0]) {
            snprintf(j.payload, sizeof(j.payload),
                     "{\"id\":\"com.webos.app.discovery\",\"params\":{\"query\":\"%s\"}}",
                     esc_q);
        } else {
            snprintf(j.payload, sizeof(j.payload), "{\"id\":\"com.webos.app.discovery\"}");
        }
        snprintf(j.fallback_payload, sizeof(j.fallback_payload),
                 "{\"id\":\"%s\",\"fallbackStore\":true,\"storeQuery\":\"%s\"}",
                 esc_id, esc_q);
    } else {
        snprintf(j.payload, sizeof(j.payload), "{\"id\":\"%s\"}", esc_id);
        snprintf(j.fallback_payload, sizeof(j.fallback_payload), "{\"id\":\"%s\"}", esc_id);
    }

    if (title) strncpy(j.title, title, sizeof(j.title) - 1);
    return enqueue_job(ctx, &j);
}

bool np_luna_poll(np_luna_ctx *ctx, np_luna_result *out) {
    if (!ctx || !out) return false;
    pthread_mutex_lock(&ctx->mu);
    if (ctx->res_count == 0) {
        pthread_mutex_unlock(&ctx->mu);
        return false;
    }
    *out = ctx->results[ctx->res_head];
    ctx->res_head = (ctx->res_head + 1) % LUNA_QUEUE_CAP;
    ctx->res_count--;
    pthread_mutex_unlock(&ctx->mu);
    return true;
}
