# Linux Internals Book - pure C publishing engine and book build.
#
# Common invocations:
#   make                         build build/bin/linuxbook
#   make test                    unit tests and CLI integration tests
#   make SANITIZE=address,undefined test
#   make build-book              run "linuxbook build" against CONFIG
#   make install PREFIX=/usr/local
#   make uninstall PREFIX=/usr/local DESTDIR=...

CC ?= cc
AR ?= ar
INSTALL ?= install
PREFIX ?= /usr/local
DESTDIR ?=
BINDIR ?= $(PREFIX)/bin
MANDIR ?= $(PREFIX)/share/man
BASHCOMPLETIONDIR ?= $(PREFIX)/share/bash-completion/completions
ZSHCOMPLETIONDIR ?= $(PREFIX)/share/zsh/site-functions
VERSION := 0.2.0
SANITIZE ?=

BUILD_DIR ?= build
CONFIG ?= book/book.conf

# Flags supplied by the caller are preserved; required project flags are
# appended so that strict compilation cannot be disabled accidentally.
CPPFLAGS ?=
CFLAGS ?= -O2 -g
LDFLAGS ?=
LDLIBS ?=
ARFLAGS = rcsD

override CPPFLAGS += -D_POSIX_C_SOURCE=200809L -iquote engine/include \
                     -iquote third_party/gumbo \
                     -DLINUXBOOK_VERSION=\"$(VERSION)\"
override CFLAGS += -std=c17 -Wall -Wextra -Wpedantic -Werror

SANITIZER_FLAGS :=
ifneq ($(strip $(SANITIZE)),)
SANITIZER_FLAGS := -fsanitize=$(SANITIZE) -fno-omit-frame-pointer
override CFLAGS += $(SANITIZER_FLAGS)
override LDFLAGS += $(SANITIZER_FLAGS)
endif

OBJ_DIR := $(BUILD_DIR)/obj
TEST_OBJ_DIR := $(BUILD_DIR)/tests/unit-obj
TEST_BIN_DIR := $(BUILD_DIR)/tests/unit
LIB := $(BUILD_DIR)/liblinuxbook.a
BIN := $(BUILD_DIR)/bin/linuxbook

CORE_SRCS := \
	engine/src/document.c \
	engine/src/error.c \
	engine/src/memory.c \
	engine/src/string.c \
	engine/src/vector.c \
	engine/src/config.c \
	engine/src/file.c \
	engine/src/html_gumbo.c \
	engine/src/html_parser.c \
	engine/src/path.c \
	engine/src/metadata.c \
	engine/src/chapter.c \
	engine/src/validation.c \
	engine/src/search.c \
	engine/src/render.c \
	engine/src/kernel_analyzer.c

