#include "kor.h"
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/statvfs.h>
#include <sys/utsname.h>
#include <time.h>

#include "pci.inc"

const char *pci_name(uint32_t key) {
    size_t lo = 0, hi = COUNT(pci_devices);
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        if (pci_devices[mid].key < key) lo = mid + 1;
        else hi = mid;
    }
    return lo < COUNT(pci_devices) && pci_devices[lo].key == key ? pci_names + pci_devices[lo].offset : NULL;
}

static bool proc_number(const char *text, const char *key, uint64_t *out) {
    size_t len = strlen(key);
    for (const char *p = text; *p;) {
        const char *end = strchr(p, '\n');
        if (!end) end = p + strlen(p);
        if (!strncmp(p, key, len) && p[len] == ':') {
            char value[128];
            size_t n = (size_t)(end - p) - len - 1;
            if (n >= sizeof(value)) return false;
            memcpy(value, p + len + 1, n); value[n] = 0;
            return number(value, out);
        }
        p = *end ? end + 1 : end;
    }
    return false;
}

void parse_memory(System *s, const char *text) {
    uint64_t total, available;
    s->ram_ok = false;
    if (proc_number(text, "MemTotal", &total) && proc_number(text, "MemAvailable", &available) &&
        total && total <= UINT64_MAX / 1024 && available <= total) {
        s->ram_total = total * 1024;
        s->ram_used = (total - available) * 1024;
        s->ram_ok = true;
    }
}

void parse_cpu(System *s, const char *text) {
    struct { unsigned socket, core; } seen[4096];
    size_t unique = 0;
    unsigned socket = 0, core = 0;
    bool have_socket = false, have_core = false, record = false, complete = true;
    s->threads = s->cores = 0;
    s->cpu_observed_hz = 0;
    for (const char *p = text;;) {
        const char *end = strchr(p, '\n');
        if (!end) end = p + strlen(p);
        size_t n = (size_t)(end - p);
        char line[2048];
        if (n < sizeof(line)) {
            memcpy(line, p, n); line[n] = 0; trim(line);
            if (!*line || !*p) {
                if (record) {
                    ++s->threads;
                    if (have_core && have_socket && unique < COUNT(seen)) {
                        bool exists = false;
                        for (size_t i = 0; i < unique; ++i)
                            if (seen[i].socket == socket && seen[i].core == core) { exists = true; break; }
                        if (!exists) { seen[unique].socket = socket; seen[unique++].core = core; }
                    } else complete = false;
                }
                record = have_core = have_socket = false;
            } else {
                char *colon = strchr(line, ':');
                if (colon) {
                    *colon = 0; trim(line);
                    char *value = colon + 1; trim(value);
                    uint64_t v;
                    if (!strcmp(line, "processor")) record = true;
                    else if (!strcmp(line, "physical id") && number(value, &v) && v <= UINT32_MAX) {
                        socket = (unsigned)v; have_socket = true;
                    } else if (!strcmp(line, "core id") && number(value, &v) && v <= UINT32_MAX) {
                        core = (unsigned)v; have_core = true;
                    } else if (!strcmp(line, "cpu MHz")) {
                        errno = 0;
                        char *tail;
                        double mhz = strtod(value, &tail);
                        if (!errno && tail != value && !*tail && mhz > 0 && mhz < 1000000) {
                            uint64_t hz = (uint64_t)(mhz * 1000000 + 0.5);
                            if (hz > s->cpu_observed_hz) s->cpu_observed_hz = hz;
                        }
                    } else if (!*s->cpu && (!strcmp(line, "model name") || !strcmp(line, "Hardware") ||
                                           !strcmp(line, "Processor"))) clean(s->cpu, sizeof(s->cpu), value);
                }
            }
        }
        if (!*end) {
            if (record) {

                ++s->threads;
                if (have_core && have_socket && unique < COUNT(seen)) {
                    bool exists = false;
                    for (size_t i = 0; i < unique; ++i)
                        if (seen[i].socket == socket && seen[i].core == core) exists = true;
                    if (!exists) { seen[unique].socket = socket; seen[unique++].core = core; }
                } else complete = false;
            }
            break;
        }
        p = end + 1;
    }
    if (complete) s->cores = (unsigned)unique;
}

void collect_cpu_frequency_at(System *s, const char *root) {
    char base[4096];
    s->cpu_max_hz = 0;
    if (snprintf(base, sizeof(base), "%s/sys/devices/system/cpu/cpufreq", root) >= (int)sizeof(base)) return;
    DIR *dir = opendir(base);
    if (!dir) return;
    struct dirent *e;
    while ((e = readdir(dir))) {
        if (strncmp(e->d_name, "policy", 6) || !e->d_name[6] ||
            strspn(e->d_name + 6, "0123456789") != strlen(e->d_name + 6)) continue;
        char path[4096], text[128]; uint64_t khz;
        if (snprintf(path, sizeof(path), "%s/%s/cpuinfo_max_freq", base, e->d_name) >= (int)sizeof(path)) continue;
        if (read_file(path, text, sizeof(text)) && number(text, &khz) && khz > 0 && khz <= UINT64_MAX / 1000 &&
            khz * 1000 > s->cpu_max_hz) s->cpu_max_hz = khz * 1000;
    }
    closedir(dir);
}

