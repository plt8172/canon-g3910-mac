# Linux/macOS build of the filters and test tools (for development).
# On a Mac, use scripts/install.sh to build universal binaries and install.
CC      ?= cc
CFLAGS  ?= -O2 -Wall -Wextra -Wno-deprecated-declarations -std=gnu11
LDLIBS  = -lcups
B       = build

all: $(B)/rastertocanonijg3910 $(B)/cmdtocanonijg3910

$(B):
	mkdir -p $(B)

$(B)/rastertocanonijg3910: src/rastertocanonijg3910.c src/ivec.c src/pwgwrite.c src/*.h | $(B)
	$(CC) $(CFLAGS) -o $@ src/rastertocanonijg3910.c src/ivec.c src/pwgwrite.c $(LDLIBS)

$(B)/cmdtocanonijg3910: src/cmdtocanonijg3910.c src/ivec.c src/ivec.h | $(B)
	$(CC) $(CFLAGS) -o $@ src/cmdtocanonijg3910.c src/ivec.c $(LDLIBS)

$(B)/gen_raster: tests/gen_raster.c | $(B)
	$(CC) $(CFLAGS) -o $@ $< $(LDLIBS)

$(B)/pwgdecode: tests/pwgdecode.c | $(B)
	$(CC) $(CFLAGS) -o $@ $< $(LDLIBS)

ppd/canon-g3910-mac.ppd: ppd/generate_ppd.py
	python3 ppd/generate_ppd.py $@

# needs python3 with numpy
test: all $(B)/gen_raster $(B)/pwgdecode ppd/canon-g3910-mac.ppd
	cupstestppd -W none ppd/canon-g3910-mac.ppd | grep -v 'Missing cupsFilter' || true
	python3 tests/check_stream.py $(B) ppd/canon-g3910-mac.ppd

clean:
	rm -rf $(B) dist

.PHONY: all test clean
