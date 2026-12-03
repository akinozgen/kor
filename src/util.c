#include "kor.h"
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

void copy(char *dst, size_t cap, const char *src) {
    if (!cap) return;
    size_t n = strnlen(src, cap - 1);
    memmove(dst, src, n);
    dst[n] = 0;
}

static size_t scalar(const unsigned char *s, uint32_t *cp) {
    if (*s < 128) { *cp = *s; return 1; }
    size_t n = *s >= 0xc2 && *s <= 0xdf ? 2 :
               *s >= 0xe0 && *s <= 0xef ? 3 :
               *s >= 0xf0 && *s <= 0xf4 ? 4 : 0;
    if (!n) return 0;
    uint32_t v = *s & (n == 2 ? 31u : n == 3 ? 15u : 7u);
    for (size_t i = 1; i < n; ++i) {
        if ((s[i] & 0xc0) != 0x80) return 0;
        v = (v << 6) | (s[i] & 63u);
    }
    if ((n == 2 && v < 128) || (n == 3 && v < 2048) ||
        (n == 4 && v < 65536) || (v >= 0xd800 && v <= 0xdfff) || v > 0x10ffff) return 0;
    *cp = v;
    return n;
}

static bool control(uint32_t cp) {
    return cp < 32 || (cp >= 127 && cp <= 159) ||
        (cp >= 0x202a && cp <= 0x202e) || (cp >= 0x2066 && cp <= 0x2069) ||
        cp == 0x2028 || cp == 0x2029;
}

void clean(char *dst, size_t cap, const char *src) {
    if (!cap) return;
    size_t j = 0;
    const unsigned char *p = (const unsigned char *)src;
    while (*p && j + 1 < cap) {
        uint32_t cp;
        size_t n = scalar(p, &cp);
        if (!n) { dst[j++] = '?'; ++p; continue; }
        if (control(cp)) { dst[j++] = ' '; p += n; continue; }
        if (j + n >= cap) break;
        memcpy(dst + j, p, n); j += n; p += n;
    }
    dst[j] = 0;
    trim(dst);
}

void trim(char *s) {
    size_t n = strlen(s), start = 0;
    while (start < n && isspace((unsigned char)s[start])) ++start;
    while (n > start && isspace((unsigned char)s[n - 1])) --n;
    memmove(s, s + start, n - start);
    s[n - start] = 0;
}

bool read_file(const char *path, char *out, size_t cap) {
    if (!cap) return false;
    out[0] = 0;
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0) return false;
    size_t pos = 0;
    while (pos + 1 < cap) {
        ssize_t n = read(fd, out + pos, cap - pos - 1);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) { close(fd); out[0] = 0; return false; }
        if (!n) break;
        pos += (size_t)n;
    }
    out[pos] = 0;
    close(fd);
    return true;
}

static void unquote(char *out, size_t cap, const char *s, bool ini) {
    char quote = 0;
    if (*s == '\'' || *s == '"') quote = *s++;
    size_t j = 0;
    while (*s && j + 1 < cap) {
        if (quote && *s == quote && s[1] == 0) break;
        if (*s == '\\' && s[1]) {
            ++s;
            if (ini && *s == 's') { out[j++] = ' '; ++s; continue; }
            if (ini && (*s == 'n' || *s == 'r' || *s == 't')) { out[j++] = ' '; ++s; continue; }
            if (!ini && quote == '\'' ) { out[j++] = '\\'; continue; }
        }
        out[j++] = *s++;
    }
    out[j] = 0;
}

