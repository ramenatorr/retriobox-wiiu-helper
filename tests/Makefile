# Host build of the helper's Wii U-free sources (no wut). From the repo root:
#   make -C tests && ./tests/test_host
CC ?= cc
CFLAGS ?= -std=c11 -Wall -Wextra -Werror -O1 -g
# Vendored cJSON is built as shipped: warnings on, not fatal (macOS marks
# sprintf deprecated).
VENDOR_CFLAGS ?= -std=c11 -O1 -g
SRC := ../src
OURS := test_host.c $(SRC)/command.c $(SRC)/order.c $(SRC)/plan.c $(SRC)/patches_marker.c \
        $(SRC)/status.c
HEADERS := $(SRC)/command.h $(SRC)/order.h $(SRC)/plan.h $(SRC)/patches.h $(SRC)/status.h \
           $(SRC)/vendor/cJSON.h

test_host: $(OURS) cJSON.o $(HEADERS)
	$(CC) $(CFLAGS) -o $@ $(OURS) cJSON.o

cJSON.o: $(SRC)/vendor/cJSON.c $(SRC)/vendor/cJSON.h
	$(CC) $(VENDOR_CFLAGS) -c -o $@ $<

clean:
	rm -rf test_host test_host.dSYM cJSON.o

.PHONY: clean
