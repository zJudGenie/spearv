#!/usr/bin/env bash
set -euo pipefail

# Build Linux (vmlinux), rootfs.ext2 (via Buildroot with prebuilt Bootlin
# toolchain), and SPEAR-V's BBL bootloader + M-mode Security Monitor
# (spearv/riscv-pk with vmlinux embedded as payload) in a space-free staging
# directory, then copy the resulting artifacts into <repo>/images/.

# Verifica veloce della sola configurazione (defconfig)
# ./build-linux.sh --defconfig-only

# Build completa (prima compilazione della toolchain + Linux + rootfs)
# ./build-linux.sh

# Avvio su gem5 al termine
# ./gem5/build/RISCV/gem5.opt spearv/runtime/spearv-linux.py \
#  --bootloader images/bbl \
#  --kernel images/vmlinux \
#  --disk-image images/rootfs.ext2

REPO_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
WORK_DIR="${WORK_DIR:-$HOME/Scaricati/spearv-br-build}"
OUT_DIR="${WORK_DIR}/output"
DL_DIR="${WORK_DIR}/dl"
BBL_BUILD_DIR="${WORK_DIR}/bbl-build"
IMAGES_DIR="${IMAGES_DIR:-${REPO_DIR}/images}"
DEFCONFIG="${DEFCONFIG:-riscv64_generic_defconfig}"
JOBS="${JOBS:-3}"

CLEAN=0
DEFCONFIG_ONLY=0
EXTRA_TARGETS=()

usage() {
    cat <<EOF
Usage: $(basename "$0") [options] [buildroot-make-targets...]

Options:
  --work-dir DIR     Space-free working directory (default: \$HOME/Scaricati/spearv-br-build)
  --jobs N           Parallelism for package builds (default: ${JOBS})
  --clean            Remove previous Buildroot & BBL output directories before building
  --defconfig-only   Sync and configure Buildroot, but do not run the build
  -h, --help         Show this help message

Examples:
  ./$(basename "$0")
  ./$(basename "$0") --clean
  ./$(basename "$0") --defconfig-only
  ./$(basename "$0") linux-rebuild
EOF
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        --work-dir)
            WORK_DIR="$2"
            OUT_DIR="${WORK_DIR}/output"
            DL_DIR="${WORK_DIR}/dl"
            BBL_BUILD_DIR="${WORK_DIR}/bbl-build"
            shift 2
            ;;
        --jobs)
            JOBS="$2"
            shift 2
            ;;
        --clean)
            CLEAN=1
            shift
            ;;
        --defconfig-only)
            DEFCONFIG_ONLY=1
            shift
            ;;
        -h|--help)
            usage
            exit 0
            ;;
        *)
            EXTRA_TARGETS+=("$1")
            shift
            ;;
    esac
done

if [[ "$WORK_DIR" == *" "* ]]; then
    echo "ERROR: WORK_DIR must not contain spaces: '$WORK_DIR'" >&2
    exit 1
fi

if [[ ! -f "${REPO_DIR}/buildroot/Makefile" ]]; then
    echo "ERROR: Buildroot submodule not found at '${REPO_DIR}/buildroot'." >&2
    echo "Run: git submodule update --init buildroot" >&2
    exit 1
fi

if [[ ! -f "${REPO_DIR}/overlays/configs/${DEFCONFIG}" ]]; then
    echo "ERROR: Defconfig not found at '${REPO_DIR}/overlays/configs/${DEFCONFIG}'." >&2
    exit 1
fi

if [[ ! -f "${REPO_DIR}/riscv-pk/configure" ]]; then
    echo "ERROR: SPEAR-V riscv-pk not found at '${REPO_DIR}/riscv-pk'." >&2
    exit 1
fi

echo "==> Staging Buildroot, overlays, and riscv-pk into: ${WORK_DIR}"
mkdir -p "${WORK_DIR}/buildroot" "${WORK_DIR}/overlays/spearv" "${WORK_DIR}/riscv-pk" "${DL_DIR}"

rsync -a --delete --exclude '.git' \
    "${REPO_DIR}/buildroot/" "${WORK_DIR}/buildroot/"
