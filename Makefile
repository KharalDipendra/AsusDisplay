# AsusDisplay: one plain Makefile, no build system behind it and no libraries to fetch.
#
#   make                 the command-line tool and the app for Linux, in build/linux
#   make OS=windows      the same for Windows, cross-compiled with mingw-w64, in build/windows
#   make check           build and run the tests
#   make tests           only build the tests, to run them elsewhere
#   make install         copy the programs, menu entry, icon, udev rule and licence under $(DESTDIR)$(PREFIX)
#   make version         print the version, which is written in src/version.h
#   make format         lay the code out as .clang-format says (needs clang-format)
#   make DEBUG=1         no optimisation, with the address and undefined-behaviour checkers

OS         ?= linux
PREFIX     ?= /usr
SYSCONFDIR ?= /etc
BUILD      := build/$(OS)$(if $(DEBUG),-debug)

WARN     := -Wall -Wextra -Wshadow -Wconversion -Wno-sign-conversion -Wstrict-prototypes -Wmissing-prototypes -Wvla
CFLAGS   ?= $(if $(DEBUG),-O0 -g -fsanitize=address$(COMMA)undefined -fno-omit-frame-pointer,-O2)
COMMA    := ,
# Without -ffp-contract=off the last digits of a result would depend on the processor it was built for.
ALL_CFLAGS = -std=gnu11 -ffp-contract=off $(CFLAGS) $(WARN) -Isrc -ffunction-sections -fdata-sections -MMD -MP

