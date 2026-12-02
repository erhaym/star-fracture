CC ?= cc
CFLAGS ?= -O2 -std=c11 -Wall -Wextra -Wpedantic
SDL_CFLAGS := $(shell pkg-config --cflags sdl2)
SDL_LIBS := $(shell pkg-config --libs sdl2)

.DEFAULT_GOAL := stellar

.PHONY: all star-fracture stellar test clean
all: star-fracture stellar

star-fracture: build/star-fracture build/radio.wav

stellar: build/stellar build/radio.wav

build:
	mkdir -p $@

build/star-fracture: src/star_fracture.c | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(SDL_CFLAGS) $< $(LDFLAGS) $(SDL_LIBS) -lm -o $@

build/stellar: src/stellar.c | build
	$(CC) $(CPPFLAGS) $(CFLAGS) $(SDL_CFLAGS) $< $(LDFLAGS) $(SDL_LIBS) -lm -o $@

build/radio.wav: assets/audio/radio.wav | build
	cp $< $@

test: all
	SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy ./build/star-fracture --smoke-test
	SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy ./build/stellar --smoke-test

clean:
	rm -f build/star-fracture build/stellar build/radio.wav
