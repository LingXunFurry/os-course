#include "prt_sem_external.h"

static SemHandle gate;
static struct TagTskCb *high;

static void snapshot(const char *event, U32 rc)
{
    struct TagSemCb *sem = GET_SEM(gate);
    struct TagTskCb *task;
    U32 inReady = 0, inWait = 0;
    LIST_FOR_EACH(task, &g_runQueue, struct TagTskCb, pendList) {
        if (task == high) inReady = 1;
    }
    LIST_FOR_EACH(task, &sem->semList, struct TagTskCb, pendList) {
        if (task == high) inWait = 1;
    }
    PRT_Printf("%s count=%u ready2=%u wait2=%u pend2=%u rc=0x%x\n", event,
        sem->semCount, inReady, inWait, (U32)TSK_STATUS_TST(high, OS_TSK_PEND), rc);
}

static void Take(uintptr_t a, uintptr_t b, uintptr_t c, uintptr_t d)
{
    high = RUNNING_TASK;
#if ERRORS
    snapshot("invalid", PRT_SemPend((SemHandle)g_maxSem, 0));
    snapshot("try", PRT_SemPend(gate, 0));
    snapshot("finite", PRT_SemPend(gate, 1));
    /* End after observing the old kernel's inconsistent state. */
    if (TSK_STATUS_TST(high, OS_TSK_PEND)) {
        PRT_Printf("STOP inconsistent\n");
        for (;;) __asm__ volatile("nop");
    }
#endif
    snapshot("P.before", 0);
    U32 result = PRT_SemPend(gate, OS_WAIT_FOREVER);
    snapshot("P.return", result);
}

static void Give(uintptr_t a, uintptr_t b, uintptr_t c, uintptr_t d)
{
    snapshot("V.before", 0);
    U32 result = PRT_SemPost(gate);
    snapshot("V.return", result);
}

S32 main(void)
{
    PRT_HwiLock();
    PRT_UartInit();
    OsGicConfigRegister(OS_GIC_BASE_ADDR, OS_GICR_OFFSET, OS_GICR_STRIDE);
    if (OsHwiInit() || OsTskInit() || OsSemInit() || PRT_SemCreate(INITIAL, &gate) ||
        !StartTask(Give, 35, 0) || !StartTask(Take, 30, 0)) return OS_FAIL;
    PRT_Printf("initial=%u errors=%u\n", INITIAL, ERRORS);
    OsGicEnableInt(TEST_CLK_INT);
    CoreTimerInit();
    return (S32)OsActivate();
}