static bool key_value_flags(const char *text, const char *group, const char *key, char *out, size_t cap, bool *locked) {
    bool active = group == NULL, found = false;
    bool immutable_group = false, immutable_file = false;
    char line[4096], current[256] = "";
    const char *p = text;
    while (*p) {
        const char *end = strchr(p, '\n');
        if (!end) end = p + strlen(p);
        size_t n = (size_t)(end - p);
        if (n < sizeof(line)) {
            memcpy(line, p, n); line[n] = 0; trim(line);
            if (*line == '[') {
                copy(current, sizeof(current), line);
                if (!strcmp(current, "[$i]")) immutable_file = true;
                char target[256];
                snprintf(target, sizeof(target), "[%s]", group ? group : "");
                active = group && (!strcmp(current, target) ||
                    (!strncmp(current, target, strlen(target)) && !strcmp(current + strlen(target), "[$i]")));
                immutable_group = active && strstr(current, "[$i]");
                if (group && !strncmp(current, target, strlen(target)) && !strcmp(current + strlen(target), "[$d]")) {
                    out[0] = 0; found = true; *locked = immutable_file;
                }
            } else if (active && *line != '#' && *line != ';') {
                char *eq = strchr(line, '=');
                if (eq) {
                    *eq = 0; trim(line);
                    char *tag = strstr(line, "[$");
                    bool deleted = tag && strstr(tag, "[$d]");
                    bool immutable_key = tag && strstr(tag, "[$i]");
                    if (tag) *tag = 0;
                    if (!strcmp(line, key)) {
                        char value[4096]; copy(value, sizeof(value), eq + 1); trim(value);
                        unquote(out, cap, value, group != NULL);
                        if (deleted) out[0] = 0;
                        *locked = immutable_file || immutable_group || immutable_key;
                        found = true;
                    }
                }
            }
        }
        p = *end ? end + 1 : end;
    }
    return found;
}

bool key_value(const char *text, const char *group, const char *key, char *out, size_t cap) {
    bool locked = false;
    return key_value_flags(text, group, key, out, cap, &locked);
}

static const char *cached_file(const char *path) {
    static struct { char path[4096], text[262144]; bool exists; } cache[24];
    static size_t used;
    for (size_t i = 0; i < used; ++i) if (!strcmp(cache[i].path, path))
        return cache[i].exists ? cache[i].text : NULL;
    if (used == COUNT(cache)) {
        static char fallback[262144];
        return read_file(path, fallback, sizeof(fallback)) ? fallback : NULL;
    }
    size_t i = used++;
    copy(cache[i].path, sizeof(cache[i].path), path);
    cache[i].exists = read_file(path, cache[i].text, sizeof(cache[i].text));
    return cache[i].exists ? cache[i].text : NULL;
}

void config_home(char *out, size_t cap) {
    const char *xdg = getenv("XDG_CONFIG_HOME");
    if (xdg && *xdg == '/') { copy(out, cap, xdg); return; }
    const char *home = getenv("HOME");
    if (home && *home == '/') snprintf(out, cap, "%s/.config", home);
    else out[0] = 0;
}

bool config_value(const char *file, const char *group, const char *key, char *out, size_t cap) {
    char home[4096], dirs[16384], path[4096];
    config_home(home, sizeof(home));
    const char *env = getenv("XDG_CONFIG_DIRS");
    snprintf(dirs, sizeof(dirs), "%s:%s", home, env && *env ? env : "/etc/xdg");
    char *save = NULL, *paths[64]; size_t count = 0;
    for (char *dir = strtok_r(dirs, ":", &save); dir; dir = strtok_r(NULL, ":", &save)) {
        if (*dir == '/' && count < COUNT(paths)) paths[count++] = dir;
    }
    bool found = false, locked = false;
    while (count && !locked) {
        const char *dir = paths[--count];
        if (snprintf(path, sizeof(path), "%s/%s", dir, file) >= (int)sizeof(path)) continue;
        const char *text = cached_file(path);
        if (text && key_value_flags(text, group, key, out, cap, &locked)) found = true;
    }
    return found;
}

bool config_has_group(const char *file, const char *group) {
    char home[4096], path[4096], target[256];
    config_home(home, sizeof(home));
    if (!*home || snprintf(path, sizeof(path), "%s/%s", home, file) >= (int)sizeof(path)) return false;
    const char *text = cached_file(path);
    if (!text) return false;
    snprintf(target, sizeof(target), "[%s]", group);
    const char *p = strstr(text, target);
    return p && (p == text || p[-1] == '\n');
}

