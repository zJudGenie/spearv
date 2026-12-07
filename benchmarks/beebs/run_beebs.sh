#!/bin/bash
set -e

BASE_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
WORKSPACE="$(cd "${BASE_DIR}/../../.." && pwd)"
RUNSUPPORT_DIR="${WORKSPACE}/spearv/runtime"
GEM5_BIN="${WORKSPACE}/gem5/build/RISCV/gem5.opt"

BM_LIST=("nsichneu" "compress" "insertsort" "dijkstra" "bubblesort" "tarai" "statemate" "qsort")

TARGET_BM="${1:-all}"
CPU_MODEL="${2:-minor}"
TAG_MODE="${3:-MTAG64}"

if [ "$TARGET_BM" == "all" ]; then
    RUN_LIST=("${BM_LIST[@]}")
else
    RUN_LIST=("$TARGET_BM")
fi

echo "======================================================="
echo "  SPEAR-V GEM5 BEEBS BENCHMARK RUNNER"
echo "  Selected: ${RUN_LIST[*]}"
echo "  CPU Model: ${CPU_MODEL} | Tag Mode: ${TAG_MODE}"
echo "======================================================="

echo "[1/3] Compiling BEEBS benchmarks..."
make -C "${BASE_DIR}" -j4 TAG_MODE="${TAG_MODE}" "${RUN_LIST[@]}"

for bm in "${RUN_LIST[@]}"; do
    echo ""
    echo "-------------------------------------------------------"
    echo ">>> Running BEEBS Benchmark: $bm"
    echo "-------------------------------------------------------"

    OUT_BASE="${WORKSPACE}/m5out/beebs/baremetal/beebs_${bm}_baseline_${CPU_MODEL}"
    OUT_SPEAR="${WORKSPACE}/m5out/beebs/baremetal/beebs_${bm}_spearv_${CPU_MODEL}_${TAG_MODE}"

    rm -rf "${OUT_BASE}" "${OUT_SPEAR}"
    mkdir -p "${OUT_BASE}" "${OUT_SPEAR}"

    echo "[2/3] Simulating Baseline & SPEAR-V on gem5 (${CPU_MODEL^^} CPU)..."
    "${GEM5_BIN}" -d "${OUT_BASE}" "${RUNSUPPORT_DIR}/run_timing.py" \
      --cpu "${CPU_MODEL}" "${BASE_DIR}/build/beebs_${bm}_baseline.elf"

    "${GEM5_BIN}" -d "${OUT_SPEAR}" "${RUNSUPPORT_DIR}/run_timing.py" \
      --cpu "${CPU_MODEL}" "${BASE_DIR}/build/beebs_${bm}_spearv.elf"

    echo "[3/3] Overhead Evaluation for $bm (Baseline vs SPEAR-V ${TAG_MODE}):"
    python3 "${WORKSPACE}/runsupport/evaluate_overhead.py" \
      "${OUT_BASE}/stats.txt" \
      "${OUT_SPEAR}/stats.txt"
done

echo "======================================================="
echo "  BEEBS SPEAR-V Evaluation Complete!"
echo "======================================================="
