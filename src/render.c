#include "kor.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

typedef struct { char key[32], value[1024]; int kind; double percent; } Row;
typedef struct { const char *accent, *second, *dim, *muted, *reset, *bold; } Paint;

static void human(uint64_t bytes, char *out, size_t cap) {
    const char *units[] = {"B", "KiB", "MiB", "GiB", "TiB", "PiB", "EiB"};
    double v = (double)bytes; size_t i = 0;
    while (v >= 1024 && i + 1 < COUNT(units)) { v /= 1024; ++i; }
    snprintf(out, cap, "%.1f %s", v, units[i]);
}

static void add_row(Row *rows, size_t *n, const char *key, const char *value, int kind, double percent) {
    if (*n >= 64) return;
    Row *r = &rows[(*n)++];
    copy(r->key, sizeof(r->key), key);
    copy(r->value, sizeof(r->value), value && *value ? value : "unknown");
    r->kind = kind; r->percent = percent;
}

static size_t build_rows(const System *s, const Options *o, Row rows[64]) {
    size_t n = 0;
    char value[1024], a[64], b[64];
    snprintf(value, sizeof(value), "%s@%s", s->user, s->host);
    add_row(rows, &n, "", value, 1, 0);
    add_row(rows, &n, "", "SYSTEM", 2, 0);
    add_row(rows, &n, "OS", *s->os ? s->os : "Linux", 0, 0);
    add_row(rows, &n, "Host", s->host_model, 0, 0);
    snprintf(value, sizeof(value), "%s %s %s", s->kernel, o->ascii ? "/" : "·", s->arch);
    add_row(rows, &n, "Kernel", value, 0, 0);
    snprintf(value, sizeof(value), "%s%s%s", s->desktop, *s->desktop && *s->session ? " / " : "", s->session);
    add_row(rows, &n, "Session", value, 0, 0);
    snprintf(value, sizeof(value), "%llud %02lluh %02llum", (unsigned long long)(s->uptime / 86400),
             (unsigned long long)(s->uptime / 3600 % 24), (unsigned long long)(s->uptime / 60 % 60));
    add_row(rows, &n, "Uptime", value, 0, 0);
    value[0] = 0;
    size_t pos = 0;
    for (unsigned i = 0; i < s->package_managers; ++i) {
        int written = snprintf(value + pos, sizeof(value) - pos, "%s%llu (%s)", i ? ", " : "",
            (unsigned long long)s->packages[i].count, s->packages[i].manager);
        if (written < 0 || (size_t)written >= sizeof(value) - pos) break;
        pos += (size_t)written;
    }
    add_row(rows, &n, "Packages", *value ? value : "unavailable", 0, 0);
    snprintf(value, sizeof(value), "%s%s%s", s->shell, *s->shell_version ? " " : "", s->shell_version);
    add_row(rows, &n, "Shell", value, 0, 0);
    snprintf(value, sizeof(value), "%s%s%s", s->terminal, *s->terminal_version ? " " : "", s->terminal_version);
    add_row(rows, &n, "Terminal", value, 0, 0);
    add_row(rows, &n, "", "HARDWARE", 2, 0);
    add_row(rows, &n, "CPU", s->cpu, 0, 0);
    char topology[96];
    if (s->cores) snprintf(topology, sizeof(topology), "%u cores / %u threads", s->cores, s->threads);
    else snprintf(topology, sizeof(topology), "%u threads", s->threads);
    uint64_t hz = s->cpu_max_hz ? s->cpu_max_hz : s->cpu_observed_hz;
    if (hz) {
        char details[256];
        uint64_t centi = hz / 10000000 + (hz % 10000000 >= 5000000);
        snprintf(details, sizeof(details), "%s%s%llu.%02llu GHz %s", s->threads ? topology : "", s->threads ? " / " : "",
                 (unsigned long long)(centi / 100), (unsigned long long)(centi % 100), s->cpu_max_hz ? "max" : "observed");
        add_row(rows, &n, "", details, 3, 0);
    } else if (s->threads) add_row(rows, &n, "", topology, 3, 0);
    if (!s->gpus) add_row(rows, &n, "GPU", "not detected", 0, 0);
    for (unsigned i = 0; i < s->gpus; ++i) add_row(rows, &n, "GPU", s->gpu[i], 0, 0);
    if (s->ram_ok) {
        human(s->ram_used, a, sizeof(a)); human(s->ram_total, b, sizeof(b));
        double pct = (double)s->ram_used / (double)s->ram_total * 100;
        snprintf(value, sizeof(value), "%s / %s", a, b);
        add_row(rows, &n, "Memory", value, 4, pct);
    } else add_row(rows, &n, "Memory", "unavailable", 0, 0);
    if (s->disk_ok) {
        human(s->disk_used, a, sizeof(a)); human(s->disk_total, b, sizeof(b));

        double pct = (double)s->disk_used / (double)s->disk_total * 100;
        snprintf(value, sizeof(value), "%s / %s", a, b);
        add_row(rows, &n, "Disk", value, 4, pct);
        if (strcmp(o->disk, "/")) {
            char mount[1024]; clean(mount, sizeof(mount), o->disk);
            add_row(rows, &n, "Mount", mount, 0, 0);
        }
    } else add_row(rows, &n, "Disk", "unavailable", 0, 0);
    if (!o->compact) {
        add_row(rows, &n, "", "APPEARANCE", 2, 0);
        const char *theme = *s->appearance ? s->appearance : *s->colors ? s->colors : *s->gtk ? s->gtk : s->style;
        add_row(rows, &n, "Theme", theme, 0, 0);
        if (*s->icons) add_row(rows, &n, "Icons", s->icons, 0, 0);
    }
    return n;
}

