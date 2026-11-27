#!/usr/bin/env python3
"""Prepare an editable QEMU virt copy of one lab from the mounted course repository."""

import argparse
from pathlib import Path
import re
import shutil
from tempfile import TemporaryDirectory


LABS = ("lab1", "lab2", "lab4", "lab5", "lab6", "lab7", "lab8", "lab10")


def replace(path, pattern, replacement, expected=1):
    content = path.read_text(encoding="utf-8")
    updated, count = re.subn(pattern, lambda match: replacement, content, flags=re.M)
    if count != expected:
        raise ValueError(f"{path.name}: expected {expected} matches for {pattern}, found {count}")
    path.write_text(updated, encoding="utf-8")


def prepare(lab, source):
    linker = source / "aarch64-kp.ld"
    replace(linker, r"0x29000000", "0x40200000")
    replace(linker, r"0x29800000", "0x40a00000")

    if lab == "lab1":
        replace(source / "main.c", r"0xC4010000", "0x09000000")
        return

    printer = source / "bsp/print.c"
    replace(printer, r"0xC4010000", "0x09000000", expected=2)
    replace(
        printer,
        r"    \*\(unsigned long long int \*\)\(0x09000000\) = ch;",
        "    *(volatile U32 *)(uintptr_t)0x09000000 = ch;",
    )

    if lab == "lab2":
        # GCC may use SIMD to zero the printf buffer.
        startup = source / "bsp/start.S"
        replace(
            startup,
            r"^(?:    )?B\s+OsEnterMain[^\n]*$",
            "    MOV x4, #(3 << 20)\n    MSR CPACR_EL1, x4\n    ISB\n    B OsEnterMain",
        )

    if lab in ("lab5", "lab6", "lab7", "lab8", "lab10"):
        config = source / "include/cpu_config.h"
        replace(config, r"0xd0000000ULL", "0x08000000ULL")
        replace(config, r"(?:0x100000U)(?=\s+// GICR)", "0x000a0000U")
        replace(config, r"0x40000U", "0x20000U")
        if lab != "lab10":
            replace(config, r"0xC4010000ULL", "0x09000000ULL")
        if lab in ("lab8", "lab10"):
            replace(config, r"0x29000000ULL", "0x40200000ULL")

    if lab == "lab10":
        replace(config, r"0x82230000U", "0x09000000U")
        replace(config, r"150000000U", "24000000U")
        replace(config, r"0xcb", "33")
        uart = source / "bsp/pl011.c"
        replace(uart, r"    WRITE_UINT32\(0, GPIO_U[TR]XD2_ADDR\);\n", "", expected=2)
        replace(
            uart,
            r"UART_LCR_H_8_BIT \| UART_LCR_H_FIFO_EN \| \(1<<1\) \| \(0<<3\)",
            "UART_LCR_H_8_BIT",
        )
        hwi = source / "bsp/hwi_init.c"
        # SPI IDs include the first 32 private interrupts when indexing GICD.
        replace(hwi, r"\(intId - MIN_GIC_SPI_NUM\)", "intId", expected=2)
        dispatch = source / "bsp/prt_exc.c"
        replace(dispatch, r'^#include "prt_typedef.h"$', '#include "prt_typedef.h"\n#include "cpu_config.h"')
        replace(dispatch, r"case 0xcb:", "case UART_INT_NUM:")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("lab", choices=LABS)
    parser.add_argument("--work-dir", type=Path, default=Path("/home/uniproton/qemu-work"))
    args = parser.parse_args()
    root = args.work_dir.resolve()
    destination = root / args.lab
    original = Path("/home/uniproton") / args.lab / "src"

    if destination.exists():
        parser.exit(1, f"Already exists: {destination}. Use that copy or choose a new --work-dir.\n")

    root.mkdir(parents=True, exist_ok=True)
    try:
        with TemporaryDirectory(prefix=".prepare-", dir=root) as staging:
            new_lab = Path(staging) / args.lab
            source = new_lab / "src"
            shutil.copytree(original, source)
            prepare(args.lab, source)
            (new_lab / "logs").mkdir()
            new_lab.rename(destination)
    except (OSError, ValueError) as error:
        parser.exit(1, f"Could not prepare {args.lab}: {error}\n")
    print(destination)


if __name__ == "__main__":
    main()
