#!/usr/bin/env python3
"""Run all 8 BEEBS benchmarks (Baseline vs SPEAR-V Enclave) in a single Linux/gem5 simulation.

Restores from checkpoints/booted on BaselineBoard (RiscvMinorCPU), runs all
baseline benchmarks, initializes the SPEAR-V tag store once, and runs all
SPEAR-V enclave benchmarks, producing spearv/m5out/beebs/linux/board.platform.terminal.
"""

import argparse
import subprocess
import sys
from pathlib import Path

BENCHMARKS = [
    "bubblesort",
    "compress",
    "dijkstra",
    "insertsort",
    "nsichneu",
    "qsort",
    "statemate",
    "tarai",
]

REPO_DIR = Path(__file__).resolve().parent.parent.parent.parent
SPEARV_DIR = REPO_DIR / "spearv"
GEM5_BIN = REPO_DIR / "gem5/build/RISCV/gem5.opt"
BOARD_SCRIPT = SPEARV_DIR / "runtime/spearv-linux.py"
KERNEL_BIN = SPEARV_DIR / "images/bbl"
DISK_IMAGE = SPEARV_DIR / "images/rootfs.ext2"
CKPT_DIR = SPEARV_DIR / "checkpoints/booted"
CKPT_SCRIPT = SPEARV_DIR / "checkpoints/ckpt.sh"
CKPT_M5OUT = SPEARV_DIR / "m5out/ckpt"
OUT_ROOT = SPEARV_DIR / "m5out/beebs/linux"


def create_checkpoint() -> None:
    """Boot Linux on atomic CPU and save a checkpoint at the ready prompt."""
    CKPT_DIR.mkdir(parents=True, exist_ok=True)
    CKPT_M5OUT.mkdir(parents=True, exist_ok=True)
    ckpt_cmd = [
        str(GEM5_BIN),
        "-d",
        str(CKPT_M5OUT),
        str(BOARD_SCRIPT),
        "--cpu",
        "atomic",
        "--save-checkpoint",
        str(CKPT_DIR),
        "--kernel",
        str(KERNEL_BIN),
        "--disk-image",
        str(DISK_IMAGE),
        "--readfile",
        str(CKPT_SCRIPT),
    ]
    print(f"==> Creating SPEAR-V Linux boot checkpoint in {CKPT_DIR}...", flush=True)
    proc = subprocess.run(ckpt_cmd, cwd=REPO_DIR)
    if proc.returncode != 0:
        sys.exit(proc.returncode)


def main() -> None:
    parser = argparse.ArgumentParser(description="Run BEEBS Linux suite on gem5 in a single simulation")
    parser.add_argument(
        "--rebuild-checkpoint",
        action="store_true",
        help="Recreate checkpoints/booted with --cpu atomic before running minor evaluation",
    )
    parser.add_argument(
        "benchmarks",
        nargs="*",
        default=BENCHMARKS,
        help="Subset of benchmarks to run (default: all 8)",
    )
    args = parser.parse_args()

    if args.rebuild_checkpoint or not (CKPT_DIR / "m5.cpt").is_file():
        create_checkpoint()

    OUT_ROOT.mkdir(parents=True, exist_ok=True)
    script_path = OUT_ROOT / "run.sh"

    lines = ["#!/bin/sh", "set -eu"]
    for bench in args.benchmarks:
        lines.append(f"/root/beebs/beebs_{bench}_baseline")
    lines.append("/root/beebs/spearv_taginit")
    for bench in args.benchmarks:
        lines.append(f"/root/beebs/beebs_{bench}_spearv")
    lines.append("echo '[ALL PASS] spearv linux beebs'")
    lines.append("/usr/bin/m5 exit")

    script_path.write_text("\n".join(lines) + "\n")
    script_path.chmod(0o755)

    cmd = [
        str(GEM5_BIN),
        "-d",
        str(OUT_ROOT),
        str(BOARD_SCRIPT),
        "--cpu",
        "minor",
        "--checkpoint",
        str(CKPT_DIR),
        "--kernel",
        str(KERNEL_BIN),
        "--disk-image",
        str(DISK_IMAGE),
        "--readfile",
        str(script_path),
    ]
    print(f"==> Running SPEAR-V Linux BEEBS ({', '.join(args.benchmarks)}) in a single simulation...", flush=True)
    proc = subprocess.run(cmd, cwd=REPO_DIR)
    sys.exit(proc.returncode)


if __name__ == "__main__":
    main()
