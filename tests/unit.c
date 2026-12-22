#include "kor.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void) {
    struct tm date = {.tm_year = 126, .tm_mon = 11, .tm_mday = 19};
    assert(new_year_at(&date, false) == 0);
    date.tm_mday = 20;
    assert(new_year_at(&date, false) == 2027);
    date.tm_mday = 31;
    assert(new_year_at(&date, false) == 2027);
    ++date.tm_year;
    date.tm_mon = 0;
    date.tm_mday = 1;
    assert(new_year_at(&date, false) == 2027);
    date.tm_mday = 5;
    assert(new_year_at(&date, false) == 2027);
    date.tm_mday = 6;
    assert(new_year_at(&date, false) == 0);
    date.tm_mon = 6;
    assert(new_year_at(&date, false) == 0 && new_year_at(&date, true) == 2028);
    date.tm_mon = 11;
    date.tm_mday = 25;
    assert(new_year_at(&date, false) == 2028);

    System s = {0};
    parse_memory(&s, "MemTotal: 1000 kB\nMemFree: 12 kB\nMemAvailable: 400 kB\n");
    assert(s.ram_ok && s.ram_total == 1024000 && s.ram_used == 614400);
    parse_memory(&s, "MemTotal: 1000 kB\nMemFree: 12 kB\n");
    assert(!s.ram_ok);
    parse_memory(&s, "MemTotal: 0 kB\nMemAvailable: 0 kB\n"); assert(!s.ram_ok);
    parse_memory(&s, "MemTotal: 1 kB\nMemAvailable: 2 kB\n"); assert(!s.ram_ok);
    parse_memory(&s, "MemTotal: 18446744073709551615 kB\nMemAvailable: 1 kB\n"); assert(!s.ram_ok);
    parse_memory(&s, "MemTotal: -1 kB\nMemAvailable: 1 kB\n"); assert(!s.ram_ok);
    memset(&s, 0, sizeof(s));
    parse_cpu(&s, "processor: 0\nmodel name: Test CPU\nphysical id: 0\ncore id: 0\n\n"
                  "processor: 1\nphysical id: 0\ncore id: 0\n\n"
                  "processor: 2\nphysical id: 1\ncore id: 0");
    assert(s.threads == 3 && s.cores == 2 && !strcmp(s.cpu, "Test CPU"));
    parse_cpu(&s, "processor: 0\nmodel name: ARM test\n\nprocessor: 1\n");
    assert(s.threads == 2 && s.cores == 0);
    parse_cpu(&s, "processor: 0\ncpu MHz: 1234.567\n\nprocessor: 1\ncpu MHz: 2345.678\n");
    assert(s.cpu_observed_hz == 2345678000);
    parse_cpu(&s, "processor: 0\ncpu MHz: nan\n\nprocessor: 1\ncpu MHz: -123\n");
    assert(s.cpu_observed_hz == 0);
    char value[256];
    assert(key_value("ID=x\nPRETTY_NAME=\"Test Linux\"\n", NULL, "PRETTY_NAME", value, sizeof(value)));
    assert(!strcmp(value, "Test Linux"));
    assert(key_value("[Other]\nTheme=wrong\n[Icons]\nTheme=hello\\sworld\n", "Icons", "Theme", value, sizeof(value)));
    assert(!strcmp(value, "hello world"));
    assert(key_value("[Icons]\nTheme[$d]=\n", "Icons", "Theme", value, sizeof(value)) && !*value);
    clean(value, sizeof(value), "  hello\033]0;owned\a\r\nworld\302\233!  ");
    assert(!strchr(value, 27) && !strchr(value, 7) && !strchr(value, '\n') && !strchr(value, '\r'));
    assert(!strstr(value, "\302\233"));
    clean(value, sizeof(value), "\xf0\x80\x80\x80\xed\xa0\x80\xff");
    assert(!strcmp(value, "????????"));
    assert(cells("Özgen") == 5 && cells("e\314\201") == 1 && cells("界") == 2);
    clipped(value, sizeof(value), "Özgen界", 5, false);
    assert(cells(value) == 5 && !strcmp(value, "Özge…"));
    clipped(value, sizeof(value), "hello", 0, false); assert(!*value);
    uint64_t num;
    assert(number(" 123 kB ", &num) && num == 123);
    assert(!number("18446744073709551616", &num));
    assert(!number("-1", &num)); assert(!number("12 bananas", &num));
    const char *name = pci_name(0x10de2c05u);
    assert(name && strstr(name, "5070")); assert(!pci_name(0xffffffffu));

    for (unsigned byte = 1; byte < 256; ++byte) {
        char text[] = {(char)byte, 0};
        clean(value, sizeof(value), text); clipped(value, sizeof(value), text, 1, false);
        (void)cells(text); parse_memory(&s, text); parse_cpu(&s, text);
        (void)key_value(text, NULL, "ID", value, sizeof(value));
    }
    puts("unit: memory, topology, parsing, UTF-8 and numeric boundaries passed");
}
