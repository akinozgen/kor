#include "kor.h"
#include <stdlib.h>
#include <string.h>

typedef struct {
    const char *wire, *lamps[4], *digits[3];
} Lights;

#define INK(n) "\033[38;5;" #n "m"
enum { YEAR_WIDTH = 15, BURST_WIDTH = 11, CENTER_WIDTH = YEAR_WIDTH + 2 * (BURST_WIDTH + 4) };

static Lights lights(const char *palette, unsigned colors) {
    if (!colors) return (Lights){"", {"", "", "", ""}, {"", "", ""}};
    if (!strcmp(palette, "mono"))
        return (Lights){"\033[2m", {"\033[0m", "\033[0m", "\033[0m", "\033[0m"}, {"\033[1m", "\033[1m", "\033[1m"}};
    if (colors == 8)
        return (Lights){"\033[37m", {"\033[36m", "\033[33m", "\033[35m", "\033[31m"}, {"\033[37m", "\033[33m", "\033[33m"}};
    if (!strcmp(palette, "ice"))
        return (Lights){INK(67), {INK(87), INK(159), INK(147), INK(111)}, {INK(195), INK(117), INK(75)}};
    if (!strcmp(palette, "violet"))
        return (Lights){INK(103), {INK(183), INK(117), INK(212), INK(141)}, {INK(225), INK(219), INK(177)}};
    return (Lights){INK(245), {INK(81), INK(221), INK(213), INK(209)}, {INK(229), INK(221), INK(209)}};
}

int new_year_at(const struct tm *date, bool force) {
    bool december = date->tm_mon == 11 && date->tm_mday >= 20;
    bool january = date->tm_mon == 0 && date->tm_mday <= 5;
    if (!force && !december && !january) return 0;
    return date->tm_year + 1900 + (date->tm_mon != 0);
}

static void garland(Buffer *b, const Lights *p, unsigned row, unsigned width, unsigned start) {
    unsigned count = width / 15;
    if (!count) {
        append(b, "%*s", (int)width, "");
        return;
    }
    for (unsigned i = 0; i < count; ++i) {
        unsigned span = width / count + (i < width % count);
        unsigned k = (start + 3 * i) % 4;
        if (row == 0) {
            append(b, "%s⠑⠢⢄⡀%*s⋆%*s⢀⡠⠔⠊", p->wire, (int)(span - 9) / 2, "", (int)(span - 8) / 2, "");
        } else if (row == 1) {
            append(b, "%s ⠐●⠂%s⠉⠒⠤", p->lamps[k], p->wire);
            for (unsigned j = 14; j < span; ++j) append(b, "⠤");
            append(b, "⠤⠒⠉%s⠐●⠂ ", p->lamps[(k + 2) % 4]);
        } else {
            append(b, "%*s%s˚ ✦ ˚%*s", (int)(span - 5) / 2, "", p->lamps[(k + 1) % 4], (int)(span - 4) / 2, "");
        }
    }
}

static void fireworks(Buffer *b, const Lights *p, unsigned width, unsigned year, const char *reset) {
    static const char *const digit[10][3] = {
        {"⣴⠶⣦", "⣿ ⣿", "⠻⠶⠟"}, {"⢀⣶ ", " ⣿ ", "⠴⠿⠦"},
        {"⣶⠶⣦", "⣴⠶⠛", "⠿⠶⠶"}, {"⠶⠶⣦", " ⠶⣿", "⠶⠶⠟"},
        {"⣰ ⣶", "⠿⠶⣿", "  ⠿"}, {"⣶⠶⠶", "⠻⠶⣦", "⠶⠶⠟"},
        {"⣴⠶⠶", "⣿⠶⣦", "⠻⠶⠟"}, {"⠶⠶⣿", " ⣰⠏", " ⠿ "},
        {"⣴⠶⣦", "⣿⠶⣿", "⠻⠶⠟"}, {"⣴⠶⣦", "⠻⠶⣿", "⠶⠶⠟"}
    };
    static const char *const burst[] = {" · ⠢⡀╷⢀⠔ ˚ ", "⠒⠒⠂  ✦  ⠐⠒⠒", " ˚ ⡠⠊╵⠑⢄ · "};
    unsigned side = (width - CENTER_WIDTH) / 2;
    for (unsigned row = 0; row < 3; ++row) {
        append(b, "  ");
        garland(b, p, row, side, 3);
        append(b, "  %s%s  %s", p->lamps[0], burst[row], p->digits[row]);
        for (unsigned place = 1000; place; place /= 10)
            append(b, "%s%s", digit[year / place % 10][row], place > 1 ? " " : "");
        append(b, "  %s%s  ", p->lamps[2], burst[row]);
        garland(b, p, row, side, 0);
        append(b, "%s\n", reset);
    }
}

static void short_banner(Buffer *b, const Lights *p, unsigned width, int year, bool ascii) {
    unsigned side = (width - 16) / 2;
    unsigned bulbs = side > 3 ? (side - 3) / 9 : 0;
    append(b, "%*s", (int)(side - bulbs * 9), "");
    for (unsigned i = 0; i < 2; ++i) {
        if (i) append(b, "%s%s  %s%04d  %s%s", p->lamps[0], ascii ? ".*-*" : "·⋆─✦",
                      p->digits[1], year, p->lamps[2], ascii ? "*-*." : "✦─⋆·");
        for (unsigned j = 0; j < bulbs; ++j)
            append(b, "%s%s%s%s%s%s", p->wire, ascii ? " '-." : " ⠑⠢⢄",
                   p->lamps[(j + 3 * i) % 4], ascii ? "o" : "●", p->wire, ascii ? ".-' " : "⡠⠔⠊ ");
    }
}

void new_year_banner(Buffer *b, const Options *o, unsigned width, unsigned colors, bool short_view) {
    const char *setting = getenv("KOR_NEW_YEAR");
    if (width < 16 || (setting && !strcmp(setting, "0"))) return;
    time_t now = time(NULL);
    struct tm local;
    if (now == (time_t)-1 || !localtime_r(&now, &local)) return;
    int year = new_year_at(&local, setting && !strcmp(setting, "1"));
    if (year < 1 || year > 9999) return;
    Lights p = lights(o->palette, colors);
    const char *reset = colors ? "\033[0m" : "";
    if (short_view || width < CENTER_WIDTH + 4 || o->ascii) {
        short_banner(b, &p, width, year, o->ascii);
        append(b, "%s", reset);
        if (!short_view) append(b, "\n");
    } else {
        append(b, "\n");
        fireworks(b, &p, width - 4, (unsigned)year, reset);
    }
}
