#include "kor.h"
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

static uint64_t hash_bytes(uint64_t hash, const void *data, size_t len) {
    const unsigned char *p = data;
    while (len--) { hash ^= *p++; hash *= UINT64_C(1099511628211); }
    return hash;
}

static uint64_t signature(const char *path, const char *extra, bool directory) {
    struct stat st;
    if (stat(path, &st) || (directory ? !S_ISDIR(st.st_mode) : !S_ISREG(st.st_mode))) return 0;
    uint64_t h = hash_bytes(UINT64_C(14695981039346656037), path, strlen(path));
    for (unsigned i = 0; i < 2; ++i) {
        uint64_t fields[] = {(uint64_t)st.st_dev, (uint64_t)st.st_ino, (uint64_t)st.st_size,
            (uint64_t)st.st_mtim.tv_sec, (uint64_t)st.st_mtim.tv_nsec,
            (uint64_t)st.st_ctim.tv_sec, (uint64_t)st.st_ctim.tv_nsec};
        h = hash_bytes(h, fields, sizeof(fields));
        if (!extra || !*extra) break;
        if (stat(extra, &st)) memset(&st, 0, sizeof(st));
        extra = NULL;
    }
    return h ? h : 1;
}

static bool cache_read(const char *home, const char *manager, uint64_t sig, uint64_t *count) {
    if (!home || *home != '/') return false;
    char path[4096], text[128];
    if (snprintf(path, sizeof(path), "%s/kor/packages-%s", home, manager) >= (int)sizeof(path)) return false;
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) return false;
    struct stat st;
    bool ok = !fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_uid == geteuid() && st.st_size < (off_t)sizeof(text);
    ssize_t n = -1;
    if (ok) do { n = read(fd, text, sizeof(text) - 1); } while (n < 0 && errno == EINTR);
    close(fd);
    if (n <= 0) return false;
    text[n] = 0;
    uint64_t key, value;
    char trailing;
    if (sscanf(text, "KORPKG2 %" SCNx64 " %" SCNu64 " %c", &key, &value, &trailing) != 2 ||
        key != sig || value > UINT64_C(1000000000)) return false;
    *count = value;
    return true;
}

static bool make_cache_dir(char *path) {
    for (char *p = path + 1;; ++p) {
        if (*p && *p != '/') continue;
        char c = *p; *p = 0;
        if (mkdir(path, 0700) && errno != EEXIST) { *p = c; return false; }
        *p = c;
        if (!c) break;
    }
    struct stat st;
    return !lstat(path, &st) && S_ISDIR(st.st_mode) && st.st_uid == geteuid();
}

static void cache_write(const char *home, const char *manager, uint64_t sig, uint64_t count) {
    if (!home || *home != '/') return;
    char dir[4096], path[4096], temp[4096], text[128];
    if (snprintf(dir, sizeof(dir), "%s/kor", home) >= (int)sizeof(dir) || !make_cache_dir(dir)) return;
    if (snprintf(path, sizeof(path), "%s/packages-%s", dir, manager) >= (int)sizeof(path) ||
        snprintf(temp, sizeof(temp), "%s.XXXXXX", path) >= (int)sizeof(temp)) return;
    int fd = mkstemp(temp);
    if (fd < 0) return;
    (void)fcntl(fd, F_SETFD, FD_CLOEXEC);
    int len = snprintf(text, sizeof(text), "KORPKG2 %016" PRIx64 " %" PRIu64 "\n", sig, count);
    size_t pos = 0;
    while (pos < (size_t)len) {
        ssize_t n = write(fd, text + pos, (size_t)len - pos);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        pos += (size_t)n;
    }
    bool ok = !close(fd) && pos == (size_t)len;
    if (ok) (void)rename(temp, path);
    (void)unlink(temp);
}

typedef struct sqlite3 sqlite3;
typedef struct sqlite3_stmt sqlite3_stmt;

