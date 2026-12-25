# Builds ft, ft-full, ft-mcp, ft-hook, leanft and codeloop with a C++20 compiler and GNU make.
#   make            all of them, into build
#   make check      every test against them, as many at a time as there are processors
#   make build/ft-bench   the program that times two builds
#   make install    into PREFIX/bin (default ~/.local); PARTS="ft mcp" for some of them
#   make uninstall  takes them out of there; uninstall.sh also takes them out of Claude Code's settings
#   make dist       build/ft-<version>.tar.gz, the last commit without its history
#   make check-release   whether a file holds a word that is not to be published
# install.sh looks first whether all that they need is here: PCRE2, OpenSSL, zlib, liblzma, bzip2, zstd and
# brotli; yyjson is in thirdParty. Only ft-full, which ft and ft-mcp become for http and zip files, needs libcurl and
# libzip: loading those takes several times as long as ft needs to start.
# Make has a CXX of its own, g++, which is not on every system; one that you name stays.
ifeq ($(origin CXX),default)
CXX := c++
endif
PKG_CONFIG ?= pkg-config
PREFIX ?= $(HOME)/.local
ifneq ($(filter ~%,$(firstword $(PREFIX))),)
$(error PREFIX=$(PREFIX) begins with a ~ that the shell did not expand; write PREFIX="$$HOME/...")
endif
# What is built and installed: any of these.
PARTS ?= ft mcp hook leanft codeloop
OPTIMIZE ?= -O3
WARNINGS := -Wall -Wextra -Wpedantic
VERSION := $(shell cat VERSION)
# One word or path a line, as a regular expression: what make check-release looks for. Git ignores the file.
PRIVATE_WORDS ?= .private-words

unknownParts := $(filter-out ft mcp hook leanft codeloop,$(PARTS))
ifneq ($(unknownParts),)
$(error there is no part '$(unknownParts)'; PARTS takes ft, mcp, hook, leanft and codeloop)
endif

SOURCE_FOLDERS := $(shell find src -type d)
CORE_PACKAGES := libpcre2-8 libssl libcrypto zlib liblzma libzstd libbrotlidec libbrotlienc
FULL_PACKAGES := libcurl libzip
LIBRARY_FLAGS := $(shell $(PKG_CONFIG) --cflags $(CORE_PACKAGES) $(FULL_PACKAGES))
# bzip2 has no package file.
CORE_LIBRARIES := $(shell $(PKG_CONFIG) --libs $(CORE_PACKAGES)) -lbz2
FULL_LIBRARIES := $(shell $(PKG_CONFIG) --libs $(FULL_PACKAGES))

# On Linux the C++ runtime and the libraries whose archives are here go into the program: it starts in half
# the time, and runs on a machine without them. STATIC=no links everything as shared libraries.
ifeq ($(shell uname -s),Linux)
STATIC ?= yes
# The whole program is optimized when it is linked, without the functions nobody calls and the names only a
# debugger reads: a quarter smaller on disk and in memory. SMALLER= SHRUNK= turns it off. For clang that would take a
# linker of its own, so there only the functions are left out.
ifeq ($(findstring clang,$(shell $(CXX) --version)),)
SMALLER ?= -ffunction-sections -flto=auto
else
SMALLER ?= -ffunction-sections
endif
SHRUNK ?= -Wl,--gc-sections -s
LINKING := $(SMALLER) $(SHRUNK)
endif
ifeq ($(STATIC),yes)
archiveOf = $(filter /%,$(shell $(CXX) -print-file-name=lib$(1).a))
# Some systems have this archive in a package of its own.
ifneq ($(call archiveOf,stdc++),)
LINKING += -static-libstdc++ -static-libgcc
endif
# In this order, as each may need those after it.
CORE_NAMES := pcre2-8 ssl crypto lzma bz2 zstd brotlidec brotlienc brotlicommon z
CORE_ARCHIVES := $(foreach name,$(CORE_NAMES),$(call archiveOf,$(name)))
ifeq ($(words $(CORE_ARCHIVES)),$(words $(CORE_NAMES)))
CORE_LIBRARIES := $(CORE_ARCHIVES)
endif
endif
# iconv is a library of its own on macOS and part of the C library elsewhere.
ifeq ($(shell uname -s),Darwin)
CORE_LIBRARIES += -liconv
endif

CXXFLAGS := -std=c++20 $(OPTIMIZE) $(SMALLER) $(WARNINGS) $(addprefix -I,$(SOURCE_FOLDERS)) -isystem thirdParty $(LIBRARY_FLAGS)

