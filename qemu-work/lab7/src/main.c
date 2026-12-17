#include "cpu_config.h"
#include "os_cpu_armv8_external.h"
#include "prt_config.h"
#include "prt_gic_external.h"
#include "prt_sem.h"
#include "prt_task.h"
#include "prt_tick.h"
#include "prt_typedef.h"

#define BUFFER_CAPACITY 2U
#define ITEM_COUNT 6U
#define COUNTER_ROUNDS 3U

extern U32 PRT_Printf(const char *format, ...);
extern void PRT_UartInit(void);
extern void CoreTimerInit(void);
extern U32 OsHwiInit(void);
extern U32 OsActivate(void);
extern U32 OsTskInit(void);
extern U32 OsSemInit(void);

/* 空槽初始有两个，待消费的数据初始为零。 */
static SemHandle g_emptySlots;
static SemHandle g_filledSlots;
static SemHandle g_counterGuard;
static SemHandle g_arrival[2];

static U32 g_buffer[BUFFER_CAPACITY];
static volatile U32 g_produced;
static volatile U32 g_consumed;
static volatile bool g_producerWaiting;
static bool g_consumerSawFull;
static bool g_itemsInOrder = true;

static volatile U32 g_counter;
static volatile U32 g_counterOwners;
static volatile bool g_counterContended;
static volatile bool g_counterExclusive = true;
static volatile bool g_counterDone[2];

static volatile bool g_arrived[2];
static volatile bool g_passedRendezvous[2];
static volatile bool g_firstWaited;
static bool g_waitErrorsPassed;

static bool CheckStatus(U32 result, const char *operation)
{
    if (result == OS_OK) {
        return true;
    }
    PRT_Printf("lab7: %s failed: 0x%lx\n", operation, (unsigned long)result);
    return false;
}

static bool StartTask(TskEntryFunc entry, TskPrior priority, uintptr_t argument)
{
    struct TskInitParam init = {
        .taskEntry = entry,
        .taskPrio = priority,
        .stackSize = 4096U,
        .args = { argument },
    };
    TskHandle handle;
    return CheckStatus(PRT_TaskCreate(&handle, &init), "create task") &&
        CheckStatus(PRT_TaskResume(handle), "resume task");
}

static void Produce(uintptr_t arg0, uintptr_t arg1, uintptr_t arg2, uintptr_t arg3)
{
    (void)arg0;
    (void)arg1;
    (void)arg2;
    (void)arg3;
    /* 先验证空信号量的两种错误返回，再进入正常生产流程。 */
    g_waitErrorsPassed =
        PRT_SemPend(g_filledSlots, 0) == OS_ERRNO_SEM_UNAVAILABLE &&
        PRT_SemPend(g_filledSlots, 1U) == OS_ERRNO_SEM_FUNC_NOT_SUPPORT;

    for (U32 i = 0; i < ITEM_COUNT; ++i) {
        if (i == BUFFER_CAPACITY) {
            g_producerWaiting = true;
            PRT_Printf("lab7: producer waits on full buffer\n");
        }
        /* 先占一个空槽。写完数据后再通知消费者，避免读到未写入的槽位。 */
        if (!CheckStatus(PRT_SemPend(g_emptySlots, OS_WAIT_FOREVER), "pend empty slot")) {
            return;
        }
        g_buffer[i % BUFFER_CAPACITY] = i + 1U;
        ++g_produced;
        if (!CheckStatus(PRT_SemPost(g_filledSlots), "post filled slot")) {
            return;
        }
    }
}

static void Consume(uintptr_t arg0, uintptr_t arg1, uintptr_t arg2, uintptr_t arg3)
{
    (void)arg0;
    (void)arg1;
    (void)arg2;
    (void)arg3;
    /* 首次得到执行时检查队列是否已满，验证生产者因无空槽让出 CPU。 */
    g_consumerSawFull = g_producerWaiting && g_produced == BUFFER_CAPACITY;
    for (U32 i = 0; i < ITEM_COUNT; ++i) {
        if (!CheckStatus(PRT_SemPend(g_filledSlots, OS_WAIT_FOREVER), "pend filled slot")) {
            return;
        }
        U32 item = g_buffer[i % BUFFER_CAPACITY];
        if (item != i + 1U) {
            g_itemsInOrder = false;
        }
        ++g_consumed;
        /* 取出并检查数据后释放空槽，等待空槽的生产者可以继续。 */
        if (!CheckStatus(PRT_SemPost(g_emptySlots), "post empty slot")) {
            return;
        }
    }
}