rsync -a --delete \
    "${REPO_DIR}/overlays/" "${WORK_DIR}/overlays/spearv/"
rsync -a --delete --exclude '.git' \
    "${REPO_DIR}/riscv-pk/" "${WORK_DIR}/riscv-pk/"

if [[ "$CLEAN" -eq 1 ]]; then
    echo "==> Cleaning previous output directories: ${OUT_DIR}, ${BBL_BUILD_DIR}"
    rm -rf "${OUT_DIR}" "${BBL_BUILD_DIR}"
fi
mkdir -p "${OUT_DIR}"

BR_MAKE_ARGS=(
    -C "${WORK_DIR}/buildroot"
    "O=${OUT_DIR}"
    "BR2_EXTERNAL=${WORK_DIR}/overlays/spearv"
    "BR2_DL_DIR=${DL_DIR}"
    "BR2_JLEVEL=${JOBS}"
)

if [[ ! -f "${OUT_DIR}/.config" || "$CLEAN" -eq 1 || "$DEFCONFIG_ONLY" -eq 1 ]]; then
    echo "==> Configuring Buildroot with ${DEFCONFIG}"
    make "${BR_MAKE_ARGS[@]}" "${DEFCONFIG}"
fi

if [[ "$DEFCONFIG_ONLY" -eq 1 ]]; then
    echo "==> Defconfig applied in ${OUT_DIR}/.config (skipping build)."
    exit 0
fi

echo "==> Building Linux + rootfs with Buildroot (BR2_JLEVEL=${JOBS})..."
if [[ ${#EXTRA_TARGETS[@]} -gt 0 ]]; then
    make "${BR_MAKE_ARGS[@]}" "${EXTRA_TARGETS[@]}"
else
    make "${BR_MAKE_ARGS[@]}"
fi

VMLINUX_PATH="${OUT_DIR}/images/vmlinux"
ROOTFS_PATH="${OUT_DIR}/images/rootfs.ext2"

for req in "$VMLINUX_PATH" "$ROOTFS_PATH"; do
    if [[ ! -f "$req" ]]; then
        echo "ERROR: Expected Buildroot artifact not found: ${req}" >&2
        exit 1
    fi
done

echo "==> Building SPEAR-V BBL (M-mode Security Monitor + Linux payload)..."
rm -rf "${BBL_BUILD_DIR}"
mkdir -p "${BBL_BUILD_DIR}"

(
    export PATH="${OUT_DIR}/host/opt/ext-toolchain/bin:${OUT_DIR}/host/bin:${PATH}"
    cd "${BBL_BUILD_DIR}"
    "${WORK_DIR}/riscv-pk/configure" \
        --host=riscv64-buildroot-linux-gnu \
        --with-arch=rv64imafd \
        --with-abi=lp64d \
        --with-payload="${VMLINUX_PATH}" \
        --disable-logo
    CFLAGS="-DDEBUG_TAG=0" make -j"${JOBS}" bbl
)

echo "==> Copying boot artifacts to ${IMAGES_DIR}"
mkdir -p "${IMAGES_DIR}"

cp -f "${BBL_BUILD_DIR}/bbl" "${IMAGES_DIR}/bbl"
cp -f "${VMLINUX_PATH}" "${IMAGES_DIR}/vmlinux"
cp -f "${ROOTFS_PATH}" "${IMAGES_DIR}/rootfs.ext2"

echo ""
echo "==> Build complete! Artifacts copied to: ${IMAGES_DIR}"
ls -lh "${IMAGES_DIR}/bbl" "${IMAGES_DIR}/vmlinux" "${IMAGES_DIR}/rootfs.ext2"
echo ""
echo "To create a fast boot checkpoint with atomic CPU:"
echo "  ./spearv/checkpoints/create_checkpoint.sh"
echo ""
echo "To restore and evaluate on minor CPU:"
echo "  ./gem5/build/RISCV/gem5.opt spearv/runtime/spearv-linux.py \\"
echo "    --cpu minor \\"
echo "    --checkpoint spearv/checkpoints/booted \\"
echo "    --kernel spearv/images/bbl \\"
echo "    --disk-image spearv/images/rootfs.ext2"