# What each program is made of. docs/ARCHITECTURE.md says what the parts are for.
# main.c is kept out of the archives below so that tests can link everything else.
CORE_PARTS := base bus monitor gadgets system online saved remote
APP_PARTS  := service draw desktop ui app
CORE := $(foreach p,$(CORE_PARTS),$(wildcard src/$p/*.c))
CLI  := $(wildcard src/cli/*.c)
GUI  := $(filter-out src/app/main.c,$(foreach p,$(APP_PARTS),$(wildcard src/$p/*.c src/$p/*/*.c)))
TESTS := $(wildcard tests/*.c)

ifeq ($(OS),windows)
  CC       := x86_64-w64-mingw32-gcc
  AR       := x86_64-w64-mingw32-ar
  WINDRES  := x86_64-w64-mingw32-windres
  EXE      := .exe
  NOT_HERE := %_linux.c src/desktop/x11/% src/desktop/wayland/% src/desktop/dbus/%
  PLATFORM := -DUNICODE -D_UNICODE -D_WIN32_WINNT=0x0A00 -D__USE_MINGW_ANSI_STDIO=1 -Wno-float-conversion
  LIBS     := -static -lbcrypt -ldxva2 -lsetupapi -lhid -lwinhttp -lws2_32 -lgdi32 -lshell32 -lole32 -ladvapi32 -luser32 -lmscms -lshcore
  LDFLAGS  := -Wl,--gc-sections $(if $(DEBUG),,-s)
  GUI_LIBS := -ldwmapi -limm32 -lcomdlg32 -lpowrprof -ld3d11 -ldxgi
  WINDOWED := -mwindows
  RESOURCE := $(BUILD)/packaging/windows/app.res
else
  CC       ?= cc
  EXE      :=
  NOT_HERE := %_windows.c src/desktop/windows/%
  PLATFORM := -D_GNU_SOURCE -fPIE
  LIBS     := -lpthread -lm
  LDFLAGS  := -pie -Wl,--gc-sections,--as-needed,-z,relro,-z,now $(if $(DEBUG),-fsanitize=address$(COMMA)undefined,-s)
  GUI_LIBS :=
  WINDOWED :=
  RESOURCE :=
endif

# A file ending in _linux.c or _windows.c is only for that system, and so are the folders named after a protocol or system.
only    = $(filter-out $(NOT_HERE),$1)
objects = $(patsubst %.c,$(BUILD)/%.o,$(call only,$1))

LIB_OBJ := $(call objects,$(CORE))
CLI_OBJ := $(call objects,$(CLI))
GUI_OBJ := $(call objects,$(GUI))
# Archives, so a program links only what it uses and a test can bring its own version of a module.
LIBRARY := $(BUILD)/libasusdisplay.a
GUI_LIBRARY := $(BUILD)/libasusdisplay-gui.a
PROGRAMS := $(BUILD)/asusdisplay$(EXE) $(BUILD)/asusdisplay-gui$(EXE)

all: $(PROGRAMS)

$(LIBRARY): $(LIB_OBJ)
$(GUI_LIBRARY): $(GUI_OBJ)
$(LIBRARY) $(GUI_LIBRARY):
	@rm -f $@
	$(AR) qcs $@ $^

$(BUILD)/%.o: %.c Makefile
	@mkdir -p $(@D)
	$(CC) $(ALL_CFLAGS) $(PLATFORM) -c $< -o $@

$(BUILD)/packaging/windows/app.res: packaging/windows/app.rc packaging/windows/app.manifest assets/icon.ico src/version.h
	@mkdir -p $(@D)
	$(WINDRES) -O coff $< $@

$(BUILD)/asusdisplay$(EXE): $(CLI_OBJ) $(RESOURCE) $(LIBRARY)
	$(CC) $(LDFLAGS) $^ $(LIBS) -o $@

$(BUILD)/asusdisplay-gui$(EXE): $(BUILD)/src/app/main.o $(RESOURCE) $(GUI_LIBRARY) $(LIBRARY)
	$(CC) $(LDFLAGS) $(WINDOWED) $^ $(LIBS) $(GUI_LIBS) -o $@

# Every tests/NAME.c is a program of its own that exits 0 when it passes.
TEST_BIN := $(patsubst tests/%.c,$(BUILD)/tests/%$(EXE),$(call only,$(TESTS)))
$(BUILD)/tests/%$(EXE): $(BUILD)/tests/%.o $(GUI_LIBRARY) $(LIBRARY)
	$(CC) $(LDFLAGS) $^ $(LIBS) $(GUI_LIBS) -o $@

tests: $(TEST_BIN)

check: tests $(PROGRAMS)
	python3 tests/repo_hygiene.py $(RUN) $(BUILD)/asusdisplay$(EXE)
	@set -e; for t in $(TEST_BIN); do echo "== $$t"; $(RUN) $$t; done

# The layout of the code is .clang-format's business, so nobody has to discuss it.
SOURCES := $(shell git ls-files 'src/*.c' 'src/*.h' 'tests/*.c' 2>/dev/null)
format:
	@clang-format -i $(SOURCES)
format-check:
	@clang-format --dry-run -Werror $(SOURCES)

install: all
	install -Dm755 $(BUILD)/asusdisplay $(DESTDIR)$(PREFIX)/bin/asusdisplay
	install -Dm755 $(BUILD)/asusdisplay-gui $(DESTDIR)$(PREFIX)/bin/asusdisplay-gui
	install -Dm644 linux/asusdisplay.desktop $(DESTDIR)$(PREFIX)/share/applications/asusdisplay.desktop
	install -Dm644 assets/icon.png $(DESTDIR)$(PREFIX)/share/icons/hicolor/512x512/apps/asusdisplay.png
	install -Dm644 linux/60-asusdisplay-i2c.rules $(DESTDIR)$(PREFIX)/lib/udev/rules.d/60-asusdisplay-i2c.rules
	install -Dm644 linux/i2c-dev.conf $(DESTDIR)$(SYSCONFDIR)/modules-load.d/i2c-dev.conf
	install -Dm644 LICENSE $(DESTDIR)$(PREFIX)/share/licenses/asusdisplay/LICENSE

version:
	@sed -n 's/^#define ASUSDISPLAY_VERSION "\(.*\)"$$/\1/p' src/version.h

clean:
	rm -rf build

-include $(LIB_OBJ:.o=.d) $(CLI_OBJ:.o=.d) $(GUI_OBJ:.o=.d) $(BUILD)/src/app/main.d $(patsubst tests/%.c,$(BUILD)/tests/%.d,$(TESTS))
.PHONY: all tests check format format-check install version clean
.SECONDARY:
