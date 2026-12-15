# Build with vbcc for AmigaOS 2.0+ (68000 code, runs on any 680x0).
#   make            build all tools into bin/
#   make lha        also pack bin/ + docs into amiga-probe-tools.lha (needs lha)
# VBCC must point at the vbcc installation (with targets/m68k-amigaos).

VC      ?= vc
CFLAGS  ?= +aos68k -c99 -O1
LIBS    ?= -lamiga
TOOLS    = devprobe peek libtrace lsboards lsdev lsexec
BINS     = $(addprefix bin/,$(TOOLS))

all: $(BINS)

bin/%: src/%.c
	@mkdir -p bin
	$(VC) $(CFLAGS) -o $@ $< $(LIBS)

lha: all
	rm -f amiga-probe-tools.lha
	mkdir -p dist/amiga-probe-tools
	cp $(BINS) README.md LICENSE dist/amiga-probe-tools/
	cd dist && lha a ../amiga-probe-tools.lha amiga-probe-tools

clean:
	rm -rf bin dist amiga-probe-tools.lha

.PHONY: all lha clean