static bool host_value(const char *root, const char *file, char *out, size_t cap) {
    char path[4096], text[TEXT];
    if (snprintf(path, sizeof(path), "%s%s", root, file) >= (int)sizeof(path) || !read_file(path, text, sizeof(text))) return false;
    clean(out, cap, text);
    const char *empty[] = {"System Product Name", "System Version", "To Be Filled By O.E.M.",
                          "Default string", "Not Specified", "Not Applicable", "Unknown", "None", "OEM"};
    for (size_t i = 0; i < COUNT(empty); ++i) if (!strcasecmp(out, empty[i])) out[0] = 0;
    return *out != 0;
}

void collect_host_at(System *s, const char *root) {
    char vendor[TEXT] = "", model[TEXT] = "", text[TEXT * 2 + 2];
    (void)host_value(root, "/sys/class/dmi/id/sys_vendor", vendor, sizeof(vendor));
    if (!host_value(root, "/sys/class/dmi/id/product_name", model, sizeof(model))) {
        vendor[0] = 0;
        (void)host_value(root, "/sys/class/dmi/id/board_vendor", vendor, sizeof(vendor));
        (void)host_value(root, "/sys/class/dmi/id/board_name", model, sizeof(model));
    }
    if (!strcasecmp(vendor, "ASUSTeK COMPUTER INC.")) copy(vendor, sizeof(vendor), "ASUS");
    if (!*model) {
        vendor[0] = 0;
        if (!host_value(root, "/sys/firmware/devicetree/base/model", model, sizeof(model)))
            (void)host_value(root, "/proc/device-tree/model", model, sizeof(model));
    }
    if (!*model) s->host_model[0] = 0;
    else {
        snprintf(text, sizeof(text), "%s%s%s", *vendor && !strcasestr(model, vendor) ? vendor : "",
                 *vendor && !strcasestr(model, vendor) ? " " : "", model);
        clean(s->host_model, sizeof(s->host_model), text);
    }
}

static void os_info(System *s) {
    char data[32768], value[TEXT];
    if (read_file("/etc/os-release", data, sizeof(data)) || read_file("/usr/lib/os-release", data, sizeof(data))) {
        if (key_value(data, NULL, "PRETTY_NAME", value, sizeof(value))) clean(s->os, sizeof(s->os), value);
        if (key_value(data, NULL, "ID", value, sizeof(value))) clean(s->id, sizeof(s->id), value);
        if (key_value(data, NULL, "ID_LIKE", value, sizeof(value))) clean(s->like, sizeof(s->like), value);
    }
}

static bool card_node(const char *name) {
    if (strncmp(name, "card", 4) || !isdigit((unsigned char)name[4])) return false;
    for (const char *p = name + 4; *p; ++p) if (!isdigit((unsigned char)*p)) return false;
    return true;
}

static bool field(const char *data, const char *key, char *out, size_t cap) {
    size_t len = strlen(key);
    for (const char *p = data; *p;) {
        const char *end = strchr(p, '\n');
        if (!end) end = p + strlen(p);
        if (!strncmp(p, key, len) && (p[len] == '=' || p[len] == ':')) {
            size_t n = (size_t)(end - p) - len - 1;
            if (n >= cap) n = cap - 1;
            memcpy(out, p + len + 1, n); out[n] = 0; trim(out);
            return true;
        }
        p = *end ? end + 1 : end;
    }
    return false;
}

static void add_gpu(System *s, const char *uevent, char bdfs[MAX_GPU][64]) {
    if (s->gpus >= MAX_GPU) return;
    char path[4096], data[8192], id[64] = "", bdf[64] = "", model[TEXT] = "";
    if (!read_file(uevent, data, sizeof(data))) return;
    field(data, "PCI_ID", id, sizeof(id));
    field(data, "PCI_SLOT_NAME", bdf, sizeof(bdf));
    bool duplicate = false;
    for (unsigned i = 0; i < s->gpus; ++i)
        if (*bdf && !strcmp(bdf, bdfs[i])) duplicate = true;
    if (duplicate) return;
    unsigned vendor = 0, device = 0;
    if (sscanf(id, "%x:%x", &vendor, &device) != 2 || vendor > 65535 || device > 65535) return;
    if (vendor == 0x10de && *bdf) {
        snprintf(path, sizeof(path), "/proc/driver/nvidia/gpus/%s/information", bdf);
        if (read_file(path, data, sizeof(data))) field(data, "Model", model, sizeof(model));
    }
    if (!*model) {
        const char *name = pci_name((vendor << 16) | device);
        const char *brand = vendor == 0x10de ? "NVIDIA" : vendor == 0x1002 ? "AMD" : vendor == 0x8086 ? "Intel" : "GPU";
        if (name) {

            const char *open = strrchr(name, '['), *close = strrchr(name, ']');
            if (open && close && close > open && (vendor == 0x10de || vendor == 0x1002))
                snprintf(model, sizeof(model), "%s %.*s", brand, (int)(close - open - 1), open + 1);
            else snprintf(model, sizeof(model), "%s %s", brand, name);
        } else snprintf(model, sizeof(model), "%s [%04x:%04x]", brand, vendor, device);
    }
    clean(s->gpu[s->gpus], sizeof(s->gpu[0]), model);
    copy(bdfs[s->gpus], sizeof(bdfs[0]), bdf);
    ++s->gpus;
}

static void gpu_info(System *s) {
    DIR *dir = opendir("/sys/class/drm");
    char bdfs[MAX_GPU][64] = {{0}};
    if (dir) {
        struct dirent *entry;
        while ((entry = readdir(dir)) && s->gpus < MAX_GPU) {
            if (!card_node(entry->d_name)) continue;
            char path[4096];
            snprintf(path, sizeof(path), "/sys/class/drm/%s/device/uevent", entry->d_name);
            add_gpu(s, path, bdfs);
        }
        closedir(dir);
    }

    if (!s->gpus && (dir = opendir("/sys/bus/pci/devices"))) {
        struct dirent *entry;
        while ((entry = readdir(dir)) && s->gpus < MAX_GPU) {
            if (entry->d_name[0] == '.') continue;
            char path[4096], class_id[64];
            snprintf(path, sizeof(path), "/sys/bus/pci/devices/%s/class", entry->d_name);
            if (!read_file(path, class_id, sizeof(class_id)) || strncmp(class_id, "0x03", 4)) continue;
            snprintf(path, sizeof(path), "/sys/bus/pci/devices/%s/uevent", entry->d_name);
            add_gpu(s, path, bdfs);
        }
        closedir(dir);
    }

    for (unsigned i = 0; i < s->gpus; ++i) for (unsigned j = i + 1; j < s->gpus; ++j) {
        if (strcmp(s->gpu[i], s->gpu[j]) > 0) {
            char tmp[TEXT]; copy(tmp, sizeof(tmp), s->gpu[i]);
            copy(s->gpu[i], sizeof(s->gpu[0]), s->gpu[j]); copy(s->gpu[j], sizeof(s->gpu[0]), tmp);
        }
    }
}

void collect(System *s, const Options *o) {
    memset(s, 0, sizeof(*s));
    struct utsname u;
    if (!uname(&u)) {
        clean(s->kernel, sizeof(s->kernel), u.release);
        clean(s->arch, sizeof(s->arch), u.machine);
        clean(s->host, sizeof(s->host), u.nodename);
    }
    const char *user = getenv("USER");
    clean(s->user, sizeof(s->user), user ? user : "user");
    const char *de = getenv("XDG_CURRENT_DESKTOP");
    if (!de || !*de) de = getenv("XDG_SESSION_DESKTOP");
    clean(s->desktop, sizeof(s->desktop), de ? de : "");
    const char *session = getenv("XDG_SESSION_TYPE");
    clean(s->session, sizeof(s->session), session ? session : "");
    os_info(s);
    static char cpu[1048576];
    if (read_file("/proc/cpuinfo", cpu, sizeof(cpu))) parse_cpu(s, cpu);
    collect_cpu_frequency_at(s, "");
    collect_host_at(s, "");
    collect_session(s);
    collect_packages(s);
    char mem[16384];
    if (read_file("/proc/meminfo", mem, sizeof(mem))) parse_memory(s, mem);
    gpu_info(s);
    struct statvfs fs;
    if (!statvfs(o->disk, &fs) && fs.f_frsize && fs.f_blocks && fs.f_bfree <= fs.f_blocks &&
        fs.f_bavail <= fs.f_blocks && fs.f_blocks <= UINT64_MAX / fs.f_frsize) {
        s->disk_total = (uint64_t)fs.f_blocks * fs.f_frsize;
        s->disk_used = (uint64_t)(fs.f_blocks - fs.f_bfree) * fs.f_frsize;
        s->disk_available = (uint64_t)fs.f_bavail * fs.f_frsize;
        s->disk_ok = true;
    }
    struct timespec ts;
    if (!clock_gettime(CLOCK_BOOTTIME, &ts) && ts.tv_sec >= 0) s->uptime = (uint64_t)ts.tv_sec;
    collect_theme(s);
}
