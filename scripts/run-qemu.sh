#!/bin/sh
# Run a built xv6 image.  Build first with: make
set -eu
cd "$(dirname "$0")/.."

QEMU=${QEMU:-qemu-system-riscv64}
CPUS=${CPUS:-3}

if [ ! -f kernel/kernel ] || [ ! -f fs.img ]; then
  echo "kernel/kernel or fs.img missing; run 'make' first" >&2
  exit 1
fi

exec "$QEMU" -machine virt -bios none -kernel kernel/kernel \
  -m 128M -smp "$CPUS" -nographic \
  -global virtio-mmio.force-legacy=false \
  -drive file=fs.img,if=none,format=raw,id=x0 \
  -device virtio-blk-device,drive=x0,bus=virtio-mmio-bus.0
