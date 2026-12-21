# Build with: mingw32-make        (Windows, MinGW + WinFlexBison)
#             make                (Linux)
#
#   mingw32-make test     run the test suite
#   mingw32-make clean    delete build output

ifeq ($(OS),Windows_NT)
  SHELL       := cmd.exe
  .SHELLFLAGS := /c
  FLEX  ?= win_flex
  BISON ?= win_bison
  EXE   := .exe
  MKDIR  = if not exist build mkdir build
  RMDIR  = if exist build rmdir /s /q build
else
  FLEX  ?= flex
  BISON ?= bison
  EXE   :=
  MKDIR  = mkdir -p build
  RMDIR  = rm -rf build
endif

CC     := gcc
PYTHON ?= python

# Krait writes 32-bit x86 assembly, and the runtime library is built with the
# same gcc, so a 64-bit gcc cannot work. Stop here instead of failing later
# with "invalid instruction suffix for push" on every compiled program.
ifneq ($(findstring clean,$(MAKECMDGOALS)),clean)
  ifneq ($(findstring x86_64,$(shell $(CC) -dumpmachine)),)
    $(error $(CC) is 64-bit ($(shell $(CC) -dumpmachine)). Krait needs a 32-bit MinGW gcc, see README.md)
  endif
endif
CFLAGS := -std=gnu11 -O1 -g -Wall -Wextra -D__USE_MINGW_ANSI_STDIO=1 \
          -Isrc/common -Isrc/frontend -Isrc/backend -Ibuild

SOURCES := $(wildcard src/*.c src/common/*.c src/frontend/*.c src/backend/*.c)
HEADERS := $(wildcard src/common/*.h src/frontend/*.h src/backend/*.h)
OBJECTS := $(patsubst %.c,build/%.o,$(notdir $(SOURCES))) build/parser.tab.o build/lexer.yy.o

VPATH := src src/common src/frontend src/backend build

KRAIT   := build/krait$(EXE)
RUNTIME := build/krait_runtime.o

all: $(KRAIT) $(RUNTIME)

$(KRAIT): $(OBJECTS)
	$(CC) $(OBJECTS) -o $@

# The generated parser header defines the tokens, so it has to exist first.
build/%.o: %.c $(HEADERS) build/parser.tab.h | build
	$(CC) $(CFLAGS) -c $< -o $@

# The runtime library is linked into every compiled program, not into krait.
$(RUNTIME): runtime/krait_runtime.c | build
	$(CC) -std=gnu11 -O2 -Wall -Wextra -D__USE_MINGW_ANSI_STDIO=1 -c $< -o $@

build/parser.tab.c build/parser.tab.h: src/frontend/parser.y | build
	$(BISON) -d -Wall -o build/parser.tab.c src/frontend/parser.y

build/lexer.yy.c: src/frontend/lexer.l | build
	$(FLEX) -o build/lexer.yy.c src/frontend/lexer.l

build:
	$(MKDIR)

test: $(KRAIT) $(RUNTIME)
	$(PYTHON) tests/run_tests.py

clean:
	$(RMDIR)

.PHONY: all test clean
