"""RISC-V full-system board with the project's shared hardware baseline.

Guest firmware, kernel, and disk are supplied separately by the caller.
The local gem5 supports Sv39, but also unconditionally advertises extensions
including Zba/Zbb/Zbs, Svnapot, and Sscsrind; this is not a strict RV64GC ISA.
"""

from m5.objects import RiscvISA
from m5.objects.RiscvCPU import RiscvMinorCPU

from gem5.components.boards.riscv_board import RiscvBoard
from gem5.components.cachehierarchies.classic.private_l1_cache_hierarchy import (
    PrivateL1CacheHierarchy,
)
from gem5.components.memory.dram_interfaces.ddr3 import DDR3_1600_8x8
from gem5.components.memory.memory import ChanneledMemory
from gem5.components.processors.base_cpu_core import BaseCPUCore
from gem5.components.processors.base_cpu_processor import BaseCPUProcessor
from gem5.isas import ISA


class BaselineDDR3_1600_8x8(DDR3_1600_8x8):
    """DDR3-1600 device configuration with one rank per channel."""

    ranks_per_channel = 1


class EightWayPrivateL1CacheHierarchy(PrivateL1CacheHierarchy):
    """Private split L1 caches configured as eight-way associative."""

    def incorporate_cache(self, board: RiscvBoard) -> None:
        """Connect the standard private split caches and set their associativity."""
        super().incorporate_cache(board)
        for cache in self.l1icaches + self.l1dcaches:
            cache.assoc = 8


class BaselineBoard(RiscvBoard):
    """One-hart full-system board matching the common evaluation baseline."""

    def __init__(self) -> None:
        """Build the fixed 1 GHz processor, cache, and memory configuration."""
        cpu = RiscvMinorCPU(cpu_id=0)
        cpu.isa = [
            RiscvISA(
                riscv_type="RV64",
                privilege_mode_set="MSU",
                enable_rvv=False,
                enable_Zicbom_fs=False,
                enable_Zicboz_fs=False,
                enable_Zcd=True,
                enable_Smrnmi=False,
            )
        ]
        cpu.mmu.itb.size = 64
        cpu.mmu.dtb.size = 64
        cpu.mmu.pmp.pmp_entries = 16

        processor = BaseCPUProcessor(
            cores=[BaseCPUCore(core=cpu, isa=ISA.RISCV)]
        )
        memory = ChanneledMemory(
            BaselineDDR3_1600_8x8,
            num_channels=1,
            interleaving_size=64,
            size="4GiB",
        )
        cache_hierarchy = EightWayPrivateL1CacheHierarchy(
            l1i_size="32KiB",
            l1d_size="32KiB",
        )

        super().__init__(
            clk_freq="1GHz",
            processor=processor,
            memory=memory,
            cache_hierarchy=cache_hierarchy,
        )
