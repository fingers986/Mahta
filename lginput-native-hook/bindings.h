/* Small bounded JSON reader for Mahta's keybind file. No heap or TV services. */
#ifndef MAHTA_BINDINGS_H
#define MAHTA_BINDINGS_H
#include <stddef.h>
#include <string.h>

#define MAX_KEYBINDS 256
#define MAX_APP_ID 128
#define MAX_COMMAND 1024
#define ACTION_PASS 0
#define ACTION_DISABLE 1
#define ACTION_REPLACE 2
#define ACTION_LAUNCH 3
#define ACTION_EXEC 4

typedef struct {
    int action, replace_code;
    union { char app_id[MAX_APP_ID]; char command[MAX_COMMAND]; };
} key_action_t;

typedef struct {
    int keycode;
    key_action_t press, hold;
} keybind_t;

typedef struct { const char *p, *e; } span_t;

static void ws(span_t *s)
{
    for (;;) {
        while (s->p < s->e && strchr(" \t\r\n", *s->p) && *s->p) ++s->p;
        if (s->p == s->e || *s->p != '#') return;
        while (s->p < s->e && *s->p != '\n') ++s->p;
    }
}

static int take(span_t *s, char ch)
{
    ws(s);
    if (s->p == s->e || *s->p != ch) return 0;
    ++s->p;
    return 1;
}

static int hex4(span_t *s)
{
    int val = 0;
    for (int i = 0; i < 4; ++i) {
        if (s->p == s->e) return -1;
        unsigned char ch = *s->p++;
        if (ch >= '0' && ch <= '9') val = val * 16 + ch - '0';
        else if (ch >= 'a' && ch <= 'f') val = val * 16 + ch - 'a' + 10;
        else if (ch >= 'A' && ch <= 'F') val = val * 16 + ch - 'A' + 10;
        else return -1;
    }
    return val;
}

/* 1: decoded (or skipped), 0: invalid JSON, -1: valid but unsuitable output. */
static int string_read(span_t *s, char *out, size_t cap)
{
    size_t n = 0;
    int fits = 1;
    if (!take(s, '"')) return 0;
    while (s->p < s->e) {
        unsigned char a = *s->p++;
        if (a == '"') {
            if (out && cap) out[fits ? n : 0] = '\0';
            return fits ? 1 : -1;
        }
        if (a < 0x20) return 0;
        unsigned char bytes[4] = { a };
        size_t len = 1;
        if (a == '\\') {
            if (s->p == s->e) return 0;
            switch (*s->p++) {
            case '"': bytes[0] = '"'; break;
            case '\\': bytes[0] = '\\'; break;
            case '/': bytes[0] = '/'; break;
            case 'b': bytes[0] = '\b'; break;
            case 'f': bytes[0] = '\f'; break;
            case 'n': bytes[0] = '\n'; break;
            case 'r': bytes[0] = '\r'; break;
            case 't': bytes[0] = '\t'; break;
            case 'u': {
                int v = hex4(s);
                if (v < 0) return 0;
                if (v >= 0xd800 && v <= 0xdbff) {
                    if (s->e - s->p < 2 || s->p[0] != '\\' || s->p[1] != 'u') return 0;
                    s->p += 2;
                    int low = hex4(s);
                    if (low < 0xdc00 || low > 0xdfff) return 0;
                    v = 0x10000 + ((v - 0xd800) << 10) + (low - 0xdc00);
                } else if (v >= 0xdc00 && v <= 0xdfff) return 0;
                if (!v && out) fits = 0;
                if (v <= 0x7f) {
                    bytes[0] = v;
                } else if (v <= 0x7ff) {
                    len = 2;
                    bytes[0] = 0xc0 | (v >> 6);
                    bytes[1] = 0x80 | (v & 63);
                } else if (v <= 0xffff) {
                    len = 3;
                    bytes[0] = 0xe0 | (v >> 12);
                    bytes[1] = 0x80 | ((v >> 6) & 63);
                    bytes[2] = 0x80 | (v & 63);
                } else {
                    len = 4;
                    bytes[0] = 0xf0 | (v >> 18);
                    bytes[1] = 0x80 | ((v >> 12) & 63);
                    bytes[2] = 0x80 | ((v >> 6) & 63);
                    bytes[3] = 0x80 | (v & 63);
                }
                break;
            }
            default: return 0;
            }
        }
        if (out && fits) {
            if (n + len >= cap) fits = 0;
            else { memcpy(out + n, bytes, len); n += len; }
        }
    }
    return 0;
}

