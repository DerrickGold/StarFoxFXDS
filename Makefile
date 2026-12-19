# Always build within StarFoxDS. Both shared packages are pinned submodules.
ifneq ($(realpath $(lastword $(MAKEFILE_LIST))),$(realpath Makefile))
$(error Run make from the StarFoxDS project root)
endif
linked_dir := $(shell for d in build build/.nds-tmp build/debug build/release build/core build/fit build/gen build/gsu build/tools build/game build/arm7-stock build/go-cache build/host build/gpu; do if test -L "$$d"; then echo "$$d"; break; fi; done)
ifneq ($(linked_dir),)
$(error Refusing to write through the build directory symlink $(linked_dir))
endif

override TMPDIR := $(realpath .)/build/.nds-tmp
override GOTMPDIR := $(TMPDIR)
override GOCACHE := $(realpath .)/build/go-cache
export TMPDIR GOTMPDIR GOCACHE

ROM ?= sf.sfc
JOBS ?= 8
GUEST_OPT ?= O1
FIT ?= 1
# UPLOAD=1 writes the boot list to ARAM as well and leaves nothing to speed up.
FAST_BOOT ?= $(if $(filter 1,$(UPLOAD)),0,1)
POLYGONS ?= 1
CAMERA_PROBE ?= 0
GPU_BOUND ?= 0
# The measured gameplay settings apply to debug, release, run and regen.
# PERFORMANCE=0 restores the previous defaults for comparison.
PERFORMANCE ?= 1
CLOCKS ?= $(PERFORMANCE)
clock_fast := $(if $(filter 1,$(CLOCKS)),$(PERFORMANCE),0)
CLOCK_LOOPS ?= $(clock_fast)
CLOCK_WINDOWS ?= 0
CLIP_HEIGHT ?= $(PERFORMANCE)
GSU_CLUSTERS ?= $(PERFORMANCE)
GSU_EDGE_LOCALS ?= $(PERFORMANCE)
GSU_CYCLES ?= 0
GSU_BRANCHES ?= $(PERFORMANCE)
GSU_MASKS ?= $(PERFORMANCE)
GSU_LAYOUT ?= $(PERFORMANCE)
GSU_MATH ?= $(PERFORMANCE)
GSU_GUARDED ?= 0
HDMA_STABLE ?= $(PERFORMANCE)
GPU3D ?= $(if $(filter 1 2,$(CAMERA_PROBE) $(GPU_BOUND)),0,$(PERFORMANCE))
GPU3D_PACE ?= model
# Follows object script callbacks the static tables miss. 0 crashes in Training.
DISCOVERY ?= 1
export DISCOVERY
CONTACT ?= $(clock_fast)
GPU3D_TEXTURES ?= 1
AUDIO_STATS ?= 0
UPLOAD ?= $(clock_fast)
OBJECTS ?= $(clock_fast)
PRESENT ?= $(PERFORMANCE)
# Tilts the background with the ship. 0 shows it level at its middle height.
TILT ?= $(PERFORMANCE)
# The touch menu on the bottom screen (port/menu.h), and the pictures a second
# in flight it starts with: 10 to 20, or 0 for no limit without the menu.
MENU ?= $(if $(filter 1-model,$(GPU3D)-$(GPU3D_PACE)),$(PERFORMANCE),0)
LIMIT ?= $(if $(filter 1,$(MENU)),15,0)
# Include Smooth Motion, initially off, when the player can switch it on.
# Keep builds without the menu or the required rendering paths lightweight.
GLIDE ?= $(if $(filter 1-1-1-1-1,$(MENU)-$(GPU3D)-$(TILT)-$(OBJECTS)-$(PRESENT)),2,0)
COARSE ?= $(if $(filter 1,$(CLOCK_WINDOWS)),0,$(clock_fast))
MELONDS ?= $(or $(wildcard ../melonDS-bigram/build-core/melonds-stock),melonds-stock)
export ROM JOBS MELONDS GUEST_OPT FIT FAST_BOOT POLYGONS CAMERA_PROBE GPU_BOUND CLOCKS CLOCK_LOOPS CLOCK_WINDOWS CLIP_HEIGHT GSU_CLUSTERS GSU_EDGE_LOCALS GSU_CYCLES GSU_BRANCHES GSU_MASKS GSU_LAYOUT GSU_MATH GSU_GUARDED HDMA_STABLE GPU3D GPU3D_PACE GPU3D_TEXTURES CONTACT AUDIO_STATS UPLOAD OBJECTS PRESENT TILT GLIDE MENU LIMIT COARSE

.PHONY: all debug release regen run clean help
.NOTPARALLEL:
all: release

debug regen:
	@mkdir -p "$(TMPDIR)"
	@MAKEFLAGS= MFLAGS= sh tools/build.sh "$@"

