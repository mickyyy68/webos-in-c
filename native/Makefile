.PHONY: all test macos webos webos-stubs clean

CC ?= cc
ZIG ?= zig
BREW_PREFIX := $(shell brew --prefix 2>/dev/null || echo /opt/homebrew)
MAC_SDK ?= $(shell [ -d /Library/Developer/CommandLineTools/SDKs/MacOSX26.5.sdk ] && echo -isysroot /Library/Developer/CommandLineTools/SDKs/MacOSX26.5.sdk)
SDL2_INCLUDE ?= $(shell pkg-config --cflags-only-I sdl2 2>/dev/null || sdl2-config --cflags 2>/dev/null || echo -I$(BREW_PREFIX)/include/SDL2)

COMMON_CFLAGS := -std=c11 -D_POSIX_C_SOURCE=200809L -O2 -Wall -Wextra -Wno-unused-parameter
CORE_SRCS := src/np_json.c src/np_state.c
APP_SRCS := $(CORE_SRCS) src/np_luna.c src/np_image.c src/np_font.c src/np_gl.c src/main.c

# macOS native desktop build (Homebrew SDL2 + OpenGL + FreeType + libjpeg + libpng)
MAC_CFLAGS := $(COMMON_CFLAGS) $(MAC_SDK) \
	-I$(BREW_PREFIX)/include/SDL2 \
	-I$(BREW_PREFIX)/include/freetype2 \
	-I$(BREW_PREFIX)/include
MAC_LDFLAGS := $(MAC_SDK) -L$(BREW_PREFIX)/lib \
	-lSDL2 -lfreetype -ljpeg -lpng -lm -lpthread \
	-framework OpenGL

# LG webOS 25 TV cross-compile target:
# Kernel is aarch64, userspace is 32-bit ARM EABI5 softfp (/lib/ld-linux.so.3, glibc 2.35)
WEBOS_TARGET := arm-linux-gnueabi.2.35
WEBOS_STUB_DIR := build/webos-stubs
WEBOS_CFLAGS := $(COMMON_CFLAGS) -DNP_PLATFORM_WEBOS \
	-mcpu=cortex_a55 -mfloat-abi=softfp \
	-I$(WEBOS_STUB_DIR)/include \
	$(SDL2_INCLUDE)
WEBOS_LDFLAGS := -L$(WEBOS_STUB_DIR)/lib \
	-lSDL2 -lGLESv2 -lSDL2_image -lSDL2_ttf -lluna-service2 -lglib-2.0 -lm -lpthread \
	-Wl,--as-needed -s

all: test macos webos

test:
	@mkdir -p build/tests
	$(CC) $(COMMON_CFLAGS) $(MAC_SDK) $(CORE_SRCS) tests/test_state.c -lm -o build/tests/test_state
	./build/tests/test_state

macos:
	@mkdir -p build/macos
	$(CC) $(MAC_CFLAGS) $(APP_SRCS) $(MAC_LDFLAGS) -o build/macos/webosinc
	@ln -sfn "$(CURDIR)/assets" build/macos/assets
	@echo "Built macOS binary: build/macos/webosinc"

webos-stubs:
	@chmod +x scripts/gen-webos-stubs.sh
	@./scripts/gen-webos-stubs.sh

webos: webos-stubs
	@mkdir -p build/webos
	$(ZIG) cc -target $(WEBOS_TARGET) $(WEBOS_CFLAGS) $(APP_SRCS) $(WEBOS_LDFLAGS) -o build/webos/webosinc
	@echo "Built webOS ARMv7 softfp binary: build/webos/webosinc"

clean:
	rm -rf build