static unsigned color_depth(bool color) {
    if (!color) return 0;
    const char *term = getenv("TERM"), *ct = getenv("COLORTERM");
    return (term && strstr(term, "256")) || (ct && (strstr(ct, "truecolor") || strstr(ct, "24bit"))) ? 256 : 8;
}

static Paint paint(unsigned colors, const char *palette) {
    Paint p = {"", "", "", "", "", ""};
    if (!colors) return p;
    p.accent = "\033[38;5;81m"; p.second = "\033[38;5;215m";
    if (!strcmp(palette, "ice")) { p.accent = "\033[38;5;117m"; p.second = "\033[38;5;147m"; }
    if (!strcmp(palette, "violet")) { p.accent = "\033[38;5;183m"; p.second = "\033[38;5;117m"; }
    if (!strcmp(palette, "mono")) p.accent = p.second = "\033[37m";
    p.dim = "\033[2m"; p.muted = "\033[38;5;245m"; p.reset = "\033[0m"; p.bold = "\033[1m";
    if (colors == 8) {
        p.accent = "\033[36m"; p.second = "\033[33m"; p.muted = "\033[2m";
        if (!strcmp(palette, "mono")) p.accent = p.second = "\033[37m";
    }
    return p;
}

static void draw_row(Buffer *b, const Row *r, size_t width, size_t progress_value_width, const Options *o, Paint p) {
    char text[2048];
    if (r->kind == 1) {
        clipped(text, sizeof(text), r->value, width, o->ascii);
        append(b, "%s%s%s%s", p.bold, p.accent, text, p.reset);
        return;
    }
    if (r->kind == 2) {
        char title[128]; snprintf(title, sizeof(title), "%s %s ", o->ascii ? "--" : "──", r->value);
        clipped(text, sizeof(text), title, width, o->ascii);
        append(b, "%s%s%s", p.muted, text, p.reset);
        size_t w = cells(text);
        while (w++ < width) append(b, "%s%s%s", p.dim, o->ascii ? "-" : "─", p.reset);
        return;
    }
    if (width < 14) {
        clipped(text, sizeof(text), r->value, width, o->ascii);
        append(b, "%s", text);
        return;
    }
    size_t key_width = width < 28 ? 6 : 8;
    char key[64]; clipped(key, sizeof(key), r->key, key_width, o->ascii);
    append(b, "%s%s%s", p.accent, key, p.reset);
    for (size_t i = cells(key); i < key_width + 1; ++i) append(b, " ");
    size_t available = width - key_width - 1;
    if (r->kind == 4 && !o->plain) {
        char suffix[32]; snprintf(suffix, sizeof(suffix), " %3.0f%%", r->percent);
        size_t value_width = cells(r->value), tail = strlen(suffix);
        size_t bar = available >= progress_value_width + tail + 5 ? available - progress_value_width - tail - 2 : 0;
        if (bar > 12) bar = 12;
        if (bar >= 3) {
            append(b, "%s", r->value);
            for (size_t i = value_width; i < progress_value_width + 2; ++i) append(b, " ");
            size_t filled = (size_t)(r->percent * (double)bar / 100.0 + 0.5);
            if (filled > bar) filled = bar;
            for (size_t i = 0; i < bar; ++i) append(b, "%s%s%s", i < filled ? p.second : p.dim,
                       o->ascii ? (i < filled ? "#" : ".") : (i < filled ? "━" : "─"), p.reset);
            append(b, "%s%s%s", p.second, suffix, p.reset);
            return;
        }
        snprintf(text, sizeof(text), "%s %2.0f%%", r->value, r->percent);
        char short_text[2048]; clipped(short_text, sizeof(short_text), text, available, o->ascii);
        append(b, "%s", short_text);
    } else {
        if (r->kind == 4) snprintf(text, sizeof(text), "%s (%2.0f%%)", r->value, r->percent);
        else copy(text, sizeof(text), r->value);
        char short_text[2048]; clipped(short_text, sizeof(short_text), text, available, o->ascii);
        append(b, "%s%s%s", r->kind == 3 ? p.muted : "", short_text, r->kind == 3 ? p.reset : "");
    }
}

