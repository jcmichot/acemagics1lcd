CC ?= cc
CFLAGS ?= -O2
PREFIX ?= /usr/local
SRC = main.c beastie.c panel.c test.c metrics.c config.c
BINDIR = $(DESTDIR)$(PREFIX)/bin
ETCDIR = $(DESTDIR)$(PREFIX)/etc

all: s1lcd

s1lcd: $(SRC) panel.h config.h sprites.h
	$(CC) $(CFLAGS) -std=gnu11 -Wall -Wextra -DCONFIG_PATH='"$(PREFIX)/etc/s1lcd.conf"' $(SRC) $(LDFLAGS) -o $@ -lusb -lzfs -lm

test: s1lcd rotation-test
	./s1lcd -t
	./rotation-test
	sh tests/config.sh ./s1lcd

rotation-test: tests/rotation.c metrics.c panel.h
	$(CC) $(CFLAGS) -std=gnu11 -Wall -Wextra tests/rotation.c metrics.c $(LDFLAGS) -o $@ -lzfs -lm

install: s1lcd
	install -d "$(BINDIR)" "$(ETCDIR)/rc.d"
	install -m 755 s1lcd "$(BINDIR)/s1lcd"
	install -m 644 s1lcd.conf "$(ETCDIR)/s1lcd.conf.sample"
	@if [ ! -e "$(ETCDIR)/s1lcd.conf" ] && [ ! -L "$(ETCDIR)/s1lcd.conf" ]; then \
	    install -m 644 s1lcd.conf "$(ETCDIR)/s1lcd.conf"; \
	fi
	@set -e; temp=$$(mktemp); trap 'rm -f "$$temp"' EXIT; \
	    sed 's|/usr/local|$(PREFIX)|g' s1lcd.rc > "$$temp"; \
	    install -m 755 "$$temp" "$(ETCDIR)/rc.d/s1lcd"

clean:
	rm -f s1lcd rotation-test

.PHONY: all test install clean
