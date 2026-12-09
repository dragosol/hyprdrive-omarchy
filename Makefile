CXX ?= g++

# ONE HYPRLAND MINOR PER BRANCH: this checkout builds for the one in
# HYPRLAND_VERSION (new-release = 0.56, hyprland-0.57 = 0.57; ui/bin/hyprdrive's
# LINES). Against the headers of another Hyprland it fails with thousands of
# compiler errors, so it stops here first with one sentence naming the branch.
# The native tree does this in scripts/prereqs.sh, which Omarchy does not have.
# Not for the goals that compile nothing.
ifneq ($(if $(MAKECMDGOALS),$(filter-out uninstall clean,$(MAKECMDGOALS)),all),)
HD_LINE     := $(shell sed -n 's/^\([0-9]*\.[0-9]*\).*/\1/p' HYPRLAND_VERSION 2>/dev/null)
HD_HYPRLAND := $(shell pkg-config --modversion hyprland 2>/dev/null)
HD_MINOR    := $(shell printf '%s\n' '$(HD_HYPRLAND)' | sed -n 's/^\([0-9]*\.[0-9]*\).*/\1/p')
ifneq ($(and $(HD_LINE),$(HD_MINOR),$(filter-out $(HD_LINE),$(HD_MINOR))),)
HD_BRANCH   := $(if $(filter 0.56,$(HD_MINOR)),new-release,$(if $(filter 0.57,$(HD_MINOR)),hyprland-0.57))
$(error This checkout is for Hyprland $(HD_LINE) and yours is $(HD_HYPRLAND): $(if $(HD_BRANCH),build the $(HD_BRANCH) branch instead (git fetch origin && git checkout $(HD_BRANCH)) or run hyprdrive update,Hyprdrive has no release for Hyprland $(HD_MINOR) yet))
endif
endif

# The Lua Hyprland itself is linked to (scripts/lua_pc.sh): its headers' constants
# must match the liblua the compositor runs. Arch has `lua` 5.5 (Hyprland's) AND
# `lua54` (via libinput); the old "lua5.4 whenever it exists" pick crashed
# `hyprctl hyprdrive-binds` (dragosol/Hyprdrive#1).
LUA_PC := $(shell sh scripts/lua_pc.sh)

# Parallel by default: the edit->build->hyprrestart->gate loop lives and dies
# by this. Override with make -j1 for readable error output.
MAKEFLAGS += -j$(shell nproc)

# -O2 is the shipped artifact and what every pixel gate grades. OPT=-O0 for
# debugging sessions where optimized frames confuse the picture.
OPT ?= -O2

PKGS := pixman-1 libdrm hyprland pangocairo libinput libudev wayland-server \
        xkbcommon libsystemd gio-2.0 gio-unix-2.0 $(LUA_PC)

