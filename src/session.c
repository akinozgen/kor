#include "kor.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

static const char *base_name(const char *path) {
    const char *p = strrchr(path, '/');
    p = p ? p + 1 : path;
    while (*p == '-') ++p;
    return p;
}

static bool shell_name(const char *name) {
    const char *names[] = {"sh", "bash", "zsh", "fish", "dash", "ksh", "mksh", "yash",
                          "csh", "tcsh", "nu", "nushell", "elvish", "xonsh", "pwsh", "ion"};
    for (size_t i = 0; i < COUNT(names); ++i) if (!strcmp(name, names[i])) return true;
    return false;
}

static const char *terminal_name(const char *name) {
    const struct { const char *process, *label; } terms[] = {
        {"konsole", "Konsole"}, {"kitty", "kitty"}, {"alacritty", "Alacritty"},
        {"wezterm-gui", "WezTerm"}, {"wezterm", "WezTerm"}, {"ghostty", "Ghostty"},
        {"gnome-terminal", "GNOME Terminal"}, {"gnome-terminal-", "GNOME Terminal"},
        {"foot", "foot"}, {"footclient", "foot"}, {"xterm", "xterm"}, {"urxvt", "urxvt"},
        {"xfce4-terminal", "Xfce Terminal"}, {"tilix", "Tilix"}, {"terminator", "Terminator"},
        {"terminology", "Terminology"}, {"st", "st"}, {"ptyxis", "Ptyxis"}, {"kgx", "GNOME Console"},
        {"rio", "Rio"}, {"contour", "Contour"}, {"vscode", "VS Code"}
    };
    for (size_t i = 0; i < COUNT(terms); ++i) if (!strcasecmp(name, terms[i].process)) return terms[i].label;
    return NULL;
}

void collect_session_at(System *s, const char *proc, long pid) {
    s->shell[0] = s->shell_version[0] = s->terminal[0] = s->terminal_version[0] = 0;
    for (unsigned i = 0; i < 32 && pid > 0; ++i) {
        char path[4096], stat[4096], comm[TEXT];
        if (snprintf(path, sizeof(path), "%s/%ld/stat", proc, pid) >= (int)sizeof(path) || !read_file(path, stat, sizeof(stat))) break;
        char *open = strchr(stat, '('), *close = strrchr(stat, ')');
        if (!open || !close || close <= open || (size_t)(close - open - 1) >= sizeof(comm)) break;
        memcpy(comm, open + 1, (size_t)(close - open - 1)); comm[close - open - 1] = 0;
        const char *name = base_name(comm);
        if (!*s->shell && shell_name(name)) clean(s->shell, sizeof(s->shell), name);
        const char *term = terminal_name(name);
        if (!*s->terminal && term) copy(s->terminal, sizeof(s->terminal), term);
        if (*s->shell && *s->terminal) break;
        char state; long parent;
        if (sscanf(close + 1, " %c %ld", &state, &parent) != 2 || parent == pid) break;
        pid = parent;
    }
    const char *shell = getenv("SHELL");
    if (!*s->shell && shell && *shell) clean(s->shell, sizeof(s->shell), base_name(shell));
    const char *shell_version = !strcmp(s->shell, "zsh") ? getenv("ZSH_VERSION") :
        !strcmp(s->shell, "bash") ? getenv("BASH_VERSION") :
        !strcmp(s->shell, "fish") ? getenv("FISH_VERSION") : NULL;
    if (shell_version) clean(s->shell_version, sizeof(s->shell_version), shell_version);

    const char *program = getenv("TERM_PROGRAM"), *version = getenv("TERM_PROGRAM_VERSION");
    if (!*s->terminal && program && *program) {
        const char *label = terminal_name(program);
        clean(s->terminal, sizeof(s->terminal), label ? label : program);
    }
    if (program && version && *version) {
        const char *label = terminal_name(program);
        if (!strcasecmp(s->terminal, label ? label : program)) clean(s->terminal_version, sizeof(s->terminal_version), version);
    }
    const char *konsole = getenv("KONSOLE_VERSION");
    if ((!*s->terminal || !strcmp(s->terminal, "Konsole")) && konsole && *konsole &&
        strspn(konsole, "0123456789") == strlen(konsole)) {
        uint64_t v;
        if (number(konsole, &v) && v > 0 && v <= 99999999) {
            copy(s->terminal, sizeof(s->terminal), "Konsole");
            snprintf(s->terminal_version, sizeof(s->terminal_version), "%llu.%02llu.%llu",
                (unsigned long long)(v / 10000), (unsigned long long)(v / 100 % 100), (unsigned long long)(v % 100));
        }
    }
    if (!*s->terminal && getenv("KITTY_PID")) copy(s->terminal, sizeof(s->terminal), "kitty");
    const char *term = getenv("TERM");
    if (!*s->terminal && term && !strcmp(term, "linux")) copy(s->terminal, sizeof(s->terminal), "Linux console");
}

void collect_session(System *s) {
    collect_session_at(s, "/proc", (long)getppid());
}
