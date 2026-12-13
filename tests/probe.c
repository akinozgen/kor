#include "kor.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv) {
    System s = {0};
    if (argc == 5 && !strcmp(argv[1], "packages")) {
        collect_packages_at(&s, argv[2], argv[3], argv[4]);
        Buffer b = {0}; append(&b, "{");
        for (unsigned i = 0; i < s.package_managers; ++i) {
            if (i) append(&b, ",");
            json_string(&b, s.packages[i].manager); append(&b, ":%llu", (unsigned long long)s.packages[i].count);
        }
        append(&b, "}\n"); return flush_buffer(&b) ? 0 : 1;
    }
    if (argc == 3 && !strcmp(argv[1], "host")) {
        collect_host_at(&s, argv[2]); puts(s.host_model); return 0;
    }
    if (argc == 3 && !strcmp(argv[1], "freq")) {
        collect_cpu_frequency_at(&s, argv[2]); printf("%llu\n", (unsigned long long)s.cpu_max_hz); return 0;
    }
    if (argc == 4 && !strcmp(argv[1], "session")) {
        collect_session_at(&s, argv[2], strtol(argv[3], NULL, 10));
        Buffer b = {0}; append(&b, "["); json_string(&b, s.shell); append(&b, ",");
        json_string(&b, s.shell_version); append(&b, ","); json_string(&b, s.terminal);
        append(&b, ","); json_string(&b, s.terminal_version); append(&b, "]\n");
        return flush_buffer(&b) ? 0 : 1;
    }
    return 2;
}
