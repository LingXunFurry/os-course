"""Run under Linux. Supply the artifact directory and a fresh result directory."""
import csv
import hashlib
from pathlib import Path
import re
import subprocess
import sys
from qemu import boot, command

if not __debug__:
    raise SystemExit("Run without -O so all checks are enabled.")
artifacts, logs = (Path(p).resolve() for p in sys.argv[1:])
logs.mkdir(exist_ok=False)
version = subprocess.check_output([command[0], "--version"], text=True)
(logs / "version.txt").write_text(version + Path("/etc/os-release").read_text())


with (logs / "stats.csv").open("w", newline="") as stream:
    table = csv.writer(stream)
    table.writerow("case run ticks1 ticks2 switches ms1 ms2 first1_ms first2_ms jain".split())
    cases = ["lab6", "lab7", "p30-35", "p35-30", "no-rr", "rr2", "rr5", "rr10",
             "gate0", "gate1", "before", "after"]
    for case in cases:
        elf = artifacts / (case + ".elf")
        digest = hashlib.sha256(elf.read_bytes()).hexdigest()
        if digest != elf.with_suffix(".elfinfo").read_text().splitlines()[0]:
            raise ValueError(case + " SHA-256 mismatch")
        with (logs / "sha256.txt").open("a") as manifest:
            manifest.write(digest + "  " + elf.name + "\n")
        repeats = 5 if case in cases[2:8] else 1
        for i in range(1, repeats + 1):
            data = boot(elf, logs / f"{case}-{i}.log")
            if i == 1:
                print(case, data.strip(), flush=True)
            if case == "before":
                assert "STOP inconsistent" in data and "wait2=1 pend2=1" in data
            else:
                assert "IDLE" in data and "FAIL" not in data, data
            if case in ("lab6", "lab7"):
                assert data.count("PASS") == (3 if case == "lab6" else 4)
            if repeats == 1:
                continue
            fields = dict(re.findall(r"(\w+)=(\d+)", data))
            owners = fields["owners"]
            assert len(owners) == 120 and set(owners) <= {"1", "2"}
            assert sum(a != b for a, b in zip(owners, owners[1:])) == int(fields["switches"])
            a, b, t1, t2 = [1000 * int(fields[k]) / int(fields["freq"])
                            for k in ("cycles1", "cycles2", "first1", "first2")]
            j = (a+b)**2 / (2*(a*a+b*b))
            table.writerow([case, i, owners.count("1"), owners.count("2"), fields["switches"],
                            *[round(v, 6) for v in (a, b, t1, t2, j)]])