static bool rpm_count(const char *path, uint64_t *count) {
    void *lib = dlopen("libsqlite3.so.0", RTLD_LAZY | RTLD_LOCAL);
    if (!lib) return false;
    int (*open_db)(const char *, sqlite3 **, int, const char *);
    int (*prepare)(sqlite3 *, const char *, int, sqlite3_stmt **, const char **);
    int (*step)(sqlite3_stmt *);
    long long (*column)(sqlite3_stmt *, int);
    int (*finalize)(sqlite3_stmt *);
    int (*close_db)(sqlite3 *);
    void *symbols[] = {dlsym(lib, "sqlite3_open_v2"), dlsym(lib, "sqlite3_prepare_v2"),
        dlsym(lib, "sqlite3_step"), dlsym(lib, "sqlite3_column_int64"),
        dlsym(lib, "sqlite3_finalize"), dlsym(lib, "sqlite3_close")};
    for (size_t i = 0; i < COUNT(symbols); ++i) if (!symbols[i]) { dlclose(lib); return false; }
    _Static_assert(sizeof(open_db) == sizeof(void *), "POSIX function pointers required");
    memcpy(&open_db, &symbols[0], sizeof(open_db)); memcpy(&prepare, &symbols[1], sizeof(prepare));
    memcpy(&step, &symbols[2], sizeof(step)); memcpy(&column, &symbols[3], sizeof(column));
    memcpy(&finalize, &symbols[4], sizeof(finalize)); memcpy(&close_db, &symbols[5], sizeof(close_db));
    sqlite3 *db = NULL;
    sqlite3_stmt *stmt = NULL;
    bool ok = false;
    if (open_db(path, &db, 0x00000001 | 0x00008000, NULL) == 0 &&
        prepare(db, "SELECT count(*) FROM Name", -1, &stmt, NULL) == 0 && step(stmt) == 100) {
        long long value = column(stmt, 0);
        if (value >= 0 && value <= 1000000000) { *count = (uint64_t)value; ok = true; }
    }
    if (stmt) (void)finalize(stmt);
    if (db) (void)close_db(db);
    dlclose(lib);
    return ok;
}

