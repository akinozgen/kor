#ifndef KOR_H
#define KOR_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define KOR_VERSION "0.1.0"
#define TEXT 256
#define MAX_GPU 16
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

typedef struct {
    char os[TEXT], id[TEXT], like[TEXT], kernel[TEXT], arch[TEXT];
    char host[TEXT], user[TEXT], desktop[TEXT], session[TEXT];
    char cpu[TEXT];
    unsigned cores, threads;
    char gpu[MAX_GPU][TEXT];
    unsigned gpus;
    uint64_t ram_total, ram_used, disk_total, disk_used, disk_available, uptime;
    bool ram_ok, disk_ok;
    char appearance[TEXT], colors[TEXT], style[TEXT], gtk[TEXT], icons[TEXT], gtk_icons[TEXT], cursor[TEXT];
    bool custom_colors;
} System;

typedef struct {
    const char *name, *aliases, *art;
    unsigned char colors[9];
} Logo;

typedef enum { COLOR_AUTO, COLOR_ALWAYS, COLOR_NEVER } ColorMode;
typedef struct {
    ColorMode color;
    bool ascii, plain, json, compact;
    unsigned width;
    const char *logo, *palette, *disk;
} Options;

typedef struct {
    char data[131072];
    size_t len;
    bool failed;
} Buffer;

void copy(char *dst, size_t cap, const char *src);
void clean(char *dst, size_t cap, const char *src);
void trim(char *s);
bool read_file(const char *path, char *out, size_t cap);
bool key_value(const char *text, const char *group, const char *key, char *out, size_t cap);
bool config_value(const char *file, const char *group, const char *key, char *out, size_t cap);
void config_home(char *out, size_t cap);
bool config_has_group(const char *file, const char *group);
bool number(const char *s, uint64_t *out);
size_t cells(const char *s);
void clipped(char *dst, size_t cap, const char *s, size_t width, bool ascii);
void append(Buffer *b, const char *format, ...) __attribute__((format(printf, 2, 3)));
bool flush_buffer(Buffer *b);
void json_string(Buffer *b, const char *s);

void collect(System *s, const Options *o);
void collect_theme(System *s);
void parse_memory(System *s, const char *text);
void parse_cpu(System *s, const char *text);
const char *pci_name(uint32_t key);
const Logo *find_logo(const char *name);
const Logo *system_logo(const System *s);
void list_logos(void);
size_t logo_width(const Logo *logo);
size_t logo_lines(const Logo *logo);
void logo_line(Buffer *b, const Logo *logo, size_t line, bool color, size_t limit, bool ascii);
void render(const System *s, const Options *o);
void render_json(const System *s);
void credits(void);
#endif
