# Objects are always relative to the game build folder, even when the
# corresponding source is in the pinned runtime.
CC := arm-none-eabi-gcc
CXX := arm-none-eabi-g++
AR := arm-none-eabi-gcc-ar
RT := $(SNESDS_RUNTIME)
OUT := build/core
LISTS := $(SNESDS_ROOT)/runtime-sources.txt $(SNESDS_ROOT)/runtime-superfx-sources.txt
RUNTIME := $(shell cat $(LISTS))
RUNTIME_OBJECTS := $(addprefix $(OUT)/runtime/,$(patsubst %.cpp,%.o,$(RUNTIME:.c=.o)))
CPU_OBJECTS := $(patsubst build/gen/%.c,$(OUT)/gen/%.o,$(wildcard build/gen/*.c))
GSU_OBJECT := $(OUT)/gsu/program.o
OBJECTS := $(RUNTIME_OBJECTS) $(CPU_OBJECTS) $(GSU_OBJECT)
ISA := -mthumb -Os
HOT := src/core/cpu_state.c src/core/call_boundary.c src/core/common_cpu_infra.c \
       src/core/return_boundary.c src/core/paired_tail.c src/runner/runner_ppu_services.c \
       src/snes/ppu.c src/snes/snes.c
# The full static program retains every single-step entry. Keep the same
# ARM instruction set as the device helpers while limiting inline growth.
$(GSU_OBJECT): ISA := -marm -Os
$(OUT)/runtime/src/snes/gsu.o $(addprefix $(OUT)/runtime/,$(HOT:.c=.o)): ISA := -marm -O2
FLAGS = $(ISA) -mcpu=arm946e-s+nofp -specs=$(BLOCKSDS)/sys/crts/ds_arm9.specs \
        -ffunction-sections -fdata-sections -fno-strict-aliasing -MMD -MP $(SNESDS_RUNTIME_DEFS) \
        -DSNESRECOMP_ROM_PAGING=1 -include build/gen/sf_dispatch.h -Ibuild/gen -I$(SNESDS_ROOT)/include \
        -I$(RT)/include -I$(RT)/src -I$(RT)/src/core -I$(RT)/src/runner \
        -I$(RT)/src/snes -I$(RT)/src/support -I$(RT)/src/snes/accuracy/include

# Keep the large dispatch switch in ARM and colder packed helpers in Thumb.
$(OUT)/gen/compact_v2.o: FLAGS += -DSNESDS_ARM_COMPACT_RUN=1

.DEFAULT_GOAL := $(SNESDS_CORE_LIB)
$(SNESDS_CORE_LIB): $(OBJECTS) $(LISTS)
	@rm -f $@
	@$(AR) rcs $@ $(OBJECTS)

$(OUT)/runtime/%.o: $(RT)/%.c tools/core.mk tools/env.sh
	@mkdir -p $(@D)
	@$(CC) $(FLAGS) -std=gnu11 -c $< -o $@

$(OUT)/runtime/%.o: $(RT)/%.cpp tools/core.mk tools/env.sh
	@mkdir -p $(@D)
	@$(CXX) $(FLAGS) -std=gnu++20 -fno-exceptions -fno-rtti -c $< -o $@

$(OUT)/%.o: build/%.c tools/core.mk tools/env.sh
	@mkdir -p $(@D)
	@$(CC) $(FLAGS) -std=gnu11 -c $< -o $@

$(OUT)/runtime/src/snes/gsu.o $(OUT)/runtime/src/core/common_cpu_infra.o $(OUT)/runtime/src/runner/runner_ppu_services.o: FLAGS += -include build/gen/sf_timing.h

# Only diagnostic GPU bounds define anything dma.c reads from this header.
$(OUT)/runtime/src/snes/dma.o: FLAGS += -include build/gen/sf_draw.h
$(OUT)/runtime/src/snes/dma.o: build/gen/sf_draw.h

$(CPU_OBJECTS): FLAGS += -include build/gen/sf_timing.h
# Clock switches also change the runtime definitions passed to every object.
# The generated header keeps its timestamp while those switches stay the same.
$(OBJECTS): build/gen/sf_timing.h

-include $(OBJECTS:.o=.d)