# Objects of two versions of a compiler do not link, and a program keeps the libraries that were put into it. So the
# version, the options and the checksums of these libraries stand in a file that is written anew when one of them has
# changed, and every object depends on it.
BUILT_WITH := build/builtWith
LIBRARIES_INSIDE := $(filter /%,$(CORE_LIBRARIES) $(if $(filter yes,$(STATIC)),$(call archiveOf,stdc++)))
noteTools = mkdir -p build; \
	tools=$$(LC_ALL=C $(CXX) --version; cksum $(LIBRARIES_INSIDE) </dev/null; \
		echo '$(OPTIMIZE) $(LINKING) $(SMALLER) $(WARNINGS) $(LIBRARY_FLAGS) $(CORE_LIBRARIES) $(FULL_LIBRARIES)'); \
	[ "$$tools" = "$$(cat $(BUILT_WITH) 2>/dev/null)" ] || echo "$$tools" > $(BUILT_WITH)
ifneq ($(filter-out clean uninstall dist check-release,$(or $(MAKECMDGOALS),all)),)
$(shell $(noteTools))
endif

objectsIn = $(patsubst src/%.cpp,build/obj/%.o,$(shell find src/$(1) -name '*.cpp' 2>/dev/null))
SUPPORT := $(call objectsIn,support) build/obj/thirdParty/yyjson/yyjson.o
FT := $(call objectsIn,ft)
FULL := $(call objectsIn,full)
MCP := $(call objectsIn,mcp)
HOOKS := $(call objectsIn,hooks)
LEANFT := $(call objectsIn,leanft)
CODELOOP := $(call objectsIn,codeloop)
programOf_ft := ft
programOf_mcp := ft-mcp
programOf_hook := ft-hook
programOf_leanft := leanft
programOf_codeloop := codeloop
OWN_PROGRAMS := $(foreach part,$(PARTS),$(programOf_$(part)))
PROGRAMS := $(OWN_PROGRAMS) $(if $(filter ft mcp,$(PARTS)),ft-full)
FT_PARTS := build/obj/programs/ft.o build/obj/programs/withoutLibraries.o $(FT) $(SUPPORT)
FULL_PARTS := build/obj/programs/ft.o $(FULL) $(FT) $(SUPPORT)
MCP_PARTS := build/obj/programs/ft-mcp.o build/obj/programs/withoutLibraries.o $(MCP) $(FT) $(SUPPORT)
HOOK_PARTS := build/obj/programs/ft-hook.o $(HOOKS) $(SUPPORT)
LEANFT_PARTS := build/obj/programs/leanft.o $(LEANFT) $(HOOKS) $(SUPPORT)
CODELOOP_PARTS := build/obj/programs/codeloop.o build/obj/programs/withoutLibraries.o $(CODELOOP) $(LEANFT) $(HOOKS) \
	$(FT) $(SUPPORT)

.PHONY: all check check-release dist install uninstall clean
all: $(addprefix build/,$(PROGRAMS))

build/ft: $(FT_PARTS)
	$(CXX) $(OPTIMIZE) $(LINKING) -o $@ $^ $(CORE_LIBRARIES)

build/ft-full: $(FULL_PARTS)
	$(CXX) $(OPTIMIZE) $(LINKING) -o $@ $^ $(CORE_LIBRARIES) $(FULL_LIBRARIES)

build/ft-mcp: $(MCP_PARTS)
	$(CXX) $(OPTIMIZE) $(LINKING) -o $@ $^ $(CORE_LIBRARIES)

build/ft-hook: $(HOOK_PARTS)
	$(CXX) $(OPTIMIZE) $(LINKING) -o $@ $^ $(CORE_LIBRARIES)

build/leanft: $(LEANFT_PARTS)
	$(CXX) $(OPTIMIZE) $(LINKING) -o $@ $^ $(CORE_LIBRARIES)

build/codeloop: $(CODELOOP_PARTS)
	$(CXX) $(OPTIMIZE) $(LINKING) -o $@ $^ $(CORE_LIBRARIES)

# It is there already, except when the same call of make has just cleaned.
$(BUILT_WITH):
	@$(noteTools)

# The agent's template goes into the program as a string literal, so leanft runs from any folder.
build/obj/leanft/leanAgent.o: CXXFLAGS += -Ibuild/generated
build/obj/leanft/leanAgent.o: build/generated/leanFtTemplate.inc

build/generated/leanFtTemplate.inc: src/leanft/lean-ft.md
	@mkdir -p $(dir $@)
	@{ printf 'R"TEMPLATE('; cat $<; printf ')TEMPLATE"\n'; } > $@

build/obj/%.o: src/%.cpp $(BUILT_WITH)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -MMD -MP -c -o $@ $<

