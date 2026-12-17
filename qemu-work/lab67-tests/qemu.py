"""Shared QEMU configuration and bounded serial capture for Linux and WSL."""
import os
import select
import subprocess
import time

command = "qemu-system-aarch64 -M virt,gic-version=3 -cpu cortex-a53 -m 128M -smp 1 -nic none -display none -monitor none -serial stdio".split()


def boot(elf, log=None):
    args = command + ["-device", f"loader,file={elf},cpu-num=0"]
    with subprocess.Popen(args, stdout=subprocess.PIPE, stderr=subprocess.STDOUT) as qemu:
        deadline = time.monotonic() + 4
        data = b""
        try:
            while time.monotonic() < deadline:
                if not select.select([qemu.stdout], [], [], 0.1)[0]:
                    continue
                chunk = os.read(qemu.stdout.fileno(), 8192)
                if not chunk:
                    break
                data += chunk
                if {b"IDLE", b"STOP inconsistent"}.intersection(data.splitlines()):
                    break
        finally:
            qemu.terminate()
            try:
                qemu.wait(timeout=2)
            except subprocess.TimeoutExpired:
                qemu.kill()
                qemu.wait()
    if log is not None:
        log.write_bytes(data)
    return data.decode(errors="replace").replace("\r", "")
