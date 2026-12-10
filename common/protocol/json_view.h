#ifndef PTC_JSON_VIEW_H
#define PTC_JSON_VIEW_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* Allocation-free JSON views over null-terminated input. */
static inline int json_hex_digit(unsigned char ch)
{
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    return -1;
}

#define PTC_JSON_MAX_DEPTH 32u

typedef struct {
    const char *start;
    const char *end;
} JsonSpan;

static inline const char *json_space(const char *p)
{
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') ++p;
    return p;
}

static inline bool read_utf8(const char **cursor, uint32_t *value)
{
    const unsigned char *p = (const unsigned char *)*cursor;
    uint32_t code = *p++;
    uint32_t minimum;
    unsigned int tails;
    if (code < 0x80u) {
        if (!code) return false;
        *value = code;
        *cursor = (const char *)p;
        return true;
    }
    if (code >= 0xc2u && code <= 0xdfu) {
        code &= 0x1fu;
        minimum = 0x80u;
        tails = 1;
    } else if (code >= 0xe0u && code <= 0xefu) {
        code &= 0x0fu;
        minimum = 0x800u;
        tails = 2;
    } else if (code >= 0xf0u && code <= 0xf4u) {
        code &= 0x07u;
        minimum = 0x10000u;
        tails = 3;
    } else {
        return false;
    }
    while (tails--) {
        if ((*p & 0xc0u) != 0x80u) return false;
        code = (code << 6) | (*p++ & 0x3fu);
    }
    if (code < minimum || code > 0x10ffffu || (code >= 0xd800u && code <= 0xdfffu)) return false;
    *value = code;
    *cursor = (const char *)p;
    return true;
}

static inline bool read_hex_quad(const char **cursor, uint32_t *out)
{
    unsigned int i;
    *out = 0;
    for (i = 0; i < 4u; ++i) {
        int digit = json_hex_digit((unsigned char)**cursor);
        if (digit < 0) return false;
        *out = *out * 16u + (uint32_t)digit;
        ++*cursor;
    }
    return true;
}

static inline bool json_character(const char **cursor, uint32_t *value)
{
    static const char escapes[] = "\"\\/bfnrt";
    static const char decoded[] = "\"\\/\b\f\n\r\t";
    const char *p = *cursor;
    const char *escape;
    if (*p != '\\') return (unsigned char)*p >= 0x20u && read_utf8(cursor, value);
    ++p;
    if (!*p) return false;
    escape = strchr(escapes, *p);
    if (escape) {
        *value = (unsigned char)decoded[escape - escapes];
        *cursor = p + 1;
        return true;
    }
    if (*p++ != 'u' || !read_hex_quad(&p, value)) return false;
    if (*value >= 0xd800u && *value <= 0xdbffu) {
        uint32_t low;
        if (*p != '\\' || p[1] != 'u') return false;
        p += 2;
        if (!read_hex_quad(&p, &low) || low < 0xdc00u || low > 0xdfffu) return false;
        *value = 0x10000u + ((*value - 0xd800u) << 10) + (low - 0xdc00u);
    } else if (*value >= 0xdc00u && *value <= 0xdfffu) {
        return false;
    }
    *cursor = p;
    return true;
}

static inline const char *json_string_end(const char *p)
{
    uint32_t codepoint;
    if (*p++ != '"') return NULL;
    while (*p != '"') {
        if (!json_character(&p, &codepoint)) return NULL;
    }
    return p + 1;
}

static inline bool decimal_digit(char ch)
{
    return ch >= '0' && ch <= '9';
}

static inline const char *json_number_end(const char *p)
{
    if (*p == '-') ++p;
    if (!decimal_digit(*p)) return NULL;
    if (*p++ != '0') {
        while (decimal_digit(*p)) ++p;
    }
    if (*p == '.') {
        if (!decimal_digit(*++p)) return NULL;
        while (decimal_digit(*p)) ++p;
    }
    if (*p == 'e' || *p == 'E') {
        ++p;
        if (*p == '+' || *p == '-') ++p;
        if (!decimal_digit(*p)) return NULL;
        while (decimal_digit(*p)) ++p;
    }
    return p;
}

static inline const char *json_value_end(const char *p, unsigned int depth);

