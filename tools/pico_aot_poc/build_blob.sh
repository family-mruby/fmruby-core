#!/bin/sh
# Builds blob.bin (machine code for the P4) with the firmware's compiler.
# Run in fmruby-core: sh tools/pico_aot_poc/build_blob.sh
set -e
docker run --rm -u "$(id -u):$(id -g)" -v "$PWD:/project" -w /project/tools/pico_aot_poc \
  -e HOME=/tmp --entrypoint bash ghcr.io/family-mruby/fmruby-esp32-build:v5.5.4 -c '
. $IDF_PATH/export.sh >/dev/null 2>&1
set -e
P=riscv32-esp-elf; F="-march=rv32imafc_zicsr_zifencei -mabi=ilp32f"
mkdir -p out
$P-gcc $F -O2 -fPIC -fno-jump-tables -ffreestanding -c paot_kernels.c -o out/k.o
$P-gcc $F -c blob_head.S -o out/h.o
$P-ld -m elf32lriscv -T blob.ld out/h.o out/k.o -o out/blob.elf
$P-objcopy -O binary -j .text out/blob.elf out/blob.bin
$P-nm -n out/blob.elf; $P-objdump -d out/blob.elf > out/blob.lst; ls -l out/blob.bin'
