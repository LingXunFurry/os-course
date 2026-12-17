"""Check the two saved runs and print the medians used in the report."""
import csv
import hashlib
import itertools
from pathlib import Path
from statistics import median

import sys

if not __debug__:
    raise SystemExit("Run without -O so all checks are enabled.")
root = Path(sys.argv[1]).resolve()
systems = [root / "openEuler", root / "Ubuntu"]
for system in systems:
    print(system.name)
    for line in (system / "sha256.txt").read_text().splitlines():
        digest, name = line.split()
        assert hashlib.sha256((root / "artifacts" / name).read_bytes()).hexdigest() == digest
    with (system / "stats.csv").open() as stream:
        rows = list(csv.DictReader(stream))
    assert len(rows) == 30
    for case in ["p30-35", "p35-30", "no-rr", "rr2", "rr5", "rr10"]:
        group = [r for r in rows if r["case"] == case]
        assert len(group) == 5
        for r in group:
            lines = (system / (case + "-" + r["run"] + ".log")).read_text().splitlines()
            trace = next(s.split("=")[1] for s in lines if s.startswith("owners="))
            assert len(trace) == 120
            assert trace.count("1") == int(r["ticks1"])
            assert trace.count("2") == int(r["ticks2"])
            assert sum(1 for _ in itertools.groupby(trace)) - 1 == int(r["switches"])
            assert "IDLE" in lines
        print(case, "switches", [r["switches"] for r in group],
              {k: median(float(r[k]) for r in group) for k in
               ("ticks1", "ticks2", "ms1", "ms2", "first2_ms", "jain")})
    for case in ["lab6", "lab7", "gate0", "gate1", "before", "after"]:
        data = (system / (case + "-1.log")).read_bytes().replace(b"\r", b"")
        if case == "before":
            assert b"finite count=0 ready2=0 wait2=1 pend2=1 rc=0x2000712" in data
            assert b"STOP inconsistent" in data
        elif case == "after":
            assert b"finite count=0 ready2=1 wait2=0 pend2=0 rc=0x2000712" in data
            assert b"IDLE" in data
        elif case == "gate0":
            assert data.index(b"V.before") < data.index(b"P.return") < data.index(b"V.return")
        elif case == "gate1":
            assert data.index(b"P.return") < data.index(b"V.before")
            assert b"V.return count=1" in data
        else:
            assert data.count(b"PASS") == (3 if case == "lab6" else 4)
for case in ["lab6", "lab7", "gate0", "gate1", "before", "after"]:
    left, right = [(s / (case + "-1.log")).read_bytes().replace(b"\r", b"").strip()
                   for s in systems]
    def relevant(log):
        return [l for l in log.splitlines() if l.startswith(
            (b"lab", b"P.", b"V.", b"initial=", b"invalid ", b"try ", b"finite ", b"IDLE", b"STOP"))]
    # The first recorded tick can differ between boots.
    import re
    def normalized(log):
        return [re.sub(rb"tick=[0-9]+", b"tick=*", s) for s in relevant(log)]
    assert normalized(left) == normalized(right), case
print("All saved checks passed.")
