"""Configure Linux boot on the shared gem5 baseline board for SPEAR-V."""

import argparse
from pathlib import Path
from runpy import run_path
from typing import Optional

from gem5.components.boards.riscv_board import RiscvBoard
from gem5.components.cachehierarchies.classic.no_cache import NoCache
from gem5.components.memory.dram_interfaces.ddr3 import DDR3_1600_8x8
from gem5.components.memory.memory import ChanneledMemory
from gem5.components.processors.cpu_types import CPUTypes
from gem5.components.processors.simple_processor import SimpleProcessor
from gem5.isas import ISA
from gem5.resources.resource import (
    BootloaderResource,
    DiskImageResource,
    KernelResource,
    obtain_resource,
)
from gem5.simulate.exit_event import ExitEvent
from gem5.simulate.simulator import Simulator


def parse_args() -> argparse.Namespace:
    """Parse CLI arguments for local Linux artifacts or gem5-resources."""
    parser = argparse.ArgumentParser(
        description="Run Linux on shared gem5 baseline (SPEAR-V board)"
    )
    parser.add_argument(
        "--cpu",
        choices=["minor", "atomic"],
        default="minor",
        help=(
            "CPU model: 'minor' uses the exact shared BaselineBoard "
            "(RiscvMinorCPU + 8-way L1); 'atomic' uses RiscvAtomicSimpleCPU "
            "for fast functional boot/testing or checkpoint creation"
        ),
    )
    parser.add_argument(
        "--checkpoint",
        type=Path,
        default=None,
        help="Optional gem5 checkpoint directory to restore from",
    )
    parser.add_argument(
        "--save-checkpoint",
        type=Path,
        default=None,
        help=(
            "Optional directory where gem5 will save a checkpoint when the "
            "guest executes an m5 checkpoint instruction"
        ),
    )
    parser.add_argument(
        "--use-gem5-resources",
        action="store_true",
        help=(
            "Boot the prebuilt gem5-resources workload "
            "('riscv-ubuntu-24.04-boot') instead of local artifacts"
        ),
    )
    parser.add_argument(
        "--kernel",
        type=Path,
        help=(
            "Path to RISC-V Linux kernel ELF (vmlinux), or to BBL with an "
            "embedded Linux payload when --bootloader is omitted"
        ),
    )
    parser.add_argument(
        "--disk-image",
        type=Path,
        help="Path to the root filesystem disk image (e.g. rootfs.ext2)",
    )
    parser.add_argument(
        "--bootloader",
        type=Path,
        default=None,
        help=(
            "Optional path to M-mode bootloader/firmware ELF "
            "(e.g. OpenSBI fw_jump.elf or standalone bbl)"
        ),
    )
    parser.add_argument(
        "--root-partition",
        type=str,
        default=None,
        help=(
            "Optional root partition suffix on /dev/vda (e.g. '1' for "
            "/dev/vda1; omit for raw unpartitioned ext2/ext4 images)"
        ),
    )
    parser.add_argument(
        "--kernel-args",
        nargs="+",
        default=None,
        help=(
            "Optional kernel command-line arguments "
            "(default: earlycon=sbi console=ttyS0 root=/dev/vda[<part>] rw)"
        ),
    )
    parser.add_argument(
        "--readfile",
        type=Path,
        default=None,
        help="Optional host script passed to the guest via m5 readfile",
    )
    parser.add_argument(
        "--dtb-addr",
        type=lambda x: int(x, 0),
        default=None,
        help="Optional override for DTB load address (default: 0x87E00000)",
    )

    args = parser.parse_args()

    if not args.use_gem5_resources:
        if args.kernel is None or args.disk_image is None:
            parser.error(
                "Provide --kernel and --disk-image, or pass --use-gem5-resources"
            )
        for path in (args.kernel, args.disk_image, args.bootloader, args.readfile):
            if path is not None and not path.is_file():
                parser.error(f"Missing boot artifact: {path}")

    return args


