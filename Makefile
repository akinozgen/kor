CC = cc
CFLAGS ?= -O2 -flto
CPPFLAGS += -D_GNU_SOURCE -Isrc
WARN = -std=c17 -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wno-overlength-strings
LDFLAGS ?= -flto -Wl,-z,relro,-z,now
LDLIBS += -ldl
PREFIX ?= $(HOME)/.local
SOURCES = src/main.c src/util.c src/linux.c src/theme.c src/packages.c src/session.c src/render.c src/logo.c src/new_year.c
UNIT_SOURCES = tests/unit.c src/util.c src/linux.c src/theme.c src/packages.c src/session.c src/new_year.c

.PHONY: all clean check sanitize install
all: kor

src/logos.inc src/pci.inc src/credits.inc &: scripts/generate.py third_party/fastfetch/logos.json third_party/pci/pci.ids THIRD_PARTY_NOTICES third_party/fastfetch/LICENSE third_party/pci/LICENSE
	python3 scripts/generate.py

kor: $(SOURCES) src/kor.h src/logos.inc src/pci.inc src/credits.inc
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) $(SOURCES) $(LDFLAGS) $(LDLIBS) -o $@

check: kor
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) $(UNIT_SOURCES) $(LDFLAGS) $(LDLIBS) -o .unit
	./.unit
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) tests/probe.c src/util.c src/linux.c src/theme.c src/packages.c src/session.c $(LDFLAGS) $(LDLIBS) -o .probe
	python3 tests/stats.py ./.probe
	python3 tests/check.py ./kor

sanitize: src/logos.inc src/pci.inc src/credits.inc
	$(CC) $(CPPFLAGS) -O1 -g $(WARN) -fsanitize=address,undefined $(SOURCES) $(LDLIBS) -o kor-sanitize
	$(CC) $(CPPFLAGS) -O1 -g $(WARN) -fsanitize=address,undefined $(UNIT_SOURCES) $(LDLIBS) -o .unit-sanitize
	./.unit-sanitize
	$(CC) $(CPPFLAGS) -O1 -g $(WARN) -fsanitize=address,undefined tests/probe.c src/util.c src/linux.c src/theme.c src/packages.c src/session.c $(LDLIBS) -o .probe-sanitize
	python3 tests/stats.py ./.probe-sanitize
	ASAN_OPTIONS=detect_leaks=1 python3 tests/check.py ./kor-sanitize

install: kor
	install -Dm755 kor $(DESTDIR)$(PREFIX)/bin/kor
	install -Dm644 LICENSE $(DESTDIR)$(PREFIX)/share/licenses/kor/LICENSE
	install -Dm644 third_party/fastfetch/LICENSE $(DESTDIR)$(PREFIX)/share/licenses/kor/Fastfetch
	install -Dm644 third_party/pci/LICENSE $(DESTDIR)$(PREFIX)/share/licenses/kor/PCI-IDs
	install -Dm644 THIRD_PARTY_NOTICES $(DESTDIR)$(PREFIX)/share/licenses/kor/THIRD_PARTY_NOTICES

clean:
	rm -f kor kor-sanitize .unit .unit-sanitize .probe .probe-sanitize
