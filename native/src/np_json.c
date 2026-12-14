#include "np_json.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const char *src;
    size_t len;
    size_t pos;
    int depth;
} parser_t;

static void skip_ws(parser_t *p) {
    while (p->pos < p->len) {
        unsigned char c = (unsigned char)p->src[p->pos];
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            p->pos++;
        } else {
            break;
        }
    }
}

static np_json_val *alloc_val(np_json_type t) {
    np_json_val *v = (np_json_val *)calloc(1, sizeof(np_json_val));
    if (v) v->type = t;
    return v;
}

static int hex_digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

static bool parse_hex4(parser_t *p, unsigned int *out) {
    if (p->pos + 4 > p->len) return false;
    unsigned int v = 0;
    for (int i = 0; i < 4; i++) {
        int d = hex_digit(p->src[p->pos + i]);
        if (d < 0) return false;
        v = (v << 4) | (unsigned int)d;
    }
    p->pos += 4;
    *out = v;
    return true;
}

static bool append_byte(char **buf, size_t *len, size_t *cap, char b) {
    if (*len + 2 > *cap) {
        size_t ncap = (*cap == 0) ? 32 : (*cap * 2);
        char *nb = (char *)realloc(*buf, ncap);
        if (!nb) return false;
        *buf = nb;
        *cap = ncap;
    }
    (*buf)[(*len)++] = b;
    (*buf)[*len] = '\0';
    return true;
}

