# Makefile for BEEBS Benchmark Suite on SPEAR-V (gem5)
# Compiles both Baseline (Sv39, MTAG0) and SPEAR-V Enclave (Sv39, MTAG64/MTAG128/MTAG32)

BENCHMARKS := nsichneu compress insertsort dijkstra bubblesort tarai statemate qsort

SM_DIR         ?= ../../riscv-pk
RUNSUPPORT_DIR ?= ../../runtime
WORK_DIR       ?= $(HOME)/Scaricati/spearv-br-build
GCC            ?= $(WORK_DIR)/output/host/opt/ext-toolchain/bin/riscv64-buildroot-linux-gnu-gcc

TAG_MODE   ?= MTAG64

# Calibrated iteration counts (shared with Makefile.linux) so every benchmark
# runs >= 200k cycles inside the isolated measurement window.
ITERS_nsichneu   := 40
ITERS_compress   := 60
ITERS_insertsort := 400
ITERS_dijkstra   := 1
ITERS_bubblesort := 4
ITERS_tarai      := 400
ITERS_statemate  := 150
ITERS_qsort      := 150

CFLAGS     := -march=rv64gc -mabi=lp64d -O1 -static -nostdlib -nostartfiles -ffreestanding -mcmodel=medany \
              -fno-pic -fno-pie -fno-stack-protector -Wl,--no-relax \
              -falign-functions=64 -fno-builtin-printf -fno-common -Wno-attributes \
              -include config.h \
              -Wa,--defsym,mbadaddr=0x343,--defsym,sbadaddr=0x143,--defsym,sptbr=0x180 \
              -I. -I$(RUNSUPPORT_DIR) -I$(SM_DIR)/machine -I$(SM_DIR)/pk -I$(SM_DIR)/util \
              -DDEBUG_TAG=0 -DSPEARV_TAG_MODE=$(TAG_MODE)

BUILD_DIR  := build

SM_SRCS    := $(SM_DIR)/machine/mentry.S \
              $(SM_DIR)/machine/mtrap.c \
              $(SM_DIR)/machine/emulation.c \
              $(SM_DIR)/machine/tag.c \
              $(SM_DIR)/machine/tag_tagstore.c \
              $(SM_DIR)/machine/tag_virtual_memory.c \
              $(SM_DIR)/machine/tag_debug.c \
              $(SM_DIR)/machine/misaligned_ldst.c \
              $(SM_DIR)/machine/flush_icache.c \
              $(SM_DIR)/util/snprintf.c

SM_OBJS    := $(BUILD_DIR)/mentry.o \
              $(BUILD_DIR)/mtrap.o \
              $(BUILD_DIR)/emulation.o \
              $(BUILD_DIR)/tag.o \
              $(BUILD_DIR)/tag_tagstore.o \
              $(BUILD_DIR)/tag_virtual_memory.o \
              $(BUILD_DIR)/tag_debug.o \
              $(BUILD_DIR)/misaligned_ldst.o \
              $(BUILD_DIR)/flush_icache.o \
              $(BUILD_DIR)/snprintf.o \
              $(BUILD_DIR)/sm_platform.o \
              $(BUILD_DIR)/support.o

BASELINE_ELFS := $(patsubst %,$(BUILD_DIR)/beebs_%_baseline.elf,$(BENCHMARKS))
SPEARV_ELFS   := $(patsubst %,$(BUILD_DIR)/beebs_%_spearv.elf,$(BENCHMARKS))

.PHONY: all clean $(BENCHMARKS)

all: $(BASELINE_ELFS) $(SPEARV_ELFS)

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

$(BUILD_DIR)/mentry.o: $(SM_DIR)/machine/mentry.S | $(BUILD_DIR)
	$(GCC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/mtrap.o: $(SM_DIR)/machine/mtrap.c | $(BUILD_DIR)
	$(GCC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/emulation.o: $(SM_DIR)/machine/emulation.c | $(BUILD_DIR)
	$(GCC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/tag.o: $(SM_DIR)/machine/tag.c | $(BUILD_DIR)
	$(GCC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/tag_tagstore.o: $(SM_DIR)/machine/tag_tagstore.c | $(BUILD_DIR)
	$(GCC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/tag_virtual_memory.o: $(SM_DIR)/machine/tag_virtual_memory.c | $(BUILD_DIR)
	$(GCC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/tag_debug.o: $(SM_DIR)/machine/tag_debug.c | $(BUILD_DIR)
	$(GCC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/misaligned_ldst.o: $(SM_DIR)/machine/misaligned_ldst.c | $(BUILD_DIR)
	$(GCC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/flush_icache.o: $(SM_DIR)/machine/flush_icache.c | $(BUILD_DIR)
	$(GCC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/snprintf.o: $(SM_DIR)/util/snprintf.c | $(BUILD_DIR)
	$(GCC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/sm_platform.o: $(RUNSUPPORT_DIR)/sm_platform.c | $(BUILD_DIR)
	$(GCC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/support.o: support.c | $(BUILD_DIR)
	$(GCC) $(CFLAGS) -c $< -o $@

.SECONDEXPANSION:
$(BUILD_DIR)/dijkstra_bench_target.o: beebs/src/dijkstra/dijkstra_small.c | $(BUILD_DIR)
	$(GCC) $(CFLAGS) -DITERS_dijkstra=$(ITERS_dijkstra) -c $< -o $@

$(BUILD_DIR)/%_bench_target.o: beebs/src/$$*/$$*.c | $(BUILD_DIR)
	$(GCC) $(CFLAGS) -DITERS_$*=$(ITERS_$*) -c $< -o $@

$(BUILD_DIR)/main_%_baseline.o: main_beebs_baseline.c | $(BUILD_DIR)
	$(GCC) $(CFLAGS) -DBENCH_NAME=\"$*\" -DBENCH_ITERS=$(ITERS_$*) -c $< -o $@

$(BUILD_DIR)/main_%_spearv.o: main_beebs_spearv.c | $(BUILD_DIR)
	$(GCC) $(CFLAGS) -DBENCH_NAME=\"$*\" -DBENCH_ITERS=$(ITERS_$*) -c $< -o $@

$(BUILD_DIR)/beebs_%_baseline.elf: $(SM_OBJS) $(BUILD_DIR)/main_%_baseline.o $(BUILD_DIR)/%_bench_target.o link_spearv.ld
	$(GCC) $(CFLAGS) -T link_spearv.ld $(SM_OBJS) $(BUILD_DIR)/main_$*_baseline.o $(BUILD_DIR)/$*_bench_target.o -lgcc -o $@

$(BUILD_DIR)/beebs_%_spearv.elf: $(SM_OBJS) $(BUILD_DIR)/main_%_spearv.o $(BUILD_DIR)/%_bench_target.o link_spearv.ld
	$(GCC) $(CFLAGS) -T link_spearv.ld $(SM_OBJS) $(BUILD_DIR)/main_$*_spearv.o $(BUILD_DIR)/$*_bench_target.o -lgcc -o $@

$(BENCHMARKS): %: $(BUILD_DIR)/beebs_%_baseline.elf $(BUILD_DIR)/beebs_%_spearv.elf

clean:
	rm -rf $(BUILD_DIR)