static uint32_t le32(const unsigned char *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static bool ndb_count(const char *path, uint64_t *count) {
    unsigned char page[4096];
    struct stat st;
    FILE *f = fopen(path, "re");
    if (!f) return false;
    bool ok = false;
    if (flock(fileno(f), LOCK_SH | LOCK_NB) || fstat(fileno(f), &st) ||
        st.st_size < 4096 || st.st_size % 16 || fread(page, 1, sizeof(page), f) != sizeof(page) ||
        memcmp(page, "RpmP", 4) || le32(page + 4) != 0) goto done;
    uint32_t pages = le32(page + 12);
    uint64_t blocks = (uint64_t)st.st_size / 16, n = 0;
    if (!pages || pages > 65536 || (uint64_t)pages * 256 > blocks) goto done;
    for (uint32_t i = 0; i < pages; ++i) {
        if (i && fread(page, 1, sizeof(page), f) != sizeof(page)) goto done;
        for (size_t pos = i ? 0 : 32; pos < sizeof(page); pos += 16) {
            const unsigned char *slot = page + pos;
            if (memcmp(slot, "Slot", 4)) goto done;
            uint32_t start = le32(slot + 8), length = le32(slot + 12);
            if (!start) continue;
            if (!le32(slot + 4) || !length || start < pages * 256 || (uint64_t)start + length > blocks) goto done;
            ++n;
        }
    }
    *count = n;
    ok = true;
done:
    fclose(f);
    return ok;
}

static bool text_count(const char *path, bool dpkg, uint64_t *count) {
    FILE *f = fopen(path, "re");
    if (!f) return false;
    char line[8192];
    uint64_t n = 0, bytes = 0;
    bool start = true;
    while (fgets(line, sizeof(line), f)) {
        size_t len = strlen(line);
        bytes += len;
        if (bytes > UINT64_C(268435456)) { fclose(f); return false; }
        if (start) {
            if (dpkg && !strncmp(line, "Status:", 7)) {
                char desired[32], error[32], state[32], extra;
                if (sscanf(line + 7, "%31s %31s %31s %c", desired, error, state, &extra) == 3 && !strcmp(state, "installed")) ++n;
            } else if (!dpkg && !strncmp(line, "P:", 2) && line[2] && line[2] != '\n') ++n;
        }
        start = len && line[len - 1] == '\n';
    }
    bool ok = !ferror(f);
    fclose(f);
    if (ok) *count = n;
    return ok;
}

static bool subdir(DIR *dir, const struct dirent *e) {
    if (e->d_name[0] == '.') return false;
    if (e->d_type != DT_UNKNOWN) return e->d_type == DT_DIR;
    struct stat st;
    return !fstatat(dirfd(dir), e->d_name, &st, AT_SYMLINK_NOFOLLOW) && S_ISDIR(st.st_mode);
}

static bool pacman_count(const char *path, uint64_t *count) {
    DIR *dir = opendir(path);
    if (!dir) return false;
    uint64_t n = 0;
    struct dirent *e;
    while ((e = readdir(dir))) {
        if (!subdir(dir, e)) continue;
        char desc[512]; struct stat st;
        if (snprintf(desc, sizeof(desc), "%s/desc", e->d_name) < (int)sizeof(desc) &&
            !fstatat(dirfd(dir), desc, &st, 0) && S_ISREG(st.st_mode)) ++n;
    }
    closedir(dir);
    *count = n;
    return true;
}

static uint64_t flatpak_refs(const char *path, bool runtime) {
    DIR *refs = opendir(path);
    if (!refs) return 0;
    uint64_t n = 0;
    struct dirent *ref;
    while ((ref = readdir(refs))) {
        if (!subdir(refs, ref)) continue;
        size_t len = strlen(ref->d_name);
        if (runtime && ((len >= 7 && !strcmp(ref->d_name + len - 7, ".Locale")) ||
                        (len >= 6 && !strcmp(ref->d_name + len - 6, ".Debug")))) continue;
        char arch_path[4096];
        if (snprintf(arch_path, sizeof(arch_path), "%s/%s", path, ref->d_name) >= (int)sizeof(arch_path)) continue;
        DIR *arches = opendir(arch_path);
        if (!arches) continue;
        struct dirent *arch;
        while ((arch = readdir(arches))) {
            if (!subdir(arches, arch)) continue;
            char branch_path[4096];
            if (snprintf(branch_path, sizeof(branch_path), "%s/%s", arch_path, arch->d_name) >= (int)sizeof(branch_path)) continue;
            DIR *branches = opendir(branch_path);
            if (!branches) continue;
            struct dirent *branch;
            while ((branch = readdir(branches))) {
                if (!subdir(branches, branch)) continue;
                char active[512]; struct stat st;
                if (snprintf(active, sizeof(active), "%s/active", branch->d_name) < (int)sizeof(active) &&
                    !fstatat(dirfd(branches), active, &st, 0) && S_ISDIR(st.st_mode)) ++n;
            }
            closedir(branches);
        }
        closedir(arches);
    }
    closedir(refs);
    return n;
}

static uint64_t flatpak_signature(const char *base) {
    char path[4096];
    if (snprintf(path, sizeof(path), "%s/.changed", base) >= (int)sizeof(path)) return 0;
    uint64_t h = signature(path, NULL, false);
    if (!h) return 0;
    const char *types[] = {"app", "runtime"};
    for (size_t i = 0; i < COUNT(types); ++i) {
        if (snprintf(path, sizeof(path), "%s/%s", base, types[i]) >= (int)sizeof(path)) return 0;
        uint64_t part = signature(path, NULL, true);
        h = hash_bytes(h, &part, sizeof(part));
    }
    return h ? h : 1;
}

static uint64_t flatpak_count(const char *base, const char *cache_home, const char *cache_name) {
    uint64_t sig = flatpak_signature(base), count = 0;
    if (sig && cache_read(cache_home, cache_name, sig, &count)) return count;
    char path[4096];
    const char *types[] = {"app", "runtime"};
    for (size_t i = 0; i < COUNT(types); ++i)
        if (snprintf(path, sizeof(path), "%s/%s", base, types[i]) < (int)sizeof(path))
            count += flatpak_refs(path, i == 1);
    if (sig && flatpak_signature(base) == sig) cache_write(cache_home, cache_name, sig, count);
    return count;
}

static void add_package(System *s, const char *manager, uint64_t count) {
    if (!count || s->package_managers == MAX_PACKAGES) return;
    Package *p = &s->packages[s->package_managers++];
    copy(p->manager, sizeof(p->manager), manager);
    p->count = count;
}

void collect_packages_at(System *s, const char *root, const char *data_home, const char *cache_home) {
    s->package_managers = 0;
    enum source_kind { RPM_SQLITE, RPM_NDB, DPKG, PACMAN, APK };
    const struct { const char *manager, *file; enum source_kind kind; } sources[] = {
        {"rpm", "/usr/lib/sysimage/rpm/rpmdb.sqlite", RPM_SQLITE}, {"rpm", "/var/lib/rpm/rpmdb.sqlite", RPM_SQLITE},
        {"rpm", "/usr/lib/sysimage/rpm/Packages.db", RPM_NDB}, {"rpm", "/var/lib/rpm/Packages.db", RPM_NDB},
        {"dpkg", "/var/lib/dpkg/status", DPKG}, {"pacman", "/var/lib/pacman/local", PACMAN},
        {"apk", "/lib/apk/db/installed", APK}
    };
    bool have_rpm = false;
    for (size_t i = 0; i < COUNT(sources); ++i) {
        enum source_kind kind = sources[i].kind;
        bool rpm = kind == RPM_SQLITE || kind == RPM_NDB;
        if (rpm && have_rpm) continue;
        char path[4096], extra[4096] = "";
        if (snprintf(path, sizeof(path), "%s%s", root, sources[i].file) >= (int)sizeof(path)) continue;
        if (kind == RPM_SQLITE) {
            if (snprintf(extra, sizeof(extra), "%s-wal", path) >= (int)sizeof(extra)) continue;
        } else if (kind == PACMAN) {
            if (snprintf(extra, sizeof(extra), "%s/var/lib/pacman/db.lck", root) >= (int)sizeof(extra)) continue;
        }
        uint64_t sig = signature(path, extra, kind == PACMAN), count = 0;
        if (!sig) continue;
        bool ok = cache_read(cache_home, sources[i].manager, sig, &count);
        if (!ok) {
            if (kind == RPM_SQLITE) ok = rpm_count(path, &count);
            else if (kind == RPM_NDB) ok = ndb_count(path, &count);
            else if (kind == PACMAN) ok = pacman_count(path, &count);
            else ok = text_count(path, kind == DPKG, &count);
            if (ok && signature(path, extra, kind == PACMAN) == sig)
                cache_write(cache_home, sources[i].manager, sig, count);
        }
        if (ok) {
            add_package(s, sources[i].manager, count);
            if (rpm) have_rpm = true;
        }
    }
    uint64_t flatpak = 0;
    char system[4096] = "", user[4096];
    if (snprintf(system, sizeof(system), "%s/var/lib/flatpak", root) < (int)sizeof(system))
        flatpak = flatpak_count(system, cache_home, "flatpak-system");
    if (data_home && *data_home == '/' && snprintf(user, sizeof(user), "%s/flatpak", data_home) < (int)sizeof(user)) {
        struct stat a, b;
        bool same = !stat(system, &a) && !stat(user, &b) && a.st_dev == b.st_dev && a.st_ino == b.st_ino;
        if (!same) flatpak += flatpak_count(user, cache_home, "flatpak-user");
    }
    add_package(s, "flatpak", flatpak);
}

void collect_packages(System *s) {
    char data[4096] = "", cache[4096] = "";
    const char *home = getenv("HOME"), *xdg_data = getenv("XDG_DATA_HOME"), *xdg_cache = getenv("XDG_CACHE_HOME");
    if (xdg_data && *xdg_data == '/') copy(data, sizeof(data), xdg_data);
    else if (home && *home == '/') snprintf(data, sizeof(data), "%s/.local/share", home);
    if (xdg_cache && *xdg_cache == '/') copy(cache, sizeof(cache), xdg_cache);
    else if (home && *home == '/') snprintf(cache, sizeof(cache), "%s/.cache", home);
    collect_packages_at(s, "", data, cache);
}