void render(const System *s, const Options *o) {
    const char *term = getenv("TERM");
    bool tty = isatty(STDOUT_FILENO);
    bool color = o->color == COLOR_ALWAYS || (o->color == COLOR_AUTO && tty &&
                 !getenv("NO_COLOR") && (!term || strcmp(term, "dumb")));
    bool plain = o->plain || (!tty && !o->width && o->color != COLOR_ALWAYS) || (term && !strcmp(term, "dumb"));
    struct winsize ws = {0};
    if (tty) (void)ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws);
    unsigned width = o->width ? o->width : ws.ws_col ? ws.ws_col : 96;
    if (width > 240) width = 240;
    if (width < 1) width = 1;
    unsigned colors = color_depth(color);
    Paint p = paint(colors, o->palette);
    const Logo *logo = NULL;
    if (!plain && strcmp(o->logo, "none")) {
        logo = !strcmp(o->logo, "auto") ? system_logo(s) : find_logo(o->logo);
        if (o->compact || logo_width(logo) + 3 + 43 > width) {
            char small[TEXT + 16]; snprintf(small, sizeof(small), "%s_small", logo ? logo->name : s->id);
            const Logo *candidate = find_logo(small);
            if (candidate) logo = candidate;
        }
        if (logo_width(logo) + 3 + 28 > width) logo = NULL;
    }
    size_t lw = logo_width(logo), lh = logo_lines(logo);
    Row rows[64]; size_t n = build_rows(s, o, rows);
    size_t progress_value_width = 0;
    for (size_t i = 0; i < n; ++i) if (rows[i].kind == 4) {
        size_t w = cells(rows[i].value);
        if (w > progress_value_width) progress_value_width = w;
    }
    Buffer b = {0};
    size_t indent = plain || width < 55 ? 0 : 2;
    if (lw + indent + 3 + 28 > width) { logo = NULL; lw = lh = 0; }
    size_t panel = width - indent - (logo ? lw + 3 : 0);
    size_t top = n > lh ? (n - lh) / 2 : 0;
    size_t total = n > lh ? n : lh;
    if (!plain) {
        if (!o->compact) new_year_banner(&b, o, width, colors, ws.ws_row && ws.ws_row < total + 9);
        append(&b, "\n");
    }
    for (size_t i = 0; i < total; ++i) {
        for (size_t j = 0; j < indent; ++j) append(&b, " ");
        if (logo) {
            if (i >= top && i - top < lh) logo_line(&b, logo, i - top, color, lw, o->ascii);
            else for (size_t j = 0; j < lw; ++j) append(&b, " ");
            append(&b, "   ");
        }
        if (i < n) {
            if (plain && rows[i].kind == 2) {

                char title[1024]; clipped(title, sizeof(title), rows[i].value, panel, o->ascii);
                append(&b, "%s", title);
            } else draw_row(&b, &rows[i], panel, progress_value_width, o, p);
        }
        append(&b, "\n");
    }
    if (!plain) {
        append(&b, "\n");
        for (size_t j = 0; j < indent + (logo ? lw + 3 : 0); ++j) append(&b, " ");
        char foot[256]; snprintf(foot, sizeof(foot), "kor %s  %s  linux, in a spark", KOR_VERSION, o->ascii ? "/" : "·");
        char text[256]; clipped(text, sizeof(text), foot, panel, o->ascii);
        append(&b, "%s%s%s\n\n", p.muted, text, p.reset);
    }
    if (!flush_buffer(&b)) exit(1);
}

