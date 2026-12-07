#!/usr/bin/env python3
"""Run all 8 BEEBS benchmarks (Baseline vs SPEAR-V Enclave) on Linux/gem5.

Restores from checkpoints/booted on BaselineBoard (RiscvMinorCPU) for each
benchmark, runs baseline and spearv modes, and prints a comparison table.
"""

import argparse
import math
import re
import subprocess
from pathlib import Path

BENCHMARKS = [
    "nsichneu",
    "compress",
    "insertsort",
    "dijkstra",
    "bubblesort",
    "tarai",
    "statemate",
    "qsort",
]

REPO_DIR = Path(__file__).resolve().parent.parent.parent.parent
SPEARV_DIR = REPO_DIR / "spearv"
GEM5_BIN = REPO_DIR / "gem5/build/RISCV/gem5.opt"
BOARD_SCRIPT = SPEARV_DIR / "runtime/spearv-linux.py"
KERNEL_BIN = SPEARV_DIR / "images/bbl"
DISK_IMAGE = SPEARV_DIR / "images/rootfs.ext2"
CKPT_DIR = SPEARV_DIR / "checkpoints/booted"
OUT_ROOT = SPEARV_DIR / "m5out/beebs/linux"


def parse_stats(stats_file: Path) -> dict:
    """Extract cycles, insts, cpi, dtlb misses, dram reads from isolated window."""
    if not stats_file.is_file():
        return {}
    text = stats_file.read_text(errors="replace")
    blocks = text.split("---------- Begin Simulation Statistics ----------")
    # Block 1 corresponds to the isolated benchmark window (reset_stats -> dump_stats)
    target = blocks[1] if len(blocks) > 2 else text
    res = {}
    for key, pat in [
        ("sim_cycles", r"board\.processor\.cores\.core\.numCycles\s+(\d+)"),
        ("sim_insts", r"simInsts\s+(\d+)"),
        ("cpi", r"board\.processor\.cores\.core\.cpi\s+([0-9.]+)"),
        ("ipc", r"board\.processor\.cores\.core\.ipc\s+([0-9.]+)"),
        ("dtlb_misses", r"board\.processor\.cores\.core\.mmu\.dtb\.misses\s+(\d+)"),
        ("dram_reads", r"board\.memory\.mem_ctrl\.dram\.numReads::total\s+(\d+)"),
    ]:
        m = re.search(pat, target)
        if m:
            res[key] = m.group(1)
    return res


def parse_terminal(term_file: Path, mode: str) -> dict:
    """Extract rdcycle count, lifecycle cycles, and verification status."""
    if not term_file.is_file():
        return {}
    text = term_file.read_text(errors="replace")
    tag = "BEEBS-LINUX-BASELINE" if mode == "baseline" else "BEEBS-LINUX-SPEARV"
    m = re.search(
        rf"\[{tag}\]\s+Result=(-?\d+)\s+Verification=(\w+)\s+Cycles=(\d+)",
        text,
    )
    if not m:
        return {}
    res = {
        "result": m.group(1),
        "verified": m.group(2),
        "rdcycle": int(m.group(3)),
    }
    m_tr = re.search(r"TAGRESET=(\d+)\s+cyc", text)
    if m_tr:
        res["tagreset"] = int(m_tr.group(1))
    m_lc = re.search(r"ECREATE=(\d+)\s+cyc\s+\|\s+EDESTROY=(\d+)\s+cyc", text)
    if m_lc:
        res["ecreate"] = int(m_lc.group(1))
        res["edestroy"] = int(m_lc.group(2))
    return res


def run_one(bench: str, mode: str) -> dict:
    run_dir = OUT_ROOT / f"{bench}_{mode}"
    run_dir.mkdir(parents=True, exist_ok=True)
    script_path = run_dir / "run.sh"
    taginit_cmd = "/root/beebs/spearv_taginit\n" if mode == "spearv" else ""
    script_path.write_text(
        f"#!/bin/sh\n"
        f"{taginit_cmd}"
        f"/root/beebs/beebs_{bench}_{mode}\n"
        f"echo BEEBS_EXIT_CODE=$?\n"
        f"/usr/bin/m5 exit\n"
    )
    script_path.chmod(0o755)

    cmd = [
        str(GEM5_BIN),
        "-d",
        str(run_dir),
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
    print(f"==> Running {bench} ({mode})...", flush=True)
    proc = subprocess.run(cmd, cwd=REPO_DIR, capture_output=True, text=True)
    term_info = parse_terminal(run_dir / "board.platform.terminal", mode)
    stat_info = parse_stats(run_dir / "stats.txt")
    return {
        "bench": bench,
        "mode": mode,
        "rc": proc.returncode,
        **term_info,
        **stat_info,
    }


def main() -> None:
    parser = argparse.ArgumentParser(description="Run BEEBS Linux suite on gem5")
    parser.add_argument(
        "benchmarks",
        nargs="*",
        default=BENCHMARKS,
        help="Subset of benchmarks to run (default: all 8)",
    )
    args = parser.parse_args()

    OUT_ROOT.mkdir(parents=True, exist_ok=True)
    rows = []
    for bench in args.benchmarks:
        bl = run_one(bench, "baseline")
        sv = run_one(bench, "spearv")
        rows.append((bench, bl, sv))

    print("\n" + "=" * 106)
    print(
        f"{'Benchmark':<11} {'Insts(B/S)':>17} {'Base Cyc':>10} {'SV Cyc':>10} "
        f"{'Overhead':>9} {'DTLB(B/S)':>10} {'DRAMr(B/S)':>11} {'Ver':>9}"
    )
    print("-" * 106)
    ratios = []
    for bench, bl, sv in rows:
        b_cyc = bl.get("rdcycle")
        s_cyc = sv.get("rdcycle")
        if b_cyc and s_cyc:
            ratios.append(s_cyc / b_cyc)
            oh = f"{((s_cyc - b_cyc) / b_cyc) * 100:+.2f}%"
        else:
            oh = "N/A"
        inst_s = f"{bl.get('sim_insts', '-')}/{sv.get('sim_insts', '-')}"
        dtlb_s = f"{bl.get('dtlb_misses', '0')}/{sv.get('dtlb_misses', '0')}"
        dram_s = f"{bl.get('dram_reads', '0')}/{sv.get('dram_reads', '0')}"
        ver_s = f"{bl.get('verified', '-')[:4]}/{sv.get('verified', '-')[:4]}"
        print(
            f"{bench:<11} {inst_s:>17} {str(b_cyc or 'N/A'):>10} {str(s_cyc or 'N/A'):>10} "
            f"{oh:>9} {dtlb_s:>10} {dram_s:>11} {ver_s:>9}"
        )
    if ratios:
        geomean_oh = (math.exp(sum(math.log(r) for r in ratios) / len(ratios)) - 1.0) * 100.0
        print("-" * 106)
        print(f"{'Geomean':<11} {'':>17} {'':>10} {'':>10} {geomean_oh:>+8.2f}%")
    print("=" * 106)


if __name__ == "__main__":
    main()