bool number(const char *s, uint64_t *out) {
    while (isspace((unsigned char)*s)) ++s;
    if (*s < '0' || *s > '9') return false;
    errno = 0;
    char *end;
    unsigned long long v = strtoull(s, &end, 10);
    if (errno || end == s) return false;
    while (isspace((unsigned char)*end)) ++end;
    if (!strncmp(end, "kB", 2)) end += 2;
    while (isspace((unsigned char)*end)) ++end;
    if (*end) return false;
    *out = (uint64_t)v;
    return true;
}

static size_t cpwidth(uint32_t cp) {
    if (control(cp) || (cp >= 0x300 && cp <= 0x36f) || (cp >= 0x1ab0 && cp <= 0x1aff) ||
        (cp >= 0x1dc0 && cp <= 0x1dff) || (cp >= 0x20d0 && cp <= 0x20ff) ||
        (cp >= 0xfe00 && cp <= 0xfe0f) || (cp >= 0xfe20 && cp <= 0xfe2f) ||
        cp == 0x200b || cp == 0x200c || cp == 0x200d) return 0;
    if ((cp >= 0x1100 && cp <= 0x115f) || cp == 0x2329 || cp == 0x232a ||
        (cp >= 0x2e80 && cp <= 0xa4cf && cp != 0x303f) ||
        (cp >= 0xac00 && cp <= 0xd7a3) || (cp >= 0xf900 && cp <= 0xfaff) ||
        (cp >= 0xfe10 && cp <= 0xfe19) || (cp >= 0xfe30 && cp <= 0xfe6f) ||
        (cp >= 0xff01 && cp <= 0xff60) || (cp >= 0xffe0 && cp <= 0xffe6) ||
        (cp >= 0x1f300 && cp <= 0x1faff) || (cp >= 0x20000 && cp <= 0x3fffd)) return 2;
    return 1;
}

size_t cells(const char *s) {
    size_t width = 0;
    const unsigned char *p = (const unsigned char *)s;
    while (*p) {
        uint32_t cp;
        size_t n = scalar(p, &cp);
        width += n ? cpwidth(cp) : 1;
        p += n ? n : 1;
    }
    return width;
}

void clipped(char *dst, size_t cap, const char *s, size_t width, bool ascii) {
    size_t pos = 0, w = 0;
    const unsigned char *p = (const unsigned char *)s;
    bool cut = cells(s) > width;
    size_t budget = cut && width ? width - 1 : width;
    while (*p && pos + 1 < cap) {
        uint32_t cp;
        size_t n = scalar(p, &cp);
        size_t cw = n ? (ascii && cp >= 128 ? 1 : cpwidth(cp)) : 1;
        if (w + cw > budget) break;
        if (!n || (ascii && cp >= 128)) { dst[pos++] = '?'; p += n ? n : 1; }
        else {
            if (pos + n >= cap) break;
            memcpy(dst + pos, p, n); pos += n; p += n;
        }
        w += cw;
    }
    if (cut && width && pos + (ascii ? 1u : 3u) < cap) {
        const char *end = ascii ? "~" : "…";
        size_t n = strlen(end); memcpy(dst + pos, end, n); pos += n;
    }
    dst[pos] = 0;
}

void append(Buffer *b, const char *format, ...) {
    if (b->failed) return;
    va_list args; va_start(args, format);
    int n = vsnprintf(b->data + b->len, sizeof(b->data) - b->len, format, args);
    va_end(args);
    if (n < 0 || (size_t)n >= sizeof(b->data) - b->len) { b->failed = true; return; }
    b->len += (size_t)n;
}

bool flush_buffer(Buffer *b) {
    if (b->failed) return false;
    size_t pos = 0;
    while (pos < b->len) {
        ssize_t n = write(STDOUT_FILENO, b->data + pos, b->len - pos);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        pos += (size_t)n;
    }
    return true;
}

void json_string(Buffer *b, const char *s) {
    append(b, "\"");
    for (const unsigned char *p = (const unsigned char *)s; *p; ++p) {
        if (*p == '"' || *p == '\\') append(b, "\\%c", *p);
        else if (*p < 32) append(b, "\\u%04x", *p);
        else append(b, "%c", *p);
    }
    append(b, "\"");
}