static inline const char *json_container_end(const char *p, unsigned int depth)
{
    bool object = *p == '{';
    char close = object ? '}' : ']';
    if (depth >= PTC_JSON_MAX_DEPTH) return NULL;
    p = json_space(p + 1);
    if (*p == close) return p + 1;
    for (;;) {
        if (object) {
            p = json_string_end(p);
            if (!p || *(p = json_space(p)) != ':') return NULL;
            p = json_space(p + 1);
        }
        p = json_value_end(p, depth + 1u);
        if (!p) return NULL;
        p = json_space(p);
        if (*p == close) return p + 1;
        if (*p != ',') return NULL;
        p = json_space(p + 1);
    }
}

static inline const char *json_value_end(const char *p, unsigned int depth)
{
    switch (*p) {
    case '"': return json_string_end(p);
    case '{':
    case '[': return json_container_end(p, depth);
    case 't': return strncmp(p, "true", 4u) == 0 ? p + 4 : NULL;
    case 'f': return strncmp(p, "false", 5u) == 0 ? p + 5 : NULL;
    case 'n': return strncmp(p, "null", 4u) == 0 ? p + 4 : NULL;
    default: return json_number_end(p);
    }
}

static inline bool json_member(const char *p, JsonSpan *name, JsonSpan *value)
{
    name->start = p;
    name->end = json_string_end(p);
    if (!name->end) return false;
    p = json_space(name->end);
    if (*p != ':') return false;
    value->start = json_space(p + 1);
    value->end = json_value_end(value->start, 1u);
    return value->end != NULL;
}

typedef bool (*JsonMemberVisitor)(JsonSpan name, JsonSpan value, void *context);

static inline bool json_visit_members(const char *json, JsonMemberVisitor visit, void *context)
{
    const char *p;
    if (!json || *(p = json_space(json)) != '{') return false;
    p = json_space(p + 1);
    if (*p == '}') return *json_space(p + 1) == '\0';
    for (;;) {
        JsonSpan name, value;
        if (!json_member(p, &name, &value) || !visit(name, value, context)) return false;
        p = json_space(value.end);
        if (*p == '}') return *json_space(p + 1) == '\0';
        if (*p != ',') return false;
        p = json_space(p + 1);
    }
}

static inline bool json_name_is(JsonSpan name, const char *text)
{
    const char *p = name.start + 1;
    const char *end = name.end - 1;
    while (p < end) {
        uint32_t a, b;
        if (!json_character(&p, &a) || !read_utf8(&text, &b) || a != b) return false;
    }
    return !*text;
}

static inline bool json_names_equal(JsonSpan a, JsonSpan b)
{
    const char *left = a.start + 1, *right = b.start + 1;
    while (left < a.end - 1 && right < b.end - 1) {
        uint32_t x, y;
        if (!json_character(&left, &x) || !json_character(&right, &y) || x != y) return false;
    }
    return left == a.end - 1 && right == b.end - 1;
}

static inline bool json_ascii(JsonSpan field, char *out, size_t capacity)
{
    const char *p = field.start;
    size_t len = 0;
    if (*p++ != '"') return false;
    while (p < field.end - 1) {
        uint32_t ch;
        if (!json_character(&p, &ch) || !ch || ch > 0x7fu || len + 1u == capacity) return false;
        out[len++] = (char)ch;
    }
    out[len] = '\0';
    return true;
}

static inline bool json_uint64(JsonSpan field, uint64_t *out)
{
    uint64_t value = 0;
    const char *p;
    if (field.start == field.end) return false;
    for (p = field.start; p < field.end; ++p) {
        unsigned int digit;
        if (!decimal_digit(*p)) return false;
        digit = (unsigned int)(*p - '0');
        if (value > (UINT64_MAX - digit) / 10u) return false;
        value = value * 10u + digit;
    }
    *out = value;
    return true;
}

static inline bool json_int64(JsonSpan field, int64_t *out)
{
    uint64_t magnitude;
    bool negative = *field.start == '-';
    if (negative) ++field.start;
    if (!json_uint64(field, &magnitude) || magnitude > (uint64_t)INT64_MAX + (negative ? 1u : 0u))
        return false;
    *out = negative && magnitude > 0 ? -(int64_t)(magnitude - 1u) - 1 : (int64_t)magnitude;
    return true;
}

#endif
