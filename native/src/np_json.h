#ifndef NP_JSON_H
#define NP_JSON_H

#include <stdbool.h>
#include <stddef.h>

typedef enum {
    NP_JSON_NULL = 0,
    NP_JSON_BOOL,
    NP_JSON_NUMBER,
    NP_JSON_STRING,
    NP_JSON_ARRAY,
    NP_JSON_OBJECT
} np_json_type;

typedef struct np_json_val np_json_val;

typedef struct {
    char *key;
    np_json_val *val;
} np_json_kv;

struct np_json_val {
    np_json_type type;
    union {
        bool b;
        double num;
        struct {
            char *ptr;
            size_t len;
        } str;
        struct {
            np_json_val **items;
            size_t count;
        } arr;
        struct {
            np_json_kv *entries;
            size_t count;
        } obj;
    } u;
};

np_json_val *np_json_parse(const char *src, size_t len);
void np_json_free(np_json_val *v);

const np_json_val *np_json_obj_get(const np_json_val *obj, const char *key);
const char *np_json_as_str(const np_json_val *v, const char *fallback);
double np_json_as_num(const np_json_val *v, double fallback);
bool np_json_as_bool(const np_json_val *v, bool fallback);

#endif
