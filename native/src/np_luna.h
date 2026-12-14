#ifndef NP_LUNA_H
#define NP_LUNA_H

#include <stdbool.h>
#include <stddef.h>

typedef enum {
    NP_LUNA_REQ_STATE = 0,
    NP_LUNA_REQ_BACKDROPS,
    NP_LUNA_REQ_LAUNCH
} np_luna_req_kind;

typedef struct {
    np_luna_req_kind kind;
    bool ok;
    bool opened_store;
    char title[64];
    char *json_body;
    size_t json_len;
} np_luna_result;

typedef struct np_luna_ctx np_luna_ctx;

np_luna_ctx *np_luna_create(void);
void np_luna_destroy(np_luna_ctx *ctx);

bool np_luna_request_state(np_luna_ctx *ctx);
bool np_luna_request_backdrops(np_luna_ctx *ctx, bool force);
bool np_luna_request_launch(np_luna_ctx *ctx, const char *app_id, const char *title,
                            bool fallback_store, const char *store_query);

/* Non-blocking poll on main thread. Caller must free res->json_body if non-NULL. */
bool np_luna_poll(np_luna_ctx *ctx, np_luna_result *out);

#endif
