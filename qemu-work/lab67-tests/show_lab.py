"""Run the report cases on Linux or WSL. All ELF files come from one build."""
import argparse
import hashlib
import re
import subprocess
from pathlib import Path
from qemu import boot, command as QEMU

CASES = {
    "s11": ("life-30-35", "life-35-30"),
    "s13": ("gate0", "gate1", "errors"),
    "tick": ("lab6",),
    "trace7": ("trace7",),
    "lab7": ("lab7",),
    "s17": ("before", "after"),
    "s18": ("rr5", "lab6", "lab7"),
}
def summary(lines):
    return [line for line in lines if line.startswith("P1=") or "PASS" in line or line == "IDLE"]


def check(name, lines):
    if name.startswith("life-"):
        _, a, b = name.split("-")
        order = sorted([("1", a), ("2", b)], key=lambda pair: int(pair[1]))
        events = [f"T{i} create.suspended=1 resume.ready=1" for i in ("1", "2")]
        for i, prio in order:
            events += [f"T{i} run  priority={prio}", f"T{i} exit ready=0"]
        return [l for l in lines if l.startswith(("T1 ", "T2 "))] == events
    if name in ("gate0","gate1"):
        ops = [l.split()[0] for l in lines if l.startswith(("P.", "V."))]
        if name == "gate0":
            return ops == ["P.before","V.before","P.return","V.return"] and any(
                l.startswith("V.before count=0 ready2=0 wait2=1 pend2=1") for l in lines)
        return ops == ["P.before","P.return","V.before","V.return"] and any(
            l.startswith("V.return count=1") for l in lines)
    if name in ("before", "after", "errors"):
        flags = "0 wait2=1 pend2=1" if name == "before" else "1 wait2=0 pend2=0"
        return (f"finite count=0 ready2={flags} rc=0x2000712" in lines and
                "invalid count=0 ready2=1 wait2=0 pend2=0 rc=0x2000702" in lines and
                "try count=0 ready2=1 wait2=0 pend2=0 rc=0x2000705" in lines)
    if name == "trace7":
        updates = re.findall(r"counter=(\d+)->(\d+)  owners=(\d+)", "\n".join(lines))
        return updates == [(str(i),str(i+1),"1") for i in range(6)]
    return True


def show(root, name, raw, compare=False):
    path = root / "artifacts" / (("after" if name == "errors" else name) + ".elf")
    if not path.is_file():
        raise SystemExit(f"Missing {path}. Build the test images first.")
    digest = hashlib.sha256(path.read_bytes()).hexdigest()
    if path.with_suffix(".elfinfo").read_text().splitlines()[0] != digest:
        raise SystemExit(f"ELF hash mismatch: {path}")
    if compare:
        for platform in ("Ubuntu", "openEuler"):
            manifest = root / platform / "sha256.txt"
            if not manifest.exists():
                raise SystemExit(f"Run run.py in both environments first. Missing {manifest}")
            if not any(row.split() == [digest, path.name] for row in manifest.read_text().splitlines()):
                raise SystemExit(f"{platform}: ELF hash mismatch for {path}")
        print(f"--- {path.name} | SHA256={digest[:12]}... ---", flush=True)
    else:
        print(f"--- QEMU | {path.name} ---", flush=True)
    end = "STOP inconsistent" if name == "before" else "IDLE"
    lines = boot(path).splitlines()
    problem = end not in lines or any("FAIL" in l or "failed:" in l for l in lines) or not check(name, lines)
    if name in ("lab6","lab7","trace7"):
        problem |= sum("PASS" in l for l in lines) != (3 if name == "lab6" else 4)
    if name == "errors":
        problem |= not all(any(l.startswith(k) for l in lines) for k in ("try ", "invalid "))
    if compare:
        saved = (root / "openEuler" / (name + "-1.log")).read_text().splitlines()
        if name == "rr5":
            problem |= not any(l.startswith("P1=") and " EL=" in l and " M=" in l for l in lines)
        problem |= summary(lines) != summary(saved) or any("FAIL" in l for l in saved)
        if not raw and not problem:
            lines = summary(lines)
    for line in lines:
        if not raw and not problem:
            if line == "exit" or (name == "errors" and not line.startswith(("try ", "invalid "))):
                continue
        print(line)
    if problem:
        raise SystemExit("Unexpected serial output, archive difference or timeout, see full output above.")
    if compare:
        print("openEuler archive: ELF hash and selected serial lines match")

if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("case", type=str.lower, choices=CASES)
    parser.add_argument("--raw",action="store_true",help="Keep exit lines and show all error-case output")
    parser.add_argument("--root", type=Path, default=Path("out"), help="Build directory")
    args = parser.parse_args()
    if args.case == "s18":
        osname = next(l.split("=",1)[1].strip('"') for l in Path("/etc/os-release").read_text().splitlines() if l.startswith("PRETTY_NAME="))
        print("Live: " + osname + " | Reference: openEuler saved logs")
        print(subprocess.check_output([QEMU[0],"--version"],text=True).splitlines()[0])
        print(" ".join(QEMU[:9]))
        print(" ".join(QEMU[9:]) + " -device loader,file=<ELF>,cpu-num=0")
    for case in CASES[args.case]:
        show(args.root.resolve(), case, args.raw, args.case == "s18")
