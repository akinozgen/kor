#include "kor.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static void setting(const char *file, const char *group, const char *key, char *out, size_t cap) {
    char value[TEXT];
    if (config_value(file, group, key, value, sizeof(value))) clean(out, cap, value);
}

void collect_theme(System *s) {
    const char *kde_session = getenv("KDE_FULL_SESSION");
    bool kde = strcasestr(s->desktop, "KDE") || (!*s->desktop && kde_session && !strcmp(kde_session, "true"));
    if (kde) {
        setting("kdeglobals", "KDE", "LookAndFeelPackage", s->appearance, sizeof(s->appearance));
        const char *prefix = "com.github.vinceliuice.";
        if (!strncmp(s->appearance, prefix, strlen(prefix)))
            memmove(s->appearance, s->appearance + strlen(prefix), strlen(s->appearance + strlen(prefix)) + 1);
        setting("kdeglobals", "General", "ColorScheme", s->colors, sizeof(s->colors));
        setting("kdeglobals", "KDE", "widgetStyle", s->style, sizeof(s->style));
        setting("kdeglobals", "Icons", "Theme", s->icons, sizeof(s->icons));
        setting("kcminputrc", "Mouse", "cursorTheme", s->cursor, sizeof(s->cursor));
        s->custom_colors = config_has_group("kdeglobals", "Colors:Window");
    }
    char gtk_theme[TEXT] = "", gtk_icons[TEXT] = "", gtk_cursor[TEXT] = "", dark[TEXT] = "";
    const char *gtk_file = "gtk-3.0/settings.ini";
    setting(gtk_file, "Settings", "gtk-theme-name", gtk_theme, sizeof(gtk_theme));
    if (!*gtk_theme) {
        gtk_file = "gtk-4.0/settings.ini";
        setting(gtk_file, "Settings", "gtk-theme-name", gtk_theme, sizeof(gtk_theme));
    }
    const char *override = getenv("GTK_THEME");
    if (override && *override) clean(gtk_theme, sizeof(gtk_theme), override);
    setting(gtk_file, "Settings", "gtk-application-prefer-dark-theme", dark, sizeof(dark));
    setting(gtk_file, "Settings", "gtk-icon-theme-name", gtk_icons, sizeof(gtk_icons));
    setting(gtk_file, "Settings", "gtk-cursor-theme-name", gtk_cursor, sizeof(gtk_cursor));
    if (*gtk_theme) {
        char joined[TEXT + 16];
        snprintf(joined, sizeof(joined), "%s%s", gtk_theme,
                 (!(override && *override) && (!strcasecmp(dark, "true") || !strcmp(dark, "1"))) ? " (dark)" : "");
        clean(s->gtk, sizeof(s->gtk), joined);
    }
    if (!*s->icons) copy(s->icons, sizeof(s->icons), gtk_icons);
    copy(s->gtk_icons, sizeof(s->gtk_icons), gtk_icons);
    if (!*s->cursor) copy(s->cursor, sizeof(s->cursor), gtk_cursor);
    if (!kde && !*s->appearance) copy(s->appearance, sizeof(s->appearance), gtk_theme);
}
