#include "prt_task_external.h"

/* One interval ends at each timer IRQ, before the next dispatch decision. */
static volatile U32 samples;
static volatile U32 owners[120];
static volatile U64 elapsed[3], first[3], epoch, previous;
static volatile U32 switches;
extern U64 g_timerFrequency;

static U64 counter(void)
{
    U64 value;
    __asm__ volatile("isb\nmrs %0, cntpct_el0" : "=r"(value) :: "memory");
    return value;
}

void SampleTick(void)
{
    if (epoch == 0 || samples >= 120) return;
    U32 id = RUNNING_TASK->args[0];
    if (id != 1 && id != 2) return;
    U64 now = counter();
    if (samples && owners[samples - 1] != id) ++switches;
    owners[samples] = id;
    elapsed[id] += now - previous;
    previous = now;
    ++samples;
}

static void Busy(uintptr_t id, uintptr_t b, uintptr_t c, uintptr_t d)
{
    uintptr_t state = PRT_HwiLock();
    U64 now = counter();
    if (!epoch) epoch = previous = now;
    first[id] = now - epoch;
    PRT_HwiRestore(state);
    while (samples < 120) __asm__ volatile("nop" ::: "memory");
}

static void Report(uintptr_t a, uintptr_t b, uintptr_t c, uintptr_t d)
{
    char trace[121];
    for (U32 i = 0; i < samples; ++i) trace[i] = '0' + owners[i];
    trace[samples] = 0;
    PRT_Printf("owners=%s\n", trace);
    PRT_Printf("freq=%lu ticks=%u switches=%u cycles1=%lu cycles2=%lu first1=%lu first2=%lu\n",
        (unsigned long)g_timerFrequency, samples, switches, (unsigned long)elapsed[1],
        (unsigned long)elapsed[2], (unsigned long)first[1], (unsigned long)first[2]);
}

S32 main(void)
{
    PRT_HwiLock();
    PRT_UartInit();
    OsGicConfigRegister(OS_GIC_BASE_ADDR, OS_GICR_OFFSET, OS_GICR_STRIDE);
    if (OsHwiInit() || OsTskInit() || StartTask(Busy, P1, 1) ||
        StartTask(Busy, P2, 2) || StartTask(Report, 45, 0)) return OS_FAIL;
    U64 level, control;
    __asm__ volatile("mrs %0, CurrentEL" : "=r"(level));
    __asm__ volatile("mrs %0, SCTLR_EL1" : "=r"(control));
    PRT_Printf("P1=%u P2=%u slice=%u EL=%u M=%u\n", P1, P2, QUANTUM,
        (U32)(level >> 2), (U32)(control & 1));
    OsGicEnableInt(TEST_CLK_INT);
    CoreTimerInit();
    return (S32)OsActivate();
}
