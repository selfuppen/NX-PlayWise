#ifndef PTC_NET_JSON_H
#define PTC_NET_JSON_H

#include <stdarg.h>
#include <stdio.h>

#include "../common/protocol/json_view.h"

typedef struct {
    char *data;
    size_t capacity;
    size_t length;
    bool ok;
} PtcNetJson;

static inline PtcNetJson net_json_output(char *out, size_t size)
{
    if (size) *out = '\0';
    return (PtcNetJson){out, size, 0, size != 0};
}

static inline void net_json_text(PtcNetJson *out, const char *text, size_t length)
{
    if (!out->ok) return;
    if (length >= out->capacity - out->length) {
        out->data[0] = '\0';
        out->ok = false;
        return;
    }
    memcpy(out->data + out->length, text, length);
    out->length += length;
    out->data[out->length] = '\0';
}

static inline void net_json_put(PtcNetJson *out, const char *text)
{
    net_json_text(out, text, strlen(text));
}

#if defined(__GNUC__) || defined(__clang__)
static inline void net_json_format(PtcNetJson *out, const char *format, ...)
    __attribute__((format(printf, 2, 3)));
#endif

static inline void net_json_format(PtcNetJson *out, const char *format, ...)
{
    va_list args;
    int written;
    if (!out->ok) return;
    va_start(args, format);
    written = vsnprintf(out->data + out->length, out->capacity - out->length, format, args);
    va_end(args);
    if (written < 0 || (size_t)written >= out->capacity - out->length) {
        out->data[0] = '\0';
        out->ok = false;
    } else {
        out->length += (size_t)written;
    }
}

static inline const char *net_bool(bool value)
{
    return value ? "true" : "false";
}

static inline bool net_path(char out[320], const char *root, const char *relative)
{
    int length = snprintf(out, 320, "%s/%s", root, relative);
    return length > 0 && length < 320;
}

typedef struct {
    const char *const *names;
    JsonSpan *fields;
    size_t count;
    bool reject_unknown;
} PtcNetJsonFields;

static inline bool net_json_field(JsonSpan name, JsonSpan value, void *ctx)
{
    PtcNetJsonFields *object = ctx;
    size_t i;
    for (i = 0; i < object->count; ++i) {
        if (!json_name_is(name, object->names[i])) continue;
        if (object->fields[i].start) return false;
        object->fields[i] = value;
        return true;
    }
    return !object->reject_unknown;
}

static inline bool net_json_fields(const char *text, const char *const *names,
    JsonSpan *fields, size_t count, bool strict)
{
    PtcNetJsonFields object = {names, fields, count, strict};
    memset(fields, 0, count * sizeof(*fields));
    return json_visit_members(text, net_json_field, &object);
}

static inline bool net_json_bool(JsonSpan field, bool *out)
{
    if (!field.start || (*field.start != 't' && *field.start != 'f')) return false;
    *out = *field.start == 't';
    return true;
}

static inline bool net_json_string(JsonSpan field, char *out, size_t size)
{
    return field.start && json_ascii(field, out, size);
}

static inline void net_json_raw(PtcNetJson *out, JsonSpan field)
{
    net_json_text(out, field.start, (size_t)(field.end - field.start));
}

#endif
