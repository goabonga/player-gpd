# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Chris <goabonga@pm.me>

CC      ?= cc
ifeq ($(origin CXX),default)
CXX := $(if $(findstring clang,$(CC)),clang++,g++)
endif
PKG_CONFIG ?= pkg-config
CTUI_CFLAGS = $(shell $(PKG_CONFIG) --cflags "ctui >= 0.2.0")
CTUI_LIBS = $(shell $(PKG_CONFIG) --libs "ctui >= 0.2.0")
JSON_CFLAGS = $(shell $(PKG_CONFIG) --cflags json-c)
JSON_LIBS = $(shell $(PKG_CONFIG) --libs json-c)
FFMPEG_PKGS = libavformat libavcodec libavutil libswresample libswscale
FFMPEG_CFLAGS = $(shell $(PKG_CONFIG) --cflags $(FFMPEG_PKGS))
FFMPEG_LIBS = $(shell $(PKG_CONFIG) --libs $(FFMPEG_PKGS))
# -isystem keeps clang-tidy and the warnings out of the headers of SDL, of
# chafa, of the GLib it is built on and of alsa-lib.
SDL_CFLAGS = $(patsubst -I%,-isystem%,$(shell $(PKG_CONFIG) --cflags sdl2))
SDL_LIBS = $(shell $(PKG_CONFIG) --libs sdl2)
CHAFA_CFLAGS = $(patsubst -I%,-isystem%,$(shell $(PKG_CONFIG) --cflags chafa))
CHAFA_LIBS = $(shell $(PKG_CONFIG) --libs chafa)
ALSA_CFLAGS = $(patsubst -I%,-isystem%,$(shell $(PKG_CONFIG) --cflags alsa))
ALSA_LIBS = $(shell $(PKG_CONFIG) --libs alsa)
CPPFLAGS += -D_POSIX_C_SOURCE=200809L $(CTUI_CFLAGS) $(JSON_CFLAGS) \
	$(FFMPEG_CFLAGS) $(SDL_CFLAGS) $(CHAFA_CFLAGS) $(ALSA_CFLAGS)
LDLIBS  += $(CTUI_LIBS) $(JSON_LIBS) $(FFMPEG_LIBS) $(SDL_LIBS) \
	$(CHAFA_LIBS) $(ALSA_LIBS) -pthread