# The sources live in src/<area>/ (one folder per subsystem; see src/README.md),
# and a module of an area in src/<area>/<module>/ (src/apps/identity/).
# Every #include is still a bare name: each folder is on the include path, and no
# two files share a name, so the objects stay flat in .build/. --embed-dir=. is
# for BuiltinIcons.cpp's #embed "assets/icons/...", which resolves from the root.
SRC_DIRS := $(sort $(dir $(wildcard src/*/*.cpp src/*/*.hpp src/*/*/*.cpp src/*/*/*.hpp)))
SRC_INC  := $(addprefix -I,$(SRC_DIRS:/=))
SRCS := $(wildcard src/*/*.cpp src/*/*/*.cpp)
# ONLY THE COMMITTED SOURCES (marketplace review, 2026-12-03): in a git
# checkout of this tree, a .cpp git does not track is not compiled, so a stray
# file left in a reused checkout cannot end up in the plugin -- make says which
# it skipped (`git add` one to build it). A tree that is not its own git
# checkout (a tarball, the export `hyprdrive update` builds in) compiles what
# it holds, as before.
GIT_TOP := $(shell git rev-parse --show-toplevel 2>/dev/null)
ifeq ($(GIT_TOP),$(realpath $(CURDIR)))
TRACKED_SRCS := $(shell git ls-files -- 'src/*/*.cpp' 'src/*/*/*.cpp' 2>/dev/null)
UNTRACKED_SRCS := $(filter-out $(TRACKED_SRCS),$(SRCS))
ifneq ($(UNTRACKED_SRCS),)
$(warning not compiled, not tracked by git: $(UNTRACKED_SRCS))
endif
SRCS := $(filter $(TRACKED_SRCS),$(SRCS))
endif
# THE MARKETPLACE CHECKOUT'S INSTALL is ui/bin/hyprdrive install (marketplace
# review, 2026-12-04): it builds the commit checked out alone, from a fresh
# export. make there builds the working tree as it is, and says so.
ifneq ($(filter install,$(MAKECMDGOALS)),)
ifeq ($(GIT_TOP),$(realpath $(CURDIR)))
ifeq ($(realpath $(CURDIR)),$(realpath $(or $(XDG_CONFIG_HOME),$(HOME)/.config)/omarchy/plugins/dragos.hyprdrive))
$(warning this builds the marketplace checkout's working tree as it is; ui/bin/hyprdrive install builds its commit alone, from a fresh export)
endif
endif
endif
OBJS := $(addprefix .build/,$(notdir $(SRCS:.cpp=.o)))
DEPS := $(OBJS:.o=.d)
vpath %.cpp $(SRC_DIRS)
ifneq ($(words $(SRCS)),$(words $(sort $(notdir $(SRCS)))))
$(error two source files share a name: $(filter-out $(sort $(notdir $(SRCS))),$(notdir $(SRCS))) -- objects are flat in .build/)
endif

CXXFLAGS := -fPIC $(OPT) -g -std=c++2b -Wno-narrowing -I.build $(SRC_INC) -include src/core/HyprCompat.hpp --embed-dir=. \
            $(shell pkg-config --cflags $(PKGS))
LDLIBS   := $(shell pkg-config --libs libsystemd gio-2.0 gio-unix-2.0 xcb xcb-res)
# The input-method helper (ui/ime/hyprdrive-ime.c): plain C on libwayland-client,
# its two protocols generated from the XML vendored beside it.
IME_FLAGS   := $(shell pkg-config --cflags --libs wayland-client)
WL_SCANNER  := $(shell pkg-config --variable=wayland_scanner wayland-scanner 2>/dev/null || command -v wayland-scanner)

ifeq ($(CXX),g++)
    CXXFLAGS += -fno-gnu-unique
endif

# The input-method helper (see its rule below).
IME := .build/hyprdrive-ime
IME_PROTOS := text-input-unstable-v3 wlr-layer-shell-unstable-v1 xdg-shell # layer-shell names xdg_popup

VERSION_HEADER = .build/PluginVersion.hpp
VERSION_SCRIPT = scripts/generate-plugin-version.sh

.PHONY: all check check-asan clean install uninstall FORCE

# An undefined symbol is a lazy-bind compositor kill (three same-day incidents
# recorded in symcheck.sh's header), so the check IS part of the build. So is
# keycheck: a config key read through the deprecated alias resolves, returns the
# default forever and reports nothing -- see that script's header. And so are
# the host tests: they cost a second, they need no compositor, and a pure
# function that is only ever checked by photographing a tile is checked three
# minutes and one fixture at a time.
all: hyprdrive.so $(IME) check

hyprdrive.so: $(OBJS)
	$(CXX) -shared $(OBJS) -o $@ $(LDLIBS)

# INPUT METHODS in Hyprdrive's own text fields (src/core/Ime.hpp): an invisible
# layer surface with text-input-v3 on it, at the field's caret. The plugin
# starts it from beside the .so; without it the fields type as they always did.
$(IME): ui/ime/hyprdrive-ime.c $(addprefix ui/ime/,$(addsuffix .xml,$(IME_PROTOS)))
	@mkdir -p .build/ime
	@for p in $(IME_PROTOS); do \
	    $(WL_SCANNER) client-header ui/ime/$$p.xml .build/ime/$$p-client-protocol.h && \
	    $(WL_SCANNER) private-code ui/ime/$$p.xml .build/ime/$$p-protocol.c || exit 1; \
	done
	$(CC) -O2 -g -Wall -Wextra -std=gnu11 -I.build/ime $< $(addprefix .build/ime/,$(addsuffix -protocol.c,$(IME_PROTOS))) -o $@ $(IME_FLAGS)

# dock stacks C: the icons are #embed-ded, so their object depends on them.
.build/BuiltinIcons.o: $(wildcard assets/icons/*.svg)

.build/%.o: %.cpp | $(VERSION_HEADER)
	@mkdir -p .build
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@

# FORCE re-runs the script every make; the script only touches the header when
# the hash actually changed (cmp -s inside), so incremental builds stay warm.
$(VERSION_HEADER): FORCE $(VERSION_SCRIPT)
	@sh $(VERSION_SCRIPT) $@ .

FORCE:

check: hyprdrive.so $(IME)
	bash scripts/symcheck.sh
	bash scripts/keycheck.sh
	bash scripts/gen_keys_table.sh --check
	bash tests/host_tests.sh
	python3 tests/manifest_check.py
	python3 tests/schema_keys_test.py
	python3 tests/schema_ranges_test.py
	python3 tests/keybinds_gesture_test.py
	python3 tests/config_defaults_test.py
	bash tests/install_order_test.sh
	python3 tests/private_modes_test.py
	python3 tests/search_prefs_panel_test.py
	python3 tests/hdicons_test.py
	python3 tests/update_cli_test.py
	python3 tests/update_clean_build_test.py
	python3 tests/fragment_test.py
	python3 tests/shell_restart_test.py
	python3 tests/keybind_editor_test.py
	python3 tests/agent_run_test.py
	python3 tests/tool_scripts_test.py
	python3 tests/tray_setting_test.py

# The host tests again, every one built with AddressSanitizer + UBSan (leaks
# included) and any report a failure (tests/host_tests.sh, HOST_TEST_SANITIZE).
# Not part of `check`: it adds about 30 s to the host tests' 85 (measured
# 2026-11-11 on fedora, 8 jobs busy elsewhere), past what every build should
# pay. Run it after touching a pure function or a worker. Needs no compositor
# and no hyprdrive.so; g++ without libasan falls back to clang++.
check-asan:
	HOST_TEST_SANITIZE=1 bash tests/host_tests.sh

# ONE PREFIX ON OMARCHY (review, 2026-11-09): the config fragments, the loader
# fragment and uninstall all look in ~/.local, so a PREFIX= here moved only the
# .so and agent-run -- the agent launch then failed, and uninstall left them.
# The native build supports PREFIX end to end; this one installs to ~/.local.
ifeq ($(origin PREFIX),command line)
$(warning PREFIX is ignored on Omarchy: Hyprdrive installs to ~/.local, where its config and uninstall look)
endif
override PREFIX := $(HOME)/.local

# check, not just hyprdrive.so: `make install` used to skip symcheck entirely,
# which is how an undefined-symbol .so reached ~/.local/lib and killed every
# login until the plugin was moved aside (2026-09-15).
install: hyprdrive.so check
	install -Dm755 hyprdrive.so $(PREFIX)/lib/hyprdrive/.hyprdrive.so.new
ifeq ($(KEEP_DEBUG),)
	strip --strip-debug $(PREFIX)/lib/hyprdrive/.hyprdrive.so.new
endif
	mv -f $(PREFIX)/lib/hyprdrive/.hyprdrive.so.new $(PREFIX)/lib/hyprdrive/hyprdrive.so
	install -Dm644 assets/scratchpad-symbolic.svg $(PREFIX)/lib/hyprdrive/scratchpad-symbolic.svg
	install -Dm755 ui/bin/agent-run $(PREFIX)/lib/hyprdrive/agent-run
	# The layout cycle beside the .so too: the overview's desktop menu (Layout)
	# runs it from there, as search runs agent-run (the panel's copy in the
	# plugin directory is the one Super+L is bound to).
	install -Dm755 ui/bin/hd-layout-cycle $(PREFIX)/lib/hyprdrive/hd-layout-cycle
	bash scripts/install-fragments.sh

uninstall:
	bash scripts/uninstall.sh

clean:
	rm -rf .build hyprdrive.so

# 1.9.50 moved the sources into src/, and a .build/ left by an older release holds
# .d files that name ./AppInfo.cpp and the rest. Reading them stopped every update
# across 1.9.50 at "No rule to make target 'AppInfo.cpp'" until a make clean
# (2026-11-09). An empty rule for each old name lets make rebuild those objects
# from src/ instead, the way -MP already treats a header that is gone.
$(notdir $(SRCS)):
$(addprefix src/,$(notdir $(wildcard src/*/*.cpp src/*/*.hpp))):
# Phase 2 renamed three pairs of files (scrollOverview -> Overview, OmarchySearch ->
# SearchBackend, Spring -> SpringLoad). A .d written before that names the old
# spellings, at whichever of the three layouts it was built with, so each old
# name gets the same empty rule.
RENAMED_FROM := scrollOverview.cpp scrollOverview.hpp OmarchySearch.cpp OmarchySearch.hpp Spring.cpp Spring.hpp
$(RENAMED_FROM) $(addprefix src/,$(RENAMED_FROM)) src/overview/scrollOverview.cpp src/overview/scrollOverview.hpp \
    src/search/OmarchySearch.cpp src/search/OmarchySearch.hpp src/dock/Spring.cpp src/dock/Spring.hpp:

-include $(DEPS)
