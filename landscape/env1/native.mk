# From the repository root: make -f landscape/env1/native.mk check
DIR := landscape/env1
OUT ?= build/env1-native
CFLAGS ?= -O2 -g
WARN := -std=c17 -Wall -Wextra -Wpedantic -Werror -ffp-contract=off
CRYPTO_LIBS ?= $(shell pkg-config --libs libcrypto 2>/dev/null || printf '%s' '-l:libcrypto.so.3')
CORE := $(OUT)/terrain.o $(OUT)/site.o $(OUT)/clay.o

.PHONY: all check
all: $(OUT)/site

$(OUT):
	mkdir -p $@

$(OUT)/terrain.o: landscape/landscape.c landscape/terrain.h landscape/noise.h landscape/surface.h | $(OUT)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -c $< -o $@

$(OUT)/%.o: $(DIR)/%.c $(DIR)/site.h $(DIR)/digest.h landscape/terrain.h | $(OUT)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -c $< -o $@

$(OUT)/libenv1_site.a: $(CORE)
	$(AR) rcs $@ $^

$(OUT)/site: $(OUT)/site_cli.o $(OUT)/libenv1_site.a
	$(CC) $(CFLAGS) $(LDFLAGS) $^ -lm $(CRYPTO_LIBS) -o $@

$(OUT)/test_site: $(OUT)/test_site.o $(OUT)/libenv1_site.a
	$(CC) $(CFLAGS) $(LDFLAGS) $^ -lm $(CRYPTO_LIBS) -o $@

check: $(OUT)/site $(OUT)/test_site
	$(OUT)/test_site
