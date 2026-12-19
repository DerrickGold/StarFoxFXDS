# Run from the StarFoxDS checkout. These objects never enter either ARM image.
RT ?= snesrecomp-go/runtime
DS ?= snesrecomp-nds
OUT := build/host
SOURCES := $(shell cat $(DS)/runtime-sources.txt $(DS)/runtime-superfx-sources.txt) src/support/audio_trace.c
RUNTIME := $(addprefix $(OUT)/,$(patsubst %.cpp,%.o,$(SOURCES:.c=.o)))
GENERATED := $(wildcard build/gen/*.c)
GUEST := $(addprefix $(OUT)/,$(GENERATED:.c=.o))
GSU := $(OUT)/build/gsu/program.o
PORT := $(OUT)/port/game.o $(OUT)/tools/host/main.o
FLAGS := -std=gnu11 -O0 -g1 -fno-strict-aliasing -MMD -MP -DSF_HOST=1 \
    -DSNESRECOMP_SUPERFX=1 -DSNESRECOMP_GSU_ALIGNED_RAM=1 \
    -DSNESRECOMP_BLOCK_TRACE_MODE=SNESRECOMP_BLOCK_TRACE_FULL -DSNESRECOMP_BLOCK_TRACE_AUX=0 \
    -DSNESRECOMP_TRACE=0 -DSNESRECOMP_REVERSE_DEBUG=0 -DSNESRECOMP_COMPACT_SHIPPING=1 \
    -DSNESRECOMP_FAST_BUS=2 -DSNESRECOMP_FAST_WRAM_CALLS=1 \
    -DSNESRECOMP_COUNT_WATCHDOG_HEADERS=0 -DSNESRECOMP_MINIMAL_ACTIVATION_STACK=1 \
    -DSNESRECOMP_MINIMAL_ENTRY_DIAGNOSTICS=1 -DSNESRECOMP_SHARED_BUS=1 \
    -include build/gen/sf_dispatch.h -Ibuild/gen -Ibuild/gsu -Iport -I$(DS)/include -I$(DS)/arm9 \
    -I$(RT)/include -I$(RT)/src -I$(RT)/src/core -I$(RT)/src/runner \
    -I$(RT)/src/snes -I$(RT)/src/support -I$(RT)/src/snes/accuracy/include
.PHONY: all runtime
all: $(OUT)/probe
runtime: $(RUNTIME)
$(OUT)/deferred: $(RUNTIME) $(OUT)/tools/host/deferred.o $(OUT)/tools/host/main.o $(GSU) $(GUEST)
	@$(CXX) $^ -lz -o $@
$(OUT)/probe: $(RUNTIME) $(PORT) $(GSU) $(GUEST)
	@$(CXX) $^ -lz -o $@
$(OUT)/src/%.o: $(RT)/src/%.c tools/host/core.mk
	@mkdir -p $(@D)
	@$(CC) $(FLAGS) -O1 -c $< -o $@
$(OUT)/src/%.o: $(RT)/src/%.cpp tools/host/core.mk
	@mkdir -p $(@D)
	@$(CXX) $(filter-out -std=gnu11,$(FLAGS)) -std=gnu++20 -O1 -fno-exceptions -fno-rtti -c $< -o $@
$(OUT)/%.o: %.c tools/host/core.mk
	@mkdir -p $(@D)
	@$(CC) $(FLAGS) -c $< -o $@
$(OUT)/src/snes/gsu.o $(OUT)/src/core/common_cpu_infra.o $(OUT)/src/runner/runner_ppu_services.o: FLAGS += -include build/gen/sf_timing.h
$(OUT)/src/snes/gsu.o $(OUT)/src/core/common_cpu_infra.o $(OUT)/src/runner/runner_ppu_services.o: build/gen/sf_timing.h

$(GUEST): FLAGS += -include build/gen/sf_timing.h
$(GUEST): build/gen/sf_timing.h

-include $(OUT)/tools/host/deferred.d $(RUNTIME:.o=.d) $(PORT:.o=.d) $(GSU:.o=.d) $(GUEST:.o=.d)
