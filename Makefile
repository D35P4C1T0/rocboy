ROC ?= roc
CC ?= gcc
ROC_OPT ?= speed
SDL_CFLAGS := $(shell sdl2-config --cflags)
SDL_LIBS := $(shell sdl2-config --libs)

.PHONY: all dev clean check test

all: rocboy

build/librocboy.a: $(wildcard src/*.roc platform/*.roc)
	@mkdir -p build
	$(ROC) build --opt=$(ROC_OPT) --target=x64glibc --output=$@ src/main.roc

rocboy: build/librocboy.a host/host.c host/roc_abi.h
	$(CC) -O3 -march=native -Wall -Wextra host/host.c build/librocboy.a $(SDL_CFLAGS) $(SDL_LIBS) -lm -o rocboy

dev:
	$(MAKE) ROC_OPT=dev rocboy

check:
	$(ROC) check src/main.roc

test:
	$(ROC) test src/Bits.roc
	$(ROC) test src/Timers.roc

clean:
	rm -rf build rocboy
