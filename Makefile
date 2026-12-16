CC      := gcc
PREFIX  ?= /usr/local
DATADIR := $(PREFIX)/share/retroglass

CFLAGS  := -std=c11 -O2 -Wall -Wextra -Iinclude \
           -DRETROGLASS_DATADIR='"$(DATADIR)"' \
           $(shell pkg-config --cflags sdl2 glew libpng freetype2 fontconfig)
LDFLAGS := $(shell pkg-config --libs sdl2 glew libpng freetype2 fontconfig) \
           -lGL -lpthread -lm -lutil

TARGET  := retroglass
SRCS    := src/main.c \
           src/font8x16.c \
           src/vterm.c \
           src/crt_gl.c
OBJS    := $(SRCS:.c=.o)

.PHONY: all clean run install uninstall

all: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

src/%.o: src/%.c $(wildcard include/*.h)
	$(CC) $(CFLAGS) -c -o $@ $<

run: $(TARGET)
	./$(TARGET) -t vt430 -a -c

install: $(TARGET)
	install -d $(DESTDIR)$(PREFIX)/bin
	install -d $(DESTDIR)$(DATADIR)/assets/bezels
	install -d $(DESTDIR)$(PREFIX)/share/man/man1
	install -m 755 $(TARGET) $(DESTDIR)$(PREFIX)/bin/$(TARGET)
	install -m 644 assets/bezels/*.png $(DESTDIR)$(DATADIR)/assets/bezels/
	install -m 644 man/retroglass.1 $(DESTDIR)$(PREFIX)/share/man/man1/retroglass.1

uninstall:
	rm -f $(DESTDIR)$(PREFIX)/bin/$(TARGET)
	rm -f $(DESTDIR)$(PREFIX)/share/man/man1/retroglass.1
	rm -rf $(DESTDIR)$(DATADIR)

clean:
	rm -f $(OBJS) $(TARGET)
