#include "cpu_config.h"
#include "os_cpu_armv8_external.h"
#include "prt_config.h"
#include "prt_gic_external.h"
#include "prt_task.h"
#include "prt_tick.h"
#include "prt_typedef.h"

/* 数值越小优先级越高。两个工作任务同级，验收任务的优先级更低。 */
#define WORKER_PRIORITY 30U
#define CHECK_PRIORITY  35U
#define SLICES_PER_WORKER 3U
#define TRACE_LENGTH (2U * SLICES_PER_WORKER)

extern U32 PRT_Printf(const char *format, ...);
extern void PRT_UartInit(void);
extern void CoreTimerInit(void);
extern U32 OsHwiInit(void);
extern U32 OsActivate(void);
extern U32 OsTskInit(void);
extern U64 g_uniTicks;

struct RunEvent {
    U32 worker;
    U64 tick;
};

static struct RunEvent g_trace[TRACE_LENGTH];
static U32 g_traceCount;
static volatile bool g_workerFinished[2];
static volatile bool g_vectorPassed[2];

static U32 StartTask(TskEntryFunc entry, TskPrior priority, uintptr_t argument)
{
    struct TskInitParam init = {
        .taskEntry = entry,
        .taskPrio = priority,
        .stackSize = 4096U,
        .args = { argument },
    };
    TskHandle handle;
    U32 result = PRT_TaskCreate(&handle, &init);
    return result == OS_OK ? PRT_TaskResume(handle) : result;
}

static void RecordRun(U32 worker)
{
    /* 在关中断期间记录任务编号和 Tick，避免一次记录被切换打断。 */
    uintptr_t state = PRT_HwiLock();
    g_trace[g_traceCount].worker = worker;
    g_trace[g_traceCount].tick = PRT_TickGetCount();
    ++g_traceCount;
    PRT_HwiRestore(state);
}

/* 两个任务在同一 SIMD 寄存器写不同值，忙等期间由 Tick 触发切换。 */
static bool RunBusySlice(U64 signature)
{
    U64 start = PRT_TickGetCount();
    U64 elapsed;
    U64 observed;
    OS_EMBED_ASM(
        "dup v0.2d, %x[signature]\n"
        "1: ldr %x[elapsed], [%x[ticks]]\n"
        "sub %x[elapsed], %x[elapsed], %x[start]\n"
        "cmp %x[elapsed], %x[slice]\n"
        "b.lo 1b\n"
        "umov %x[observed], v0.d[1]\n"
        : [elapsed] "=&r"(elapsed), [observed] "=r"(observed)
        : [signature] "r"(signature), [ticks] "r"(&g_uniTicks),
          [start] "r"(start), [slice] "r"((U64)OS_TSK_TIME_SLICE_TICKS)
        : "v0", "cc", "memory");
    return observed == signature;
}

static void Worker(uintptr_t worker, uintptr_t arg1, uintptr_t arg2, uintptr_t arg3)
{
    (void)arg1;
    (void)arg2;
    (void)arg3;
    bool vectorPassed = true;
    for (U32 slice = 0; slice < SLICES_PER_WORKER; ++slice) {
        RecordRun((U32)worker);
        if (!RunBusySlice(0x4c61623600000000ULL + worker)) {
            vectorPassed = false;
        }
    }
    g_vectorPassed[worker - 1U] = vectorPassed;
    g_workerFinished[worker - 1U] = true;
}

static void CheckSchedule(uintptr_t arg0, uintptr_t arg1, uintptr_t arg2, uintptr_t arg3)
{
    (void)arg0;
    (void)arg1;
    (void)arg2;
    (void)arg3;
    /* 验收任务统一打印已记录的轨迹，逐项检查轮转、优先级和现场恢复。 */
    bool priorityPassed = g_workerFinished[0] && g_workerFinished[1];
    bool orderPassed = g_traceCount == TRACE_LENGTH;
    for (U32 i = 0; i < g_traceCount; ++i) {
        PRT_Printf("lab6: worker=%lu tick=%lu\n",
            (unsigned long)g_trace[i].worker, (unsigned long)g_trace[i].tick);
        if (g_trace[i].worker != 1U + i % 2U ||
            (i > 0 && g_trace[i].tick <= g_trace[i - 1U].tick)) {
            orderPassed = false;
        }
    }
    PRT_Printf("lab6: round robin: %s\n", orderPassed ? "PASS" : "FAIL");
    PRT_Printf("lab6: lower priority starts after both workers: %s\n", priorityPassed ? "PASS" : "FAIL");
    PRT_Printf("lab6: SIMD context across switches: %s\n",
        (g_vectorPassed[0] && g_vectorPassed[1]) ? "PASS" : "FAIL");
}

S32 main(void)
{
    PRT_HwiLock();
    PRT_UartInit();
    OsGicConfigRegister(OS_GIC_BASE_ADDR, OS_GICR_OFFSET, OS_GICR_STRIDE);
    if (OsHwiInit() != OS_OK || OsTskInit() != OS_OK ||
        StartTask(Worker, WORKER_PRIORITY, 1U) != OS_OK ||
        StartTask(Worker, WORKER_PRIORITY, 2U) != OS_OK ||
        StartTask(CheckSchedule, CHECK_PRIORITY, 0U) != OS_OK) {
        PRT_Printf("lab6: initialization failed\n");
        return OS_FAIL;
    }

    PRT_Printf("lab6: time slice=%lu ticks, workers=%lu, verifier=%lu\n",
        (unsigned long)OS_TSK_TIME_SLICE_TICKS, (unsigned long)WORKER_PRIORITY,
        (unsigned long)CHECK_PRIORITY);
    OsGicEnableInt(TEST_CLK_INT);
    CoreTimerInit();
    return (S32)OsActivate();
}