static bool append_utf8(char **buf, size_t *len, size_t *cap, unsigned int cp) {
    if (cp <= 0x7F) {
        return append_byte(buf, len, cap, (char)cp);
    } else if (cp <= 0x7FF) {
        return append_byte(buf, len, cap, (char)(0xC0 | ((cp >> 6) & 0x1F))) &&
               append_byte(buf, len, cap, (char)(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
        return append_byte(buf, len, cap, (char)(0xE0 | ((cp >> 12) & 0x0F))) &&
               append_byte(buf, len, cap, (char)(0x80 | ((cp >> 6) & 0x3F))) &&
               append_byte(buf, len, cap, (char)(0x80 | (cp & 0x3F)));
    } else if (cp <= 0x10FFFF) {
        return append_byte(buf, len, cap, (char)(0xF0 | ((cp >> 18) & 0x07))) &&
               append_byte(buf, len, cap, (char)(0x80 | ((cp >> 12) & 0x3F))) &&
               append_byte(buf, len, cap, (char)(0x80 | ((cp >> 6) & 0x3F))) &&
               append_byte(buf, len, cap, (char)(0x80 | (cp & 0x3F)));
    }
    return false;
}

static char *parse_raw_string(parser_t *p, size_t *out_len) {
    if (p->pos >= p->len || p->src[p->pos] != '"') return NULL;
    p->pos++;

    char *buf = (char *)malloc(32);
    if (!buf) return NULL;
    size_t len = 0, cap = 32;
    buf[0] = '\0';

    while (p->pos < p->len) {
        char c = p->src[p->pos++];
        if (c == '"') {
            if (out_len) *out_len = len;
            return buf;
        }
        if (c == '\\') {
            if (p->pos >= p->len) { free(buf); return NULL; }
            char e = p->src[p->pos++];
            switch (e) {
                case '"':  if (!append_byte(&buf, &len, &cap, '"'))  goto fail; break;
                case '\\': if (!append_byte(&buf, &len, &cap, '\\')) goto fail; break;
                case '/':  if (!append_byte(&buf, &len, &cap, '/'))  goto fail; break;
                case 'b':  if (!append_byte(&buf, &len, &cap, '\b')) goto fail; break;
                case 'f':  if (!append_byte(&buf, &len, &cap, '\f')) goto fail; break;
                case 'n':  if (!append_byte(&buf, &len, &cap, '\n')) goto fail; break;
                case 'r':  if (!append_byte(&buf, &len, &cap, '\r')) goto fail; break;
                case 't':  if (!append_byte(&buf, &len, &cap, '\t')) goto fail; break;
                case 'u': {
                    unsigned int cp = 0;
                    if (!parse_hex4(p, &cp)) goto fail;
                    if (cp >= 0xD800 && cp <= 0xDBFF) {
                        if (p->pos + 2 <= p->len && p->src[p->pos] == '\\' && p->src[p->pos + 1] == 'u') {
                            p->pos += 2;
                            unsigned int lo = 0;
                            if (!parse_hex4(p, &lo)) goto fail;
                            if (lo >= 0xDC00 && lo <= 0xDFFF) {
                                cp = 0x10000 + (((cp - 0xD800) << 10) | (lo - 0xDC00));
                            }
                        }
                    }
                    if (!append_utf8(&buf, &len, &cap, cp)) goto fail;
                    break;
                }
                default:
                    goto fail;
            }
        } else {
            if (!append_byte(&buf, &len, &cap, c)) goto fail;
        }
    }

fail:
    free(buf);
    return NULL;
}

static np_json_val *parse_value(parser_t *p);

static np_json_val *parse_array(parser_t *p) {
    p->pos++; /* '[' */
    np_json_val *v = alloc_val(NP_JSON_ARRAY);
    if (!v) return NULL;

    skip_ws(p);
    if (p->pos < p->len && p->src[p->pos] == ']') {
        p->pos++;
        return v;
    }

    size_t cap = 0;
    while (p->pos < p->len) {
        skip_ws(p);
        np_json_val *item = parse_value(p);
        if (!item) { np_json_free(v); return NULL; }

        if (v->u.arr.count >= cap) {
            size_t ncap = (cap == 0) ? 8 : cap * 2;
            np_json_val **ni = (np_json_val **)realloc(v->u.arr.items, ncap * sizeof(np_json_val *));
            if (!ni) { np_json_free(item); np_json_free(v); return NULL; }
            v->u.arr.items = ni;
            cap = ncap;
        }
        v->u.arr.items[v->u.arr.count++] = item;

        skip_ws(p);
        if (p->pos < p->len && p->src[p->pos] == ',') {
            p->pos++;
            continue;
        }
        if (p->pos < p->len && p->src[p->pos] == ']') {
            p->pos++;
            return v;
        }
        break;
    }

    np_json_free(v);
    return NULL;
}

static np_json_val *parse_object(parser_t *p) {
    p->pos++; /* '{' */
    np_json_val *v = alloc_val(NP_JSON_OBJECT);
    if (!v) return NULL;

    skip_ws(p);
    if (p->pos < p->len && p->src[p->pos] == '}') {
        p->pos++;
        return v;
    }

    size_t cap = 0;
    while (p->pos < p->len) {
        skip_ws(p);
        char *key = parse_raw_string(p, NULL);
        if (!key) { np_json_free(v); return NULL; }

        skip_ws(p);
        if (p->pos >= p->len || p->src[p->pos] != ':') {
            free(key);
            np_json_free(v);
            return NULL;
        }
        p->pos++;

        skip_ws(p);
        np_json_val *val = parse_value(p);
        if (!val) {
            free(key);
            np_json_free(v);
            return NULL;
        }

        if (v->u.obj.count >= cap) {
            size_t ncap = (cap == 0) ? 8 : cap * 2;
            np_json_kv *ne = (np_json_kv *)realloc(v->u.obj.entries, ncap * sizeof(np_json_kv));
            if (!ne) {
                free(key);
                np_json_free(val);
                np_json_free(v);
                return NULL;
            }
            v->u.obj.entries = ne;
            cap = ncap;
        }
        v->u.obj.entries[v->u.obj.count].key = key;
        v->u.obj.entries[v->u.obj.count].val = val;
        v->u.obj.count++;

        skip_ws(p);
        if (p->pos < p->len && p->src[p->pos] == ',') {
            p->pos++;
            continue;
        }
        if (p->pos < p->len && p->src[p->pos] == '}') {
            p->pos++;
            return v;
        }
        break;
    }

    np_json_free(v);
    return NULL;
}

static np_json_val *parse_number(parser_t *p) {
    size_t start = p->pos;
    if (p->pos < p->len && p->src[p->pos] == '-') p->pos++;
    while (p->pos < p->len && isdigit((unsigned char)p->src[p->pos])) p->pos++;
    if (p->pos < p->len && p->src[p->pos] == '.') {
        p->pos++;
        while (p->pos < p->len && isdigit((unsigned char)p->src[p->pos])) p->pos++;
    }
    if (p->pos < p->len && (p->src[p->pos] == 'e' || p->src[p->pos] == 'E')) {
        p->pos++;
        if (p->pos < p->len && (p->src[p->pos] == '+' || p->src[p->pos] == '-')) p->pos++;
        while (p->pos < p->len && isdigit((unsigned char)p->src[p->pos])) p->pos++;
    }
    size_t nlen = p->pos - start;
    if (nlen == 0 || nlen >= 64) return NULL;
    char tmp[64];
    memcpy(tmp, p->src + start, nlen);
    tmp[nlen] = '\0';

    char *endptr = NULL;
    double d = strtod(tmp, &endptr);
    if (endptr != tmp + nlen) return NULL;

    np_json_val *v = alloc_val(NP_JSON_NUMBER);
    if (v) v->u.num = d;
    return v;
}

static np_json_val *parse_value(parser_t *p) {
    if (p->depth > 64) return NULL;
    skip_ws(p);
    if (p->pos >= p->len) return NULL;

    char c = p->src[p->pos];
    if (c == '{') {
        p->depth++;
        np_json_val *v = parse_object(p);
        p->depth--;
        return v;
    }
    if (c == '[') {
        p->depth++;
        np_json_val *v = parse_array(p);
        p->depth--;
        return v;
    }
    if (c == '"') {
        size_t slen = 0;
        char *s = parse_raw_string(p, &slen);
        if (!s) return NULL;
        np_json_val *v = alloc_val(NP_JSON_STRING);
        if (!v) { free(s); return NULL; }
        v->u.str.ptr = s;
        v->u.str.len = slen;
        return v;
    }
    if (c == 't' && p->pos + 4 <= p->len && memcmp(p->src + p->pos, "true", 4) == 0) {
        p->pos += 4;
        np_json_val *v = alloc_val(NP_JSON_BOOL);
        if (v) v->u.b = true;
        return v;
    }
    if (c == 'f' && p->pos + 5 <= p->len && memcmp(p->src + p->pos, "false", 5) == 0) {
        p->pos += 5;
        np_json_val *v = alloc_val(NP_JSON_BOOL);
        if (v) v->u.b = false;
        return v;
    }
    if (c == 'n' && p->pos + 4 <= p->len && memcmp(p->src + p->pos, "null", 4) == 0) {
        p->pos += 4;
        return alloc_val(NP_JSON_NULL);
    }
    if (c == '-' || isdigit((unsigned char)c)) {
        return parse_number(p);
    }
    return NULL;
}

np_json_val *np_json_parse(const char *src, size_t len) {
    if (!src) return NULL;
    if (len == 0) len = strlen(src);
    parser_t p = { src, len, 0, 0 };
    np_json_val *v = parse_value(&p);
    return v;
}

void np_json_free(np_json_val *v) {
    if (!v) return;
    switch (v->type) {
        case NP_JSON_STRING:
            free(v->u.str.ptr);
            break;
        case NP_JSON_ARRAY:
            for (size_t i = 0; i < v->u.arr.count; i++) {
                np_json_free(v->u.arr.items[i]);
            }
            free(v->u.arr.items);
            break;
        case NP_JSON_OBJECT:
            for (size_t i = 0; i < v->u.obj.count; i++) {
                free(v->u.obj.entries[i].key);
                np_json_free(v->u.obj.entries[i].val);
            }
            free(v->u.obj.entries);
            break;
        default:
            break;
    }
    free(v);
}

const np_json_val *np_json_obj_get(const np_json_val *obj, const char *key) {
    if (!obj || obj->type != NP_JSON_OBJECT || !key) return NULL;
    for (size_t i = 0; i < obj->u.obj.count; i++) {
        if (strcmp(obj->u.obj.entries[i].key, key) == 0) {
            return obj->u.obj.entries[i].val;
        }
    }
    return NULL;
}

const char *np_json_as_str(const np_json_val *v, const char *fallback) {
    if (!v || v->type != NP_JSON_STRING || !v->u.str.ptr) return fallback;
    return v->u.str.ptr;
}

double np_json_as_num(const np_json_val *v, double fallback) {
    if (!v || v->type != NP_JSON_NUMBER) return fallback;
    return v->u.num;
}

bool np_json_as_bool(const np_json_val *v, bool fallback) {
    if (!v || v->type != NP_JSON_BOOL) return fallback;
    return v->u.b;
}