release:
	@mkdir -p "$(TMPDIR)"
	@GOWORK=off go test ./tools/release
	@MAKEFLAGS= MFLAGS= sh tools/build.sh release
	@GOWORK=off go run ./tools/release "$(ROM)"

run: debug
	@runner="$(MELONDS)"; case "$$runner" in /*) ;; */*) runner="$$PWD/$$runner" ;; esac; \
		cd build/debug && exec "$$runner" StarFoxDS.nds --ram 0 --no-jit --arm9-cache timed

clean:
	@rm -rf build/.nds-tmp build/go-cache build/host build/gpu build/core build/fit build/gen build/gsu build/tools build/game build/arm7-stock
	@rm -f build/debug/StarFoxDS.nds build/release/StarFoxDS.nds build/build.log build/host-check.log
	@rm -f build/release/StarFoxDS.nds.sha256 build/release/StarFoxDS-v0.4.1.zip

help:
	@echo 'PERFORMANCE=1   Gameplay defaults. Use PERFORMANCE=0 for the previous baseline.'
	@echo 'make [release]  External sf.sfc on DLDI. Write the NDS, ZIP and SHA-256 file to build/release/'
	@echo 'make debug      Private test cartridge with embedded ROM (build/debug/StarFoxDS.nds)'
	@echo 'make run        Launch the debug cartridge in timed 4 MiB melonDS interpreter mode'
	@echo 'DISCOVERY=1     Callback discovery and sparse dispatch, on by default. 0 crashes in Training (see docs/CARTRIDGE.md)'
	@echo 'make regen      Translate the CPU and Super FX programs without packaging'
	@echo 'make clean      Remove Make outputs, retaining independent reference captures'
	@echo 'FAST_BOOT=1     Computed boot ROM handshakes for UPLOAD=0, at 8 KiB of the PCM cache'
	@echo 'CAMERA_PROBE=1 with debug measures hidden camera-space GPU lists and keeps normal rendering'
	@echo 'GPU_BOUND=1 with debug drops polygon hook pixels, =2 also the picture upload: bounds, never correct'
	@echo 'Active clock settings: CLOCKS=$(CLOCKS) CLOCK_LOOPS=$(CLOCK_LOOPS) COARSE=$(COARSE) CONTACT=$(CONTACT) UPLOAD=$(UPLOAD) OBJECTS=$(OBJECTS)'
	@echo 'Active video settings: GPU3D=$(GPU3D) GPU3D_TEXTURES=$(GPU3D_TEXTURES) PRESENT=$(PRESENT) TILT=$(TILT) CLIP_HEIGHT=$(CLIP_HEIGHT) HDMA_STABLE=$(HDMA_STABLE)'
	@echo 'Active GSU settings: GSU_CLUSTERS=$(GSU_CLUSTERS) GSU_EDGE_LOCALS=$(GSU_EDGE_LOCALS) GSU_BRANCHES=$(GSU_BRANCHES) GSU_MASKS=$(GSU_MASKS) GSU_LAYOUT=$(GSU_LAYOUT) GSU_MATH=$(GSU_MATH)'
	@echo 'GPU3D=0 restores the Super FX software renderer (see tools/gpu3d/README.md)'
	@echo 'GPU3D_PACE=oracle with debug replays host-recorded Super FX durations (measurement only)'
	@echo 'GPU3D_TEXTURES=0 keeps the 256 KiB ARM7 sample cache: without billboards, text and textured faces'
	@echo 'AUDIO_STATS=1 with debug adds ARM7 sample cache and load counters (measurement only)'
	@echo 'PRESENT=1 publishes a DS frame only when the picture changes, capped at the SNES frame rate (tools/gpu3d/README.md)'
	@echo 'TILT=1 tilts the background while the ship banks. 0 keeps it level (docs/CARTRIDGE.md)'
	@echo 'GLIDE=$(GLIDE)  Smooth Motion. 2 includes it and starts off (default), 1 starts on, 0 omits it'
	@echo 'MENU=1 shows flight speed, volume, debug and screen controls, plus smooth motion when GLIDE is built'
	@echo 'LIMIT=15 starts with at most 15 pictures a second in flight, 10 to 20. The game moves once per picture. 0 without MENU: no limit'
	@echo 'COARSE=1 with CLOCKS=1 charges each CPU block a constant and settles the clock only before device access (port/schedule.h)'
	@echo 'CONTACT=1 runs object contact checks ($$7E:4FAD) natively when no event can fall inside (port/contact.h)'
	@echo 'OBJECTS=1 runs five passes over the live objects natively (port/objects.h, needs CLOCKS=1)'
	@echo 'UPLOAD=1 writes SPC sound uploads ($$03:B109) straight to ARAM (port/upload.h, needs CLOCKS=1)'
	@echo 'Options: ROM=/path/to/sf.sfc JOBS=8 FIT=1 POLYGONS=1 GUEST_OPT=O1 MELONDS=/path/to/melonds-stock'
