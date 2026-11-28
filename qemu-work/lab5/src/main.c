#include "prt_typedef.h"
#include "prt_tick.h"
#include "prt_config.h"
#include "cpu_config.h"
#include "prt_gic_external.h"

extern U32 PRT_Printf(const char *format, ...);
extern void PRT_UartInit(void);
extern void CoreTimerInit(void);
extern U32 OsHwiInit(void);
extern U64 g_timerFrequency;

static inline U64 OsReadCntpct(void)
{
    U64 cnt;
    OS_EMBED_ASM("ISB\n" "MRS %0, CNTPCT_EL0" : "=r"(cnt) : : "memory");
    return cnt;
}

S32 main(void)
{
    // 初始化GIC
    OsGicConfigRegister((uintptr_t)OS_GIC_BASE_ADDR, (uintptr_t)OS_GICR_OFFSET, (uintptr_t)OS_GICR_STRIDE);
    OsHwiInit();

    // 使能 Non-secure EL1 物理定时器 PPI 中断 (INTID=30)
    OsGicEnableInt(TEST_CLK_INT);

    // 启用Timer并解除CPU IRQ屏蔽 (CoreTimerInit 内执行 MSR DAIFCLR, #2)
    CoreTimerInit();

    PRT_UartInit();

    PRT_Printf("            _       _ _____      _             _             _   _ _   _ _   _           \n");
    PRT_Printf("  _ __ ___ (_)_ __ (_) ____|   _| | ___ _ __  | |__  _   _  | | | | \\ | | | | | ___ _ __ \n");
    PRT_Printf(" | '_ ` _ \\| | '_ \\| |  _|| | | | |/ _ \\ '__| | '_ \\| | | | | |_| |  \\| | | | |/ _ \\ '__|\n");
    PRT_Printf(" | | | | | | | | | | | |__| |_| | |  __/ |    | |_) | |_| | |  _  | |\\  | |_| |  __/ |   \n");
    PRT_Printf(" |_| |_| |_|_|_| |_|_|_____\\__,_|_|\\___|_|    |_.__/ \\__, | |_| |_|_| \\_|\\___/ \\___|_|   \n");
    PRT_Printf("                                                     |___/                               \n");

    U64 cycle = g_timerFrequency / OS_TICK_PER_SECOND;
    // vsnprintf_s 未启用 RT_KPRINTF_USING_LONGLONG，在 AArch64 LP64 下 unsigned long 为 64 位，使用 %lu 输出 U64
    PRT_Printf("timer config: CNTFRQ_EL0=%lu Hz, OS_TICK_PER_SECOND=%u Hz, cycle=%lu\n",
               (unsigned long)g_timerFrequency, (U32)OS_TICK_PER_SECOND, (unsigned long)cycle);

    U64 prev_tick = 0;
    U32 monotonic_ok = 1;
    for (int i = 0; i < 10; i++)
    {
        PRT_Printf("get tickcount.\n\n");

        U64 tick = PRT_TickGetCount();
        U64 cntpct = OsReadCntpct();
        if (i > 0 && tick < prev_tick) {
            monotonic_ok = 0;
        }
        prev_tick = tick;
        PRT_Printf("[%d] current tick: %lu (cntpct=%lu)\n",
                   i, (unsigned long)tick, (unsigned long)cntpct);

        // 忙等待延时（不精确，仅消耗CPU时间观察Tick变化）
        int delay_time = 100000;
        while (delay_time > 0) {
            PRT_TickGetCount();  // 消耗时间，防止延时代码被编译器优化
            delay_time--;
        }
    }
    PRT_Printf("sample monotonic check: %s\n", monotonic_ok ? "PASS" : "FAIL");

    // 独立硬件时间基准(CNTPCT_EL0)受控计量窗口: 固定等待 500ms，期间不打印以避免串口输出干扰计时
    U64 target_cnt = g_timerFrequency / 2;
    U64 start_cnt = OsReadCntpct();
    U64 start_tick = PRT_TickGetCount();
    U64 end_cnt;
    do {
        end_cnt = OsReadCntpct();
    } while ((end_cnt - start_cnt) < target_cnt);
    U64 end_tick = PRT_TickGetCount();

    U64 delta_cnt = end_cnt - start_cnt;
    U64 delta_tick = end_tick - start_tick;
    U64 elapsed_us = (delta_cnt * 1000000ULL) / g_timerFrequency;
    U64 measured_hz_x10 = (delta_tick * g_timerFrequency * 10ULL) / delta_cnt;

    PRT_Printf("cntpct window: start_tick=%lu, end_tick=%lu, delta_tick=%lu\n",
               (unsigned long)start_tick, (unsigned long)end_tick, (unsigned long)delta_tick);
    PRT_Printf("cntpct window: delta_cnt=%lu, elapsed_us=%lu, measured_hz=%lu.%lu\n",
               (unsigned long)delta_cnt, (unsigned long)elapsed_us,
               (unsigned long)(measured_hz_x10 / 10ULL),
               (unsigned long)(measured_hz_x10 % 10ULL));

    while (1);
    return 0;
}