static void CountWithGuard(uintptr_t worker, uintptr_t arg1, uintptr_t arg2, uintptr_t arg3)
{
    (void)arg1;
    (void)arg2;
    (void)arg3;
    for (U32 i = 0; i < COUNTER_ROUNDS; ++i) {
        if (g_counterOwners != 0U) {
            g_counterContended = true;
        }
        /* 初值为 1 的信号量保护计数器的读取、修改和写回。 */
        if (!CheckStatus(PRT_SemPend(g_counterGuard, OS_WAIT_FOREVER), "pend counter guard")) {
            return;
        }
        if (++g_counterOwners != 1U) {
            g_counterExclusive = false;
        }

        U32 previous = g_counter;
        U64 start = PRT_TickGetCount();
        while (PRT_TickGetCount() - start < OS_TSK_TIME_SLICE_TICKS + 2U) {
            /* 持有信号量超过一个时间片，让另一个任务有机会发起竞争。 */
        }
        g_counter = previous + 1U;
        --g_counterOwners;
        if (!CheckStatus(PRT_SemPost(g_counterGuard), "post counter guard")) {
            return;
        }
    }
    g_counterDone[worker] = true;
}

static void Rendezvous(uintptr_t worker, uintptr_t arg1, uintptr_t arg2, uintptr_t arg3)
{
    (void)arg1;
    (void)arg2;
    (void)arg3;
    U32 peer = 1U - (U32)worker;

    if (worker == 1U) {
        g_firstWaited = g_arrived[peer] && !g_passedRendezvous[peer];
    }
    /* 每个任务先发布自己的到达信号，再等待对方的到达信号。 */
    g_arrived[worker] = true;
    if (!CheckStatus(PRT_SemPost(g_arrival[worker]), "signal arrival")) {
        return;
    }
    if (!CheckStatus(PRT_SemPend(g_arrival[peer], OS_WAIT_FOREVER), "wait for peer")) {
        return;
    }
    g_passedRendezvous[worker] = g_arrived[peer];
}

static void CheckDemos(uintptr_t arg0, uintptr_t arg1, uintptr_t arg2, uintptr_t arg3)
{
    (void)arg0;
    (void)arg1;
    (void)arg2;
    (void)arg3;
    /* 除了最终数量，还检查队列阻塞、临界区竞争和会合顺序。 */
    bool bufferPassed = g_produced == ITEM_COUNT && g_consumed == ITEM_COUNT &&
        g_itemsInOrder && g_consumerSawFull;
    bool counterPassed = g_counter == 2U * COUNTER_ROUNDS && g_counterOwners == 0U &&
        g_counterDone[0] && g_counterDone[1] && g_counterContended && g_counterExclusive;
    bool rendezvousPassed = g_firstWaited && g_passedRendezvous[0] && g_passedRendezvous[1];

    PRT_Printf("lab7: bounded producer-consumer: %s (%lu/%lu)\n",
        bufferPassed ? "PASS" : "FAIL", (unsigned long)g_produced, (unsigned long)g_consumed);
    PRT_Printf("lab7: counter mutual exclusion: %s (counter=%lu)\n",
        counterPassed ? "PASS" : "FAIL", (unsigned long)g_counter);
    PRT_Printf("lab7: two-task rendezvous: %s\n", rendezvousPassed ? "PASS" : "FAIL");
    PRT_Printf("lab7: nonblocking and unsupported finite waits: %s\n",
        g_waitErrorsPassed ? "PASS" : "FAIL");
}

S32 main(void)
{
    PRT_HwiLock();
    PRT_UartInit();
    OsGicConfigRegister(OS_GIC_BASE_ADDR, OS_GICR_OFFSET, OS_GICR_STRIDE);
    if (!CheckStatus(OsHwiInit(), "initialize interrupts") ||
        !CheckStatus(OsTskInit(), "initialize tasks") ||
        !CheckStatus(OsSemInit(), "initialize semaphores") ||
        !CheckStatus(PRT_SemCreate(BUFFER_CAPACITY, &g_emptySlots), "create empty-slot semaphore") ||
        !CheckStatus(PRT_SemCreate(0, &g_filledSlots), "create filled-slot semaphore") ||
        !CheckStatus(PRT_SemCreate(1U, &g_counterGuard), "create counter guard") ||
        !CheckStatus(PRT_SemCreate(0, &g_arrival[0]), "create first arrival semaphore") ||
        !CheckStatus(PRT_SemCreate(0, &g_arrival[1]), "create second arrival semaphore")) {
        return OS_FAIL;
    }

    if (!StartTask(Produce, 20U, 0) || !StartTask(Consume, 25U, 0) ||
        !StartTask(CountWithGuard, 30U, 0) || !StartTask(CountWithGuard, 30U, 1U) ||
        !StartTask(Rendezvous, 40U, 0) || !StartTask(Rendezvous, 41U, 1U) ||
        !StartTask(CheckDemos, 60U, 0)) {
        return OS_FAIL;
    }

    PRT_Printf("lab7: semaphore synchronization demos\n");
    OsGicEnableInt(TEST_CLK_INT);
    CoreTimerInit();
    return (S32)OsActivate();
}
