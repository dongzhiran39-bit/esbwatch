# QEMU image for the demo

mkqnximage reads extra files and QEMU options from `local/snippets/`. This
mechanism comes from QNX's own Custom Target Image build
(`targets/qemu/snippets/qemu_options.custom`).

```sh
source ~/qnx800/qnxsdp-env.sh
make -C ../qnx ARCHES=x86_64
cd qemu-image
mkqnximage --type=qemu --arch=x86_64 --build     # first time
mkqnximage --run                                  # adds -device i6300esb -action watchdog=reset
```

STATUS: not yet run. See ../docs/STATUS.md.