build/obj/support/programVersion.o: CXXFLAGS += -DFT_VERSION='"$(VERSION)"'
build/obj/support/programVersion.o: VERSION

# Only the reader is used. The C++ compiler takes C as well, so there is one compiler to name.
build/obj/thirdParty/yyjson/yyjson.o: thirdParty/yyjson/yyjson.c $(BUILT_WITH)
	@mkdir -p $(dir $@)
	$(CXX) -x c $(OPTIMIZE) -DYYJSON_DISABLE_WRITER -DYYJSON_DISABLE_UTILS -DYYJSON_DISABLE_NON_STANDARD -c -o $@ $<

# The tests link the sources compiled a second time, without optimization at the link, so a changed test is ready in
# seconds. LIBRARY=<archive> links them with another build of the sources.
PLAIN_FLAGS := -std=c++20 -O1 $(WARNINGS) $(addprefix -I,$(SOURCE_FOLDERS) tests/support) -isystem thirdParty $(LIBRARY_FLAGS)
plainObjectsIn = $(patsubst %.cpp,build/plain/%.o,$(shell find $(1) -name '*.cpp' 2>/dev/null))
LIBRARY ?= build/plain/libft.a
RUNNER_PARTS := build/plain/tests/ftTests.o $(call plainObjectsIn,tests/support)
TEST_LIBRARIES := $(CORE_LIBRARIES) $(FULL_LIBRARIES)

build/plain/%.o: %.cpp $(BUILT_WITH)
	@mkdir -p $(dir $@)
	$(CXX) $(PLAIN_FLAGS) -MMD -MP -c -o $@ $<

build/plain/src/support/programVersion.o: PLAIN_FLAGS += -DFT_VERSION='"$(VERSION)"'
build/plain/src/support/programVersion.o: VERSION

build/plain/libft.a: $(call plainObjectsIn,src/support src/ft src/full src/codeloop/claudeKeys.cpp) \
		build/obj/thirdParty/yyjson/yyjson.o
	@rm -f $@
	@ar rcs $@ $^

build/ft-tests: $(RUNNER_PARTS) $(call plainObjectsIn,tests/suites) $(LIBRARY)
	$(CXX) -o $@ $^ $(TEST_LIBRARIES)

build/ft-bench: build/plain/tests/ftBench.o $(LIBRARY)
	$(CXX) -o $@ $^ $(TEST_LIBRARIES)

# One suite alone: make build/ft-tests-edit, then run it.
.SECONDEXPANSION:
build/ft-tests-%: $(RUNNER_PARTS) $$(addsuffix .o,$$(addprefix build/plain/,$$(basename $$(wildcard tests/suites/$$*/*.cpp)))) $(LIBRARY)
	$(CXX) -o $@ $^ $(TEST_LIBRARIES)

check: all build/ft-tests
	build/ft-tests

BIN := $(DESTDIR)$(PREFIX)/bin

install: all
	mkdir -p "$(BIN)"
	install -m 755 $(addprefix build/,$(PROGRAMS)) "$(BIN)"

# ft-full stays as long as one of the two that start it does. leanft.json is where leanft keeps what it added.
uninstall:
	for program in $(OWN_PROGRAMS); do rm -f "$(BIN)/$$program"; done
	[ -e "$(BIN)/ft" ] || [ -e "$(BIN)/ft-mcp" ] || rm -f "$(BIN)/ft-full"
	@folder=$${CLAUDE_CONFIG_DIR:-$$HOME/.claude}; \
	for program in $(filter ft-hook leanft,$(OWN_PROGRAMS)); do \
		if grep -sqF "$(BIN)/$$program" "$$folder/settings.json" || [ -e "$$folder/$$program.json" ]; then \
			echo "Claude Code's settings in $$folder still have entries of $$program; ./uninstall.sh takes them out."; \
		fi; \
	done

check-release:
	scripts/checkRelease.sh "$(PRIVATE_WORDS)"

dist: $(if $(wildcard $(PRIVATE_WORDS)),check-release)
	@changed=$$(git status --porcelain -- .) || \
		{ echo "make dist packs the last commit, so it takes a git checkout" >&2; exit 1; }; \
	[ -z "$$changed" ] || \
		{ echo "make dist packs the last commit, and these files are not in it as they are:"; echo "$$changed"; exit 1; } >&2
	@mkdir -p build
	git archive --format=tar.gz --prefix=ft-$(VERSION)/ -o build/ft-$(VERSION).tar.gz HEAD

clean:
	rm -rf build

-include $(shell find build/obj build/plain -name '*.d' 2>/dev/null)