static void property(Buffer *b, const char *key, const char *value) {
    json_string(b, key); append(b, ":"); json_string(b, value);
}

void render_json(const System *s) {
    Buffer b = {0};
    append(&b, "{\"version\":\"" KOR_VERSION "\",");
    property(&b, "os", s->os); append(&b, ","); property(&b, "id", s->id); append(&b, ",");
    property(&b, "kernel", s->kernel); append(&b, ","); property(&b, "arch", s->arch); append(&b, ",");
    property(&b, "host", s->host); append(&b, ","); property(&b, "user", s->user); append(&b, ",");
    property(&b, "host_model", s->host_model); append(&b, ",\"shell\":{");
    property(&b, "name", s->shell); append(&b, ","); property(&b, "version", s->shell_version);
    append(&b, "},\"terminal\":{"); property(&b, "name", s->terminal); append(&b, ",");
    property(&b, "version", s->terminal_version); append(&b, "},\"packages\":{");
    for (unsigned i = 0; i < s->package_managers; ++i) {
        if (i) append(&b, ",");
        json_string(&b, s->packages[i].manager); append(&b, ":%llu", (unsigned long long)s->packages[i].count);
    }
    append(&b, "},");
    property(&b, "desktop", s->desktop); append(&b, ","); property(&b, "session", s->session);
    append(&b, ",\"uptime_seconds\":%llu,\"cpu\":{", (unsigned long long)s->uptime);
    property(&b, "model", s->cpu); append(&b, ",\"cores\":%u,\"threads\":%u,", s->cores, s->threads);
    append(&b, "\"max_frequency_hz\":%llu,\"observed_frequency_hz\":%llu},\"gpus\":[",
        (unsigned long long)s->cpu_max_hz, (unsigned long long)s->cpu_observed_hz);
    for (unsigned i = 0; i < s->gpus; ++i) { if (i) append(&b, ","); json_string(&b, s->gpu[i]); }
    append(&b, "],\"memory\":");
    if (s->ram_ok) append(&b, "{\"used_bytes\":%llu,\"total_bytes\":%llu}",
                 (unsigned long long)s->ram_used, (unsigned long long)s->ram_total);
    else append(&b, "null");
    append(&b, ",\"disk\":");
    if (s->disk_ok) append(&b, "{\"used_bytes\":%llu,\"total_bytes\":%llu,\"available_bytes\":%llu}",
                 (unsigned long long)s->disk_used, (unsigned long long)s->disk_total, (unsigned long long)s->disk_available);
    else append(&b, "null");
    append(&b, ",\"appearance\":{");
    property(&b, "theme", s->appearance); append(&b, ","); property(&b, "colors", s->colors);
    append(&b, ",\"inline_colors\":%s,", s->custom_colors ? "true" : "false");
    property(&b, "style", s->style); append(&b, ","); property(&b, "gtk_configured", s->gtk);
    append(&b, ","); property(&b, "icons", s->icons); append(&b, ","); property(&b, "cursor", s->cursor);
    append(&b, ","); property(&b, "gtk_icons", s->gtk_icons);
    append(&b, "}}\n");
    if (!flush_buffer(&b)) exit(1);
}