# The C++ runtime of the toml11 bridge, for the programs linked by $(CC).
CXXLIBS ?= -lstdc++
CFLAGS  ?= -O2
# Pass WERROR= to build with warnings only (what a package build does).
WERROR  ?= -Werror
CFLAGS  += -std=c11 -Wall -Wextra -Wpedantic $(WERROR) -Iinclude -pthread
CXXFLAGS ?= -O2
CXXFLAGS += -std=c++11 -Wall -Wextra -Wpedantic $(WERROR) -Iinclude
PREFIX  ?= /usr/local
PYTHON  ?= python3
SANITIZE ?= address,undefined
SOURCES := $(wildcard src/*.c src/*.cpp include/*.h tests/*.c tests/*.h)
HEADERS := $(wildcard include/*.h)
TEST_HEADERS := $(wildcard tests/*.h)
BUILD   := build

LIB_OBJ := $(BUILD)/audio.o $(BUILD)/cli.o $(BUILD)/config.o \
	$(BUILD)/decoder.o $(BUILD)/envelope.o $(BUILD)/help.o \
	$(BUILD)/open.o $(BUILD)/picture.o $(BUILD)/playlist.o \
	$(BUILD)/remote.o $(BUILD)/render.o $(BUILD)/source.o $(BUILD)/ui.o \
	$(BUILD)/video.o $(BUILD)/window.o $(BUILD)/toml_bridge.o
# What the unit tests link besides their own sources.
TEST_DEPS := src/config.c $(BUILD)/toml_bridge.o

.PHONY: all help test format format-check lint clean install uninstall

all: $(BUILD)/player-gpd ## Build player-gpd (default target).

$(BUILD)/player-gpd: $(BUILD)/main.o $(LIB_OBJ)
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $^ $(LDLIBS)

$(BUILD)/toml_bridge.o: src/toml_bridge.cpp include/toml_bridge.h | $(BUILD)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c -o $@ $<

$(BUILD)/%.o: src/%.c $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<

$(BUILD):
	mkdir -p $@

# Unit tests, built with the address and undefined behaviour sanitizers.
# Non-PIE keeps the executable outside the ASan shadow range on hardened kernels.
# Disable them with `make test SANITIZE=` where the platform rejects them.
TESTS := $(BUILD)/test_audio $(BUILD)/test_cli $(BUILD)/test_config \
	$(BUILD)/test_decoder $(BUILD)/test_envelope $(BUILD)/test_help \
	$(BUILD)/test_open $(BUILD)/test_picture $(BUILD)/test_playlist \
	$(BUILD)/test_remote $(BUILD)/test_render $(BUILD)/test_source \
	$(BUILD)/test_video $(BUILD)/test_window

test: $(TESTS) $(BUILD)/player-gpd ## Run the unit, interface and install tests.
	$(BUILD)/test_audio
	$(BUILD)/test_cli
	$(BUILD)/test_config
	$(BUILD)/test_decoder
	$(BUILD)/test_envelope
	$(BUILD)/test_help
	$(BUILD)/test_open
	$(BUILD)/test_picture
	$(BUILD)/test_playlist
	$(BUILD)/test_remote
	$(BUILD)/test_render
	$(BUILD)/test_source
	$(BUILD)/test_video
	$(BUILD)/test_window
	$(PYTHON) tests/test_ui.py $(BUILD)/player-gpd
	sh tests/test-install.sh

$(BUILD)/test_audio: tests/test_audio.c src/audio.c src/decoder.c src/source.c $(HEADERS) $(TEST_HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_audio.c src/audio.c src/decoder.c src/source.c $(LDLIBS)

$(BUILD)/test_cli: tests/test_cli.c src/cli.c src/picture.c src/audio.c src/decoder.c src/source.c $(TEST_DEPS) $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_cli.c src/cli.c src/picture.c src/audio.c src/decoder.c src/source.c $(TEST_DEPS) $(LDLIBS) $(CXXLIBS)

$(BUILD)/test_config: tests/test_config.c $(TEST_DEPS) $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_config.c $(TEST_DEPS) $(LDLIBS) $(CXXLIBS)

$(BUILD)/test_decoder: tests/test_decoder.c src/decoder.c src/source.c $(HEADERS) $(TEST_HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_decoder.c src/decoder.c src/source.c $(LDLIBS)

$(BUILD)/test_envelope: tests/test_envelope.c src/envelope.c src/decoder.c src/source.c $(HEADERS) $(TEST_HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_envelope.c src/envelope.c src/decoder.c src/source.c $(LDLIBS)

$(BUILD)/test_help: tests/test_help.c src/help.c $(TEST_DEPS) $(HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_help.c src/help.c $(TEST_DEPS) $(LDLIBS) $(CXXLIBS)

$(BUILD)/test_open: tests/test_open.c src/open.c $(HEADERS) $(TEST_HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_open.c src/open.c $(LDLIBS)

$(BUILD)/test_picture: tests/test_picture.c src/picture.c $(HEADERS) $(TEST_HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_picture.c src/picture.c $(LDLIBS)

$(BUILD)/test_playlist: tests/test_playlist.c src/playlist.c $(HEADERS) $(TEST_HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_playlist.c src/playlist.c $(LDLIBS)

$(BUILD)/test_remote: tests/test_remote.c src/remote.c $(TEST_DEPS) $(HEADERS) $(TEST_HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_remote.c src/remote.c $(TEST_DEPS) $(LDLIBS) $(CXXLIBS)

$(BUILD)/test_render: tests/test_render.c src/render.c src/picture.c src/video.c src/source.c $(HEADERS) $(TEST_HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_render.c src/render.c src/picture.c src/video.c src/source.c $(LDLIBS)

$(BUILD)/test_source: tests/test_source.c src/source.c $(HEADERS) $(TEST_HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_source.c src/source.c $(LDLIBS)

$(BUILD)/test_video: tests/test_video.c src/video.c src/source.c $(HEADERS) $(TEST_HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_video.c src/video.c src/source.c $(LDLIBS)

$(BUILD)/test_window: tests/test_window.c src/window.c $(HEADERS) $(TEST_HEADERS) | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) -g -fno-pie -no-pie $(if $(SANITIZE),-fsanitize=$(SANITIZE) -fno-sanitize-recover=all) \
		$(LDFLAGS) -o $@ tests/test_window.c src/window.c $(LDLIBS)

format: ## Format the sources with clang-format.
	clang-format -i $(SOURCES)

format-check: ## Check the formatting without modifying files.
	clang-format --dry-run -Werror $(SOURCES)

lint: ## Analyse the sources with clang-tidy.
	clang-tidy --quiet $(filter %.c,$(SOURCES)) -- -std=c11 -Iinclude $(CPPFLAGS)
	clang-tidy --quiet $(filter %.cpp,$(SOURCES)) -- -std=c++11 -Iinclude $(CPPFLAGS)

install: all ## Install player-gpd and its manual page under PREFIX, honouring DESTDIR.
	install -Dm755 $(BUILD)/player-gpd $(DESTDIR)$(PREFIX)/bin/player-gpd
	install -Dm644 doc/player-gpd.1 $(DESTDIR)$(PREFIX)/share/man/man1/player-gpd.1

uninstall: ## Remove the files installed under PREFIX.
	rm -f $(DESTDIR)$(PREFIX)/bin/player-gpd
	rm -f $(DESTDIR)$(PREFIX)/share/man/man1/player-gpd.1

clean: ## Remove build artifacts.
	rm -rf $(BUILD)

help: ## Show the targets and the build options.
	@printf 'Usage: make [target] [VARIABLE=value ...]\n\nTargets:\n'
	@awk 'BEGIN {FS = ":.*## "} /^[a-zA-Z_-]+:.*## / {printf "  %-14s %s\n", $$1, $$2}' $(MAKEFILE_LIST)
	@printf '\nOptions:\n'
	@printf '  %-14s %s\n' \
		'CC' 'C compiler (default: cc).' \
		'CXX' 'C++ compiler of the toml11 bridge (g++, or clang++ with CC=clang).' \
		'CFLAGS' 'C compiler flags (default: -O2 plus the required C11 and thread flags).' \
		'CXXFLAGS' 'C++ compiler flags (default: -O2 plus the required C++11 flags).' \
		'CPPFLAGS' 'Preprocessor flags; the ctui, json-c, FFmpeg, SDL2, chafa and ALSA flags are added.' \
		'LDFLAGS' 'Linker flags.' \
		'LDLIBS' 'Libraries; the ctui, json-c, FFmpeg, SDL2, chafa and ALSA libraries are added.' \
		'WERROR' 'Flag turning warnings into errors (default: -Werror; empty keeps them warnings).' \
		'PKG_CONFIG' 'pkg-config executable (default: pkg-config).' \
		'PREFIX' 'Installation prefix (default: /usr/local).' \
		'DESTDIR' 'Installation staging directory.' \
		'PYTHON' 'Python 3 executable of the interface tests (default: python3).' \
		'SANITIZE' 'Test sanitizers (default: address,undefined; empty disables them).'