static int digit(char c) { return c >= '0' && c <= '9'; }

static int literal(span_t *s, const char *value)
{
    size_t n = strlen(value);
    if ((size_t)(s->e - s->p) < n || memcmp(s->p, value, n)) return 0;
    s->p += n;
    return 1;
}

static int number_skip(span_t *s)
{
    if (s->p < s->e && *s->p == '-') ++s->p;
    if (s->p == s->e || !digit(*s->p)) return 0;
    if (*s->p++ != '0') while (s->p < s->e && digit(*s->p)) ++s->p;
    if (s->p < s->e && *s->p == '.') {
        ++s->p;
        if (s->p == s->e || !digit(*s->p)) return 0;
        while (s->p < s->e && digit(*s->p)) ++s->p;
    }
    if (s->p < s->e && (*s->p == 'e' || *s->p == 'E')) {
        ++s->p;
        if (s->p < s->e && (*s->p == '+' || *s->p == '-')) ++s->p;
        if (s->p == s->e || !digit(*s->p)) return 0;
        while (s->p < s->e && digit(*s->p)) ++s->p;
    }
    return 1;
}

static int value_skip(span_t *s, unsigned depth)
{
    ws(s);
    if (s->p == s->e || depth > 16) return 0;
    const char ch = *s->p;
    if (ch == '"') return string_read(s, NULL, 0) != 0;
    if (ch == '{' || ch == '[') {
        ++s->p;
        const char end = ch == '{' ? '}' : ']';
        while (!take(s, end)) {
            if (ch == '{' && (!string_read(s, NULL, 0) || !take(s, ':'))) return 0;
            if (!value_skip(s, depth + 1)) return 0;
            if (take(s, end)) return 1;
            if (!take(s, ',')) return 0;
        }
        return 1;
    }
    return literal(s, "true") || literal(s, "false") || literal(s, "null") || number_skip(s);
}

/* 1: next property, 0: object ended, -1: invalid. Return only the value span. */
static int object_next(span_t *s, char *name, size_t cap, span_t *value)
{
    if (take(s, '}')) return 0;
    name[0] = '\0';
    if (!string_read(s, name, cap) || !take(s, ':')) return -1;
    ws(s);
    value->p = s->p;
    if (!value_skip(s, 0)) return -1;
    value->e = s->p;
    ws(s);
    if (s->p < s->e && *s->p == '}') return 1;
    return take(s, ',') ? 1 : -1;
}

static int read_code(span_t value)
{
    unsigned v = 0;
    if (value.p == value.e) return -1;
    for (const char *p = value.p; p < value.e; ++p) {
        if (!digit(*p) || v > 6553) return -1;
        v = v * 10 + *p - '0';
    }
    return v <= 65535 ? (int)v : -1;
}

static int flag(span_t value)
{
    if (literal(&value, "true") && value.p == value.e) return 1;
    return value.e - value.p == 1 && *value.p == '1';
}

static int valid_app_id(const char *s)
{
    if (!*s) return 0;
    for (; *s; ++s) {
        if (!digit(*s) && !(*s >= 'a' && *s <= 'z') && !(*s >= 'A' && *s <= 'Z') &&
            *s != '-' && *s != '.' && *s != '_') return 0;
    }
    return 1;
}

/* A command is stored verbatim, but whitespace alone isn't a shortcut. */
static int has_command(const char *s)
{
    for (; *s; ++s) if (!strchr(" \r\n\t", *s)) return 1;
    return 0;
}

