CC ?= cc
CFLAGS ?= -O2 -std=c11 -Wall -Wextra -Wpedantic
SDL_CFLAGS := $(shell pkg-config --cflags sdl2)
SDL_LIBS := $(shell pkg-config --libs sdl2)

.DEFAULT_GOAL := stellar

.PHONY: all stellar test clean
all: stellar

stellar: build/stellar build/radio.wav

build:
	mkdir -p $@

STELLAR_SOURCES := src/stellar.c $(wildcard src/stellar_modules/*.c)

build/stellar: $(STELLAR_SOURCES) $(wildcard src/stellar_modules/*.h) src/vector.h | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(SDL_CFLAGS) $(STELLAR_SOURCES) $(LDFLAGS) $(SDL_LIBS) -lm -o $@

build/radio.wav: assets/audio/radio.wav | build
	cp $< $@

test: all
	SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy ./build/stellar --smoke-test

clean:
	rm -f build/stellar build/radio.wav
