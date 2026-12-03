#include "kor.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "logos.inc"
#include "credits.inc"

const Logo *find_logo(const char *name) {
    if (!name || !strcmp(name, "none")) return NULL;
    size_t len = strlen(name);
    for (size_t i = 0; i < COUNT(logos); ++i) {
        if (!strcasecmp(logos[i].name, name)) return &logos[i];
        for (const char *p = logos[i].aliases; *p;) {
            const char *end = strchr(p, '|');
            if (!end) end = p + strlen(p);
            if ((size_t)(end - p) == len && !strncasecmp(p, name, len)) return &logos[i];
            p = *end ? end + 1 : end;
        }
    }
    return NULL;
}

const Logo *system_logo(const System *s) {
    const Logo *l = find_logo(s->id);
    if (l) return l;
    char like[TEXT]; copy(like, sizeof(like), s->like);
    char *save;
    for (char *p = strtok_r(like, " ", &save); p; p = strtok_r(NULL, " ", &save))
        if ((l = find_logo(p))) return l;
    return find_logo("linux");
}

void list_logos(void) {
    Buffer b = {0};
    for (size_t i = 0; i < COUNT(logos); ++i) append(&b, "%s\n", logos[i].name);
    if (!flush_buffer(&b)) exit(1);
}

static void line_text(const Logo *logo, size_t wanted, char *out, size_t cap) {
    const char *p = logo->art;
    for (size_t line = 0; line < wanted && *p; ++line) {
        const char *end = strchr(p, '\n');
        p = end ? end + 1 : p + strlen(p);
    }
    size_t j = 0;
    while (*p && *p != '\n' && j + 1 < cap) {
        if (*p == '$' && p[1] >= '1' && p[1] <= '9') p += 2;
        else out[j++] = *p++;
    }
    out[j] = 0;
}

size_t logo_width(const Logo *logo) {
    if (!logo) return 0;
    size_t max = 0;
    char text[4096];
    for (size_t i = 0; i < logo_lines(logo); ++i) {
        line_text(logo, i, text, sizeof(text));
        size_t w = cells(text); if (w > max) max = w;
    }
    return max;
}

size_t logo_lines(const Logo *logo) {
    if (!logo || !*logo->art) return 0;
    size_t n = 1;
    for (const char *p = logo->art; *p; ++p) if (*p == '\n') ++n;
    return n;
}

void logo_line(Buffer *b, const Logo *logo, size_t wanted, bool color, size_t limit, bool ascii) {
    const char *p = logo->art;
    for (size_t line = 0; line < wanted && *p; ++line) {
        const char *end = strchr(p, '\n');
        p = end ? end + 1 : p + strlen(p);
    }
    if (color) append(b, "\033[%um", logo->colors[0]);
    size_t width = 0;
    char segment[4096]; size_t len = 0;
    for (;;) {
        bool marker = *p == '$' && p[1] >= '1' && p[1] <= '9';
        if (marker || !*p || *p == '\n' || len + 1 >= sizeof(segment)) {
            segment[len] = 0;
            char safe[4096], clipped_text[4096];

            copy(safe, sizeof(safe), segment);
            for (size_t i = 0; safe[i]; ++i)
                if ((unsigned char)safe[i] < 32 || (unsigned char)safe[i] == 127) safe[i] = ' ';
            clipped(clipped_text, sizeof(clipped_text), safe, limit - width, ascii);
            append(b, "%s", clipped_text);
            width += cells(clipped_text); len = 0;
            if (!*p || *p == '\n' || width >= limit) break;
            if (marker) {
                if (color) append(b, "\033[%um", logo->colors[(unsigned)(p[1] - '1')]);
                p += 2;
            }
        } else segment[len++] = *p++;
    }
    if (color) append(b, "\033[0m");
    while (width++ < limit) append(b, " ");
}

void credits(void) {
    puts("kor " KOR_VERSION "\n");
    puts(credits_text);
}
