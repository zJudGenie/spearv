"""SPEAR-V gem5 Bare-Metal / Security Monitor Runner based on BaselineBoard."""

import argparse
from pathlib import Path
from runpy import run_path

from m5.objects import RiscvBareMetal, RiscvISA, RiscvSemihosting

from gem5.resources.resource import DiskImageResource
from gem5.simulate.simulator import Simulator

def load_baseline_board(path: Path):
    """Load BaselineBoard, stripping sPMP-only parameters when absent in gem5."""
    if "enable_Sspmp" in RiscvISA._params:
        return run_path(str(path))["BaselineBoard"]
    spmp_tokens = (
        "enable_Sspmp",
        "enable_Sspmpen",
        "enable_Smpmpdeleg",
        "cpu.mmu.spmp",
    )
    src = "".join(
        line
        for line in path.read_text().splitlines(keepends=True)
        if not any(tok in line for tok in spmp_tokens)
    )
    ns = {"__file__": str(path)}
    exec(compile(src, str(path), "exec"), ns)
    return ns["BaselineBoard"]


# Load the shared BaselineBoard from baseline-board.py
baseline_board_path = Path(__file__).resolve().parent / "baseline-board.py"
BaselineBoard = load_baseline_board(baseline_board_path)


class BareMetalBaselineBoard(BaselineBoard):
    """BaselineBoard configured for RiscvBareMetal + RiscvSemihosting."""

    def __init__(self, binary_path: Path) -> None:
        super().__init__()
        self._baremetal_binary = str(binary_path.resolve())

    def set_baremetal_workload(self) -> None:
        self._set_fullsystem(True)
        self._add_disk_to_board(
            DiskImageResource(local_path=self._baremetal_binary)
        )
        self.workload = RiscvBareMetal(
            bootloader=self._baremetal_binary,
            semihosting=RiscvSemihosting(),
        )

    def _pre_instantiate(self, full_system=None):
        """Skip Linux DTB generation and instantiate BaselineBoard for bare-metal."""
        from gem5.components.boards.abstract_system_board import AbstractSystemBoard

        return AbstractSystemBoard._pre_instantiate(self, full_system=full_system)


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="SPEAR-V gem5 Bare-Metal Runner (BaselineBoard)"
    )
    parser.add_argument("binary", type=Path, help="Path to RISC-V ELF binary")
    parser.add_argument(
        "--cpu",
        choices=["minor"],
        default="minor",
        help="CPU model (fixed to 'minor' matching BaselineBoard)",
    )
    return parser.parse_args()


def main() -> None:
    args = parse_args()
    if not args.binary.is_file():
        raise FileNotFoundError(f"Missing bare-metal ELF: {args.binary}")

    board = BareMetalBaselineBoard(args.binary)
    board.set_baremetal_workload()

    print(
        f"=== Starting SPEAR-V Bare-Metal simulation [BaselineBoard / MinorCPU] "
        f"for {args.binary} ==="
    )
    simulator = Simulator(board=board)
    simulator.run()
    print(
        f"=== Simulation finished @ tick {simulator.get_current_tick()} "
        f"(cause: {simulator.get_last_exit_event_cause()}) ==="
    )


if __name__ in ("__main__", "__m5_main__"):
    main()
