/* Tick中断时间间隔，tick处理时间不能超过1/OS_TICK_PER_SECOND(s) */
#ifndef OS_TICK_PER_SECOND
#define OS_TICK_PER_SECOND                              1000
#endif

#define OS_TSK_TIME_SLICE_TICKS  5U

#define OS_TSK_PRIORITY_LOWEST 63