GUMBO_SRCS := $(sort $(wildcard third_party/gumbo/*.c))
GUMBO_OBJS := $(patsubst %.c,$(OBJ_DIR)/%.o,$(GUMBO_SRCS))
GUMBO_CFLAGS ?= -std=gnu99 -O2 -w

CORE_OBJS := $(patsubst %.c,$(OBJ_DIR)/%.o,$(CORE_SRCS))
CLI_OBJ := $(OBJ_DIR)/engine/src/main.o

TEST_SRCS := $(sort $(wildcard tests/unit/test_*.c))
TEST_OBJS := $(patsubst tests/unit/%.c,$(TEST_OBJ_DIR)/%.o,$(TEST_SRCS))
TEST_BINS := $(patsubst tests/unit/%.c,$(TEST_BIN_DIR)/%,$(TEST_SRCS))

.DEFAULT_GOAL := all
.DELETE_ON_ERROR:
.PHONY: all clean distclean test install uninstall build-book validate toc index example

all: $(BIN)

$(BIN): $(CLI_OBJ) $(LIB)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(LDFLAGS) $(CLI_OBJ) $(LIB) $(LDLIBS) -o $@

$(LIB): $(CORE_OBJS) $(GUMBO_OBJS)
	@mkdir -p $(@D)
	rm -f $@
	$(AR) $(ARFLAGS) $@ $(CORE_OBJS) $(GUMBO_OBJS)

# Vendored third-party C code is isolated from the project's strict warning
# policy; the adapter that uses it (engine/src/html_gumbo.c) is fully strict.
$(GUMBO_OBJS): $(OBJ_DIR)/third_party/gumbo/%.o: third_party/gumbo/%.c
	@mkdir -p $(@D)
	$(CC) $(GUMBO_CFLAGS) $(SANITIZER_FLAGS) -MMD -MP -c $< -o $@

$(OBJ_DIR)/%.o: %.c
	@mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

$(TEST_OBJ_DIR)/%.o: tests/unit/%.c
	@mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

$(TEST_BIN_DIR)/%: $(TEST_OBJ_DIR)/%.o $(LIB)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $(LDFLAGS) $< $(LIB) $(LDLIBS) -o $@

test: $(BIN) $(TEST_BINS)
	@set -e; \
	for test_bin in $(TEST_BINS); do \
		printf '%s\n' "== $$test_bin"; \
		"$$test_bin"; \
	done; \
	printf '%s\n' "== tests/integration/cli_test.sh"; \
	sh tests/integration/cli_test.sh "$(abspath $(BIN))"; \
	printf '%s\n' "== tests/integration/release_test.sh"; \
	sh tests/integration/release_test.sh "$(abspath $(BIN))"

build-book: $(BIN)
	"$(BIN)" --config "$(CONFIG)" build

validate: $(BIN)
	"$(BIN)" --config "$(CONFIG)" validate

toc: $(BIN)
	"$(BIN)" --config "$(CONFIG)" toc

index: $(BIN)
	"$(BIN)" --config "$(CONFIG)" index

# Build the shipped example book into examples/example-out/.
example: $(BIN)
	"$(BIN)" --config examples/example-book/book.conf build

install: $(BIN)
	$(INSTALL) -d "$(DESTDIR)$(BINDIR)"
	$(INSTALL) -m 755 "$(BIN)" "$(DESTDIR)$(BINDIR)/linuxbook"
	$(INSTALL) -d "$(DESTDIR)$(MANDIR)/man1"
	$(INSTALL) -m 644 docs/linuxbook.1 "$(DESTDIR)$(MANDIR)/man1/linuxbook.1"
	$(INSTALL) -d "$(DESTDIR)$(BASHCOMPLETIONDIR)"
	$(INSTALL) -m 644 completions/linuxbook.bash "$(DESTDIR)$(BASHCOMPLETIONDIR)/linuxbook"
	$(INSTALL) -d "$(DESTDIR)$(ZSHCOMPLETIONDIR)"
	$(INSTALL) -m 644 completions/_linuxbook "$(DESTDIR)$(ZSHCOMPLETIONDIR)/_linuxbook"

uninstall:
	rm -f "$(DESTDIR)$(BINDIR)/linuxbook" \
	      "$(DESTDIR)$(MANDIR)/man1/linuxbook.1" \
	      "$(DESTDIR)$(BASHCOMPLETIONDIR)/linuxbook" \
	      "$(DESTDIR)$(ZSHCOMPLETIONDIR)/_linuxbook"

clean:
	rm -rf "$(BUILD_DIR)/obj" "$(BUILD_DIR)/bin" "$(BUILD_DIR)/tests" "$(LIB)"

distclean: clean
	@if [ -d output ]; then \
		find output -mindepth 1 ! -name .gitkeep -exec rm -rf {} +; \
	fi

# Header dependency files generated by -MMD.
-include $(CORE_OBJS:.o=.d) $(GUMBO_OBJS:.o=.d) $(CLI_OBJ:.o=.d) $(TEST_OBJS:.o=.d)