# Load the existing hyphenated filename relative to this script, not the cwd.
baseline_board_path = Path(__file__).resolve().parent / "baseline-board.py"
_baseline_ns = run_path(str(baseline_board_path))
BaselineBoard = _baseline_ns["BaselineBoard"]
BaselineDDR3_1600_8x8 = _baseline_ns["BaselineDDR3_1600_8x8"]
EightWayPrivateL1CacheHierarchy = _baseline_ns["EightWayPrivateL1CacheHierarchy"]


class SpearVBoard(BaselineBoard):
    """Extend the shared baseline board for Linux and SPEAR-V boot."""

    def __init__(self, dtb_addr: Optional[int] = None) -> None:
        super().__init__()
        self._spearv_dtb_addr = dtb_addr

    def _pre_instantiate(self, full_system=None):
        """Apply board-specific workload overrides after RiscvBoard setup."""
        root = super()._pre_instantiate(full_system)
        if self._spearv_dtb_addr is not None:
            self.workload.dtb_addr = self._spearv_dtb_addr
        return root


class SpearVAtomicBoard(RiscvBoard):
    """Fast atomic board (matching 4 GiB DRAM) for rapid boot & checkpoints."""

    def __init__(self, dtb_addr: Optional[int] = None) -> None:
        processor = SimpleProcessor(
            cpu_type=CPUTypes.ATOMIC, isa=ISA.RISCV, num_cores=1
        )
        memory = ChanneledMemory(
            BaselineDDR3_1600_8x8,
            num_channels=1,
            interleaving_size=64,
            size="4GiB",
        )
        super().__init__(
            clk_freq="1GHz",
            processor=processor,
            memory=memory,
            cache_hierarchy=EightWayPrivateL1CacheHierarchy(
                l1i_size="32KiB",
                l1d_size="32KiB",
            ),
        )
        self._spearv_dtb_addr = dtb_addr

    def _pre_instantiate(self, full_system=None):
        root = super()._pre_instantiate(full_system)
        if self._spearv_dtb_addr is not None:
            self.workload.dtb_addr = self._spearv_dtb_addr
        return root


def main() -> None:
    args = parse_args()
    if args.cpu == "atomic":
        board = SpearVAtomicBoard(dtb_addr=args.dtb_addr)
    else:
        board = SpearVBoard(dtb_addr=args.dtb_addr)

    if args.use_gem5_resources:
        board.set_workload(
            obtain_resource(
                "riscv-ubuntu-24.04-boot",
                resource_version="2.0.0",
            )
        )
    else:
        root_dev = "/dev/vda" + (args.root_partition or "")
        kernel_args = args.kernel_args or [
            "earlycon=sbi",
            "console=ttyS0",
            f"root={root_dev}",
            "rw",
        ]
        workload_kwargs = {
            "kernel": KernelResource(local_path=str(args.kernel.resolve())),
            "disk_image": DiskImageResource(
                local_path=str(args.disk_image.resolve()),
                root_partition=args.root_partition,
            ),
            "kernel_args": kernel_args,
        }
        if args.bootloader is not None:
            workload_kwargs["bootloader"] = BootloaderResource(
                local_path=str(args.bootloader.resolve())
            )
        if args.readfile is not None:
            workload_kwargs["readfile"] = str(args.readfile.resolve())
        if args.checkpoint is not None:
            workload_kwargs["checkpoint"] = args.checkpoint.resolve()

        board.set_kernel_disk_workload(**workload_kwargs)

    on_exit_event = {}
    if args.save_checkpoint is not None:
        ckpt_dir = args.save_checkpoint.resolve()

        def save_ckpt_handler():
            ckpt_dir.mkdir(parents=True, exist_ok=True)
            print(f"Saving gem5 checkpoint to {ckpt_dir}...")
            simulator.save_checkpoint(ckpt_dir)
            yield True

        on_exit_event[ExitEvent.CHECKPOINT] = save_ckpt_handler()

    simulator = Simulator(board=board, on_exit_event=on_exit_event or None)
    simulator.run()


if __name__ in ("__main__", "__m5_main__"):
    main()
