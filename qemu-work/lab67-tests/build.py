"""Build inside the course container: python3 build.py NEW_DIRECTORY."""
from pathlib import Path
import hashlib
import shutil
import subprocess
import sys
from trace7 import instrument

here = Path(__file__).resolve().parent
if len(sys.argv) != 2:
    raise SystemExit("Usage: python3 build.py NEW_DIRECTORY")
repo = here.parents[1]
work = Path(sys.argv[1]).resolve()
work.mkdir(parents=True, exist_ok=False)
out = work / "artifacts"
out.mkdir()
tools = Path("/opt/buildtools/gcc-arm-10.3-2021.07-x86_64-aarch64-none-elf/bin")


def change(file, old, new):
    text = file.read_text()
    if text.count(old) != 1:
        raise ValueError((file, old))
    file.write_text(text.replace(old, new))


def prepare(name, lab, board=False):
    source = repo if board else repo / "qemu-work"
    return Path(shutil.copytree(source / lab / "src", work / name / "src"))


def build(src):
    case = src.parent.name
    print(case, flush=True)
    dest = src.parent / "build"
    with (out / (case + ".build")).open("w") as log:
        for cmd in [["cmake", "-S", src, "-B", dest], ["cmake", "--build", dest, "-j", "3"]]:
            subprocess.run(cmd, stdout=log, stderr=subprocess.STDOUT, check=True)
    elf = out / (case + ".elf")
    shutil.copyfile(dest / "miniEuler.elf", elf)
    with (out / (case + ".elfinfo")).open("w") as log:
        log.write(hashlib.sha256(elf.read_bytes()).hexdigest() + "\n")
        log.flush()
        subprocess.run([tools / "aarch64-none-elf-readelf", "-h", "-l", elf], stdout=log, check=True)


def scheduling(name, p1, p2, quantum):
    src = prepare(name, "lab6")
    main = src / "main.c"
    prefix = main.read_text().split("static void RecordRun")[0]
    settings = f"#define P1 {p1}\n#define P2 {p2}\n#define QUANTUM {quantum}\n"
    main.write_text(prefix + settings + (here / "probe6.c").read_text())
    tick = src / "kernel/tick/prt_tick.c"
    change(tick, "    OsTskTimeSlice();",
           "    extern void SampleTick(void);\n    SampleTick();" +
           ("\n    OsTskTimeSlice();" if quantum else ""))
    if quantum:
        change(src / "include/prt_config.h", "OS_TSK_TIME_SLICE_TICKS  5U",
               f"OS_TSK_TIME_SLICE_TICKS  {quantum}U")
    build(src)


def semaphore(name, initial, errors, old):
    src = prepare(name, "lab7")
    main = src / "main.c"
    prefix = main.read_text().split("static void Produce")[0]
    settings = f"#define INITIAL {initial}\n#define ERRORS {errors}\n"
    main.write_text(prefix + settings + (here / "probe7.c").read_text())
    if old:
        sem = Path("kernel/sem/prt_sem.c")
        shutil.copyfile(repo / "lab7/src" / sem, src / sem)
    build(src)


def lifecycle(p1, p2):
    src = prepare(f"life-{p1}-{p2}", "lab6")
    path = src / "main.c"
    template = path.read_text()
    main = template[:template.index("static U32 StartTask")]
    main += "\n" + (here / "lifecycle.c").read_text()
    main += template[template.index("S32 main(void)"):template.index("        StartTask(Worker,")]
    main += f"        Launch(1, {p1}) || Launch(2, {p2})) return OS_FAIL;\n"
    main += template[template.index("    OsGicEnableInt(TEST_CLK_INT);"):]
    path.write_text(main)
    task = src / "kernel/task/prt_task.c"
    change(task, 'PRT_Printf("exit\\n");',
        'PRT_Printf("T%u exit ready=%u\\n", (U32)tsk->args[0], (U32)TSK_STATUS_TST(tsk, OS_TSK_READY));')
    build(src)


def trace7():
    src = prepare("trace7", "lab7")
    shutil.copyfile(here / "trace7.h", src / "trace7.h")
    instrument(src / "main.c")
    build(src)


lifecycle(30, 35)
lifecycle(35, 30)
trace7()
for lab in ["lab6", "lab7"]:
    build(prepare(lab, lab))
for args in [("p30-35", 30, 35, 5), ("p35-30", 35, 30, 5),
             ("no-rr", 30, 30, 0), ("rr2", 30, 30, 2),
             ("rr5", 30, 30, 5), ("rr10", 30, 30, 10)]:
    scheduling(*args)
for args in [("gate0", 0, 0, False), ("gate1", 1, 0, False),
             ("before", 0, 1, True), ("after", 0, 1, False)]:
    semaphore(*args)
for lab in ["lab6", "lab7"]:
    build(prepare("board-" + lab, lab, True))
