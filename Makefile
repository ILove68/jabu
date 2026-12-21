VERSION := 0.4.1

CC      ?= cc
CFLAGS  := -std=c11 -Wall -Wextra -pedantic -DJABU_VERSION=\"$(VERSION)\"
SOURCES := $(wildcard src/*.c)
HEADERS := $(wildcard src/*.h)
PREFIX  ?= /usr/local
DIST    := jabu-$(VERSION)-linux-x86_64
WIN_CC  ?= x86_64-w64-mingw32-gcc
WIN_DIST := jabu-$(VERSION)-windows-x86_64

.PHONY: all debug test install uninstall dist dist-windows clean

all: build/jabu

build/jabu: $(SOURCES) $(HEADERS)
	@mkdir -p build
	$(CC) $(CFLAGS) -O2 $(SOURCES) -o $@

debug: $(SOURCES) $(HEADERS)
	@mkdir -p build
	$(CC) $(CFLAGS) -g -fsanitize=address,undefined $(SOURCES) -o build/jabu

test: build/jabu
	@failed=0; \
	for file in tests/*.jabu; do \
		expected="$${file%.jabu}.out"; \
		if ./build/jabu run "$$file" 2>&1 | diff -q - "$$expected" > /dev/null; then \
			echo "  ok    $$file"; \
		else \
			echo "  FAIL  $$file"; \
			failed=1; \
		fi; \
	done; \
	exit $$failed

install: build/jabu
	install -d $(DESTDIR)$(PREFIX)/bin
	install -m 755 build/jabu $(DESTDIR)$(PREFIX)/bin/jabu

uninstall:
	rm -f $(DESTDIR)$(PREFIX)/bin/jabu

dist: $(SOURCES) $(HEADERS)
	@mkdir -p build/$(DIST)
	$(CC) $(CFLAGS) -O2 -static $(SOURCES) -o build/$(DIST)/jabu
	cp README.md LICENSE CHANGELOG.md build/$(DIST)/
	cp -r examples build/$(DIST)/
	tar -C build -czf build/$(DIST).tar.gz $(DIST)
	@echo "created build/$(DIST).tar.gz"

dist-windows: $(SOURCES) $(HEADERS)
	@mkdir -p build/$(WIN_DIST)
	$(WIN_CC) $(CFLAGS) -O2 -static $(SOURCES) -o build/$(WIN_DIST)/jabu.exe
	cp README.md LICENSE CHANGELOG.md build/$(WIN_DIST)/
	cp -r examples build/$(WIN_DIST)/
	cd build && rm -f $(WIN_DIST).zip && zip -qr $(WIN_DIST).zip $(WIN_DIST)
	@echo "created build/$(WIN_DIST).zip"

clean:
	rm -rf build
