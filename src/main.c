#include "kor.h"
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void help(void) {
    puts("kor " KOR_VERSION " - Linux, in a spark\n\n"
         "Usage: kor [options]\n\n"
         "  --logo NAME       auto, none, or a built-in logo name\n"
         "  --list-logos      List the built-in Fastfetch ASCII collection\n"
         "  --palette NAME    ember (default), ice, violet, mono\n"
         "  --color MODE      auto, always, never; honors NO_COLOR\n"
         "  --width N         Override terminal width (1..240)\n"
         "  --compact         Small logo and essential system information\n"
         "  --ascii           Use ASCII characters throughout\n"
         "  --plain           Text output without logo or decorative bars\n"
         "  --json            Machine-readable current system data\n"
         "  --disk PATH       Filesystem to report (default /)\n"
         "  --credits         Third-party sources and license information\n"
         "  --version         Show version\n"
         "  -h, --help        Show this help\n\n"
         "Theme fields describe configured KDE/GTK settings.\n"
         "No commands, graphics APIs, network or desktop IPC are started.");
}

int main(int argc, char **argv) {
    Options o = {.color = COLOR_AUTO, .logo = "auto", .palette = "ember", .disk = "/"};

    const char *locale = getenv("LC_ALL");
    if (!locale || !*locale) locale = getenv("LC_CTYPE");
    if (!locale || !*locale) locale = getenv("LANG");
    if (locale && (!strcmp(locale, "C") || !strcmp(locale, "POSIX"))) o.ascii = true;
    for (int i = 1; i < argc; ++i) {
        const char *arg = argv[i];
        if (!strcmp(arg, "--help") || !strcmp(arg, "-h")) { help(); return 0; }
        if (!strcmp(arg, "--version")) { puts("kor " KOR_VERSION); return 0; }
        if (!strcmp(arg, "--credits")) { credits(); return 0; }
        if (!strcmp(arg, "--list-logos")) { list_logos(); return 0; }
        if (!strcmp(arg, "--ascii")) o.ascii = true;
        else if (!strcmp(arg, "--plain")) o.plain = true;
        else if (!strcmp(arg, "--json")) o.json = true;
        else if (!strcmp(arg, "--compact")) o.compact = true;
        else if (!strcmp(arg, "--logo") || !strcmp(arg, "--palette") || !strcmp(arg, "--color") ||
                 !strcmp(arg, "--width") || !strcmp(arg, "--disk")) {
            if (++i == argc) { fprintf(stderr, "kor: %s needs a value\n", arg); return 2; }
            const char *value = argv[i];
            if (!strcmp(arg, "--logo")) {
                if (strcmp(value, "auto") && strcmp(value, "none") && !find_logo(value)) {
                    fputs("kor: unknown logo; use --list-logos\n", stderr); return 2;
                }
                o.logo = value;
            } else if (!strcmp(arg, "--palette")) {
                if (strcmp(value, "ember") && strcmp(value, "ice") && strcmp(value, "violet") && strcmp(value, "mono")) {
                    fputs("kor: palette must be ember, ice, violet or mono\n", stderr); return 2;
                }
                o.palette = value;
            } else if (!strcmp(arg, "--color")) {
                if (!strcmp(value, "auto")) o.color = COLOR_AUTO;
                else if (!strcmp(value, "always")) o.color = COLOR_ALWAYS;
                else if (!strcmp(value, "never")) o.color = COLOR_NEVER;
                else { fputs("kor: color must be auto, always or never\n", stderr); return 2; }
            } else if (!strcmp(arg, "--disk")) o.disk = value;
            else {
                uint64_t width;
                if (!number(value, &width) || width < 1 || width > 240 || strspn(value, "0123456789") != strlen(value)) {
                    fputs("kor: width must be an integer from 1 to 240\n", stderr); return 2;
                }
                o.width = (unsigned)width;
            }
        } else { fputs("kor: unknown option; use --help\n", stderr); return 2; }
    }
    System s;
    collect(&s, &o);
    if (o.json) render_json(&s);
    else render(&s, &o);
    return 0;
}