static int read_action(span_t value, key_action_t *b, key_action_t *legacy_hold)
{
    char prop[32], action[32] = "", id[MAX_APP_ID] = "", command[MAX_COMMAND] = "";
    char hold_command[MAX_COMMAND] = "";
    span_t field;
    int r;
    if (!take(&value, '{')) return 0;
    b->replace_code = -1;
    while ((r = object_next(&value, prop, sizeof(prop), &field)) > 0) {
        if (!strcmp(prop, "action")) {
            if (string_read(&field, action, sizeof(action)) != 1) action[0] = '\0';
        } else if (!strcmp(prop, "id")) {
            if (string_read(&field, id, sizeof(id)) != 1) id[0] = '\0';
        } else if (!strcmp(prop, "command")) {
            if (string_read(&field, command, sizeof(command)) != 1) command[0] = '\0';
        } else if (!strcmp(prop, "hold_command")) {
            if (legacy_hold && string_read(&field, hold_command, sizeof(hold_command)) != 1)
                hold_command[0] = '\0';
        } else if (!strcmp(prop, "keycode")) b->replace_code = read_code(field);
    }
    if (r < 0) return 0;
    if (!strcmp(action, "disable")) b->action = ACTION_DISABLE;
    else if (!strcmp(action, "replace") && b->replace_code >= 0) b->action = ACTION_REPLACE;
    else if (!strcmp(action, "launch") && valid_app_id(id)) {
        b->action = ACTION_LAUNCH;
        memcpy(b->app_id, id, strlen(id) + 1);
    } else if (!strcmp(action, "exec") && has_command(command)) {
        b->action = ACTION_EXEC;
        memcpy(b->command, command, strlen(command) + 1);
        if (legacy_hold && has_command(hold_command)) {
            legacy_hold->action = ACTION_EXEC;
            memcpy(legacy_hold->command, hold_command, strlen(hold_command) + 1);
        }
    } else return 0;
    return 1;
}

static int keybind_at(const keybind_t *keys, int n, int code)
{
    int at = 0;
    while (at < n && keys[at].keycode != code) ++at;
    return at;
}

static int read_bindings(const char *buf, size_t len, keybind_t *keys,
                         int *pointer, int *scroll, int *commands)
{
    span_t root = { buf, buf + len }, value, holds = {0};
    int n = 0, r;
    char name[32];
    *pointer = *scroll = *commands = 0;
    if (!take(&root, '{')) return -1;
    while ((r = object_next(&root, name, sizeof(name), &value)) > 0) {
        if (!strcmp(name, "disable_pointer")) *pointer = flag(value);
        else if (!strcmp(name, "disable_scroll")) *scroll = flag(value);
        else if (!strcmp(name, "enable_commands")) *commands = flag(value);
        else if (!strcmp(name, "hold_bindings")) holds = value;
        else {
            keybind_t entry = { .keycode = read_code((span_t){ name, name + strlen(name) }) };
            if (entry.keycode < 0) continue;
            int at = keybind_at(keys, n, entry.keycode);
            if (read_action(value, &entry.press, &entry.hold)) {
                if (at < MAX_KEYBINDS) {
                    keys[at] = entry;
                    if (at == n) ++n;
                }
            } else if (at < n) {
                for (int j = at + 1; j < n; ++j) keys[j-1] = keys[j];
                --n;
            }
        }
    }
    ws(&root);
    if (r < 0 || root.p != root.e) return -1;
    // Parse Hold separately so a writer replacing only the short mapping
    // (such as Lumen) does not erase Hold or depend on property ordering.
    if (holds.p && take(&holds, '{')) {
        while ((r = object_next(&holds, name, sizeof(name), &value)) > 0) {
            int code = read_code((span_t){name, name + strlen(name)});
            if (code < 0) continue;
            int at = keybind_at(keys, n, code);
            key_action_t hold = {0};
            if (!read_action(value, &hold, NULL)) {
                if (at < n) keys[at].hold = (key_action_t){0};
                continue;
            }
            if (at >= MAX_KEYBINDS) continue;
            if (at == n) keys[n++] = (keybind_t){ .keycode = code };
            keys[at].hold = hold;
        }
        if (r < 0) return -1;
    }
    return n;
}

/* Root commands retain the same opt-in/file trust gate for both gestures.
 * A disabled Press command behaves like an unassigned (stock) Press. */
static int action_enabled(const key_action_t *action, int commands)
{
    return action->action != ACTION_PASS && (action->action != ACTION_EXEC || commands);
}

#endif
