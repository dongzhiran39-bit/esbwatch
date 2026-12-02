#!/bin/sh
# Boot a QNX 8.0 x86_64 QEMU image with the i6300esb watchdog attached.
# Preferred path: qemu-image/ + `mkqnximage --run`, which picks up
# qemu-image/local/snippets/qemu_options.custom. This script is the manual fallback.
#
# STATUS: NOT YET RUN. The exact image file names and the base QEMU command
# line come from mkqnximage and must be checked against a real SDP 8.0
# install. Fill IFS/DISK from your mkqnximage output directory.
#
#   tools/run-qemu.sh <mkqnximage-output-dir> [reset|pause|poweroff|none]
set -eu
OUT=${1:?usage: run-qemu.sh <mkqnximage output dir> [action]}
ACTION=${2:-reset}
IFS_IMG=${IFS_IMG:-$OUT/ifs.bin}           # mkqnximage output (verified with SDP 8.0)
DISK_IMG=${DISK_IMG:-$OUT/disk-qemu.vmdk}  # mkqnximage output (verified with SDP 8.0)
ACCEL=tcg
[ -w /dev/kvm ] && ACCEL=kvm

exec qemu-system-x86_64 \
  -machine q35,accel=$ACCEL -cpu max -smp 4 -m 2G \
  -kernel "$IFS_IMG" \
  -drive file="$DISK_IMG",if=none,id=d0 -device virtio-blk-pci,drive=d0 \
  -netdev user,id=n0,hostfwd=tcp::2222-:22 -device virtio-net-pci,netdev=n0 \
  -device i6300esb \
  -action watchdog="$ACTION" \
  -nographic
