#include "prt_typedef.h"
#include "prt_shell.h"
#include "os_attr_armv8_external.h"
#include "prt_task.h"
#include "prt_sem.h"
#include "pl011.h"

extern SemHandle sem_uart_rx;
extern U32 UartPrintf(const char *format, ...);
extern void OsDisplayTasksInfo(void);
extern void OsDisplayCurTick(void);

static U32 ShellStrEq(const char *a, const char *b)
{
    while (*a != '\0' && *b != '\0') {
        if (*a != *b) {
            return 0U;
        }
        a++;
        b++;
    }
    return (*a == '\0' && *b == '\0') ? 1U : 0U;
}

static void ShellPrintMmuStatus(void)
{
    U64 sctlr = 0;
    U64 ttbr0 = 0;
    U64 tcr = 0;
    OS_EMBED_ASM("mrs %0, sctlr_el1" : "=r"(sctlr));
    OS_EMBED_ASM("mrs %0, ttbr0_el1" : "=r"(ttbr0));
    OS_EMBED_ASM("mrs %0, tcr_el1"   : "=r"(tcr));
    UartPrintf("\nMMU SCTLR_EL1=0x%08lx (M=%u, C=%u, I=%u) TTBR0=0x%08lx TCR=0x%016lx",
               (unsigned long)sctlr,
               (unsigned int)((sctlr >> 0) & 1ULL),
               (unsigned int)((sctlr >> 2) & 1ULL),
               (unsigned int)((sctlr >> 12) & 1ULL),
               (unsigned long)ttbr0,
               (unsigned long)tcr);
}

static void ShellExecuteCmd(const char *cmd, U32 idx, U32 lineOverflow)
{
    if (lineOverflow != 0U) {
        UartPrintf("\nCommand too long (max %u chars), ignored.", (unsigned int)(SHELL_SHOW_MAX_LEN - 1U));
        return;
    }
    if (idx == 0U) {
        return;
    }
    if (ShellStrEq(cmd, "top") != 0U) {
        OsDisplayTasksInfo();
    } else if (ShellStrEq(cmd, "tick") != 0U) {
        OsDisplayCurTick();
    } else if (ShellStrEq(cmd, "help") != 0U) {
        UartPrintf("\nBaseline commands: top, tick\nExtended commands: help, rxstat, mmu");
    } else if (ShellStrEq(cmd, "rxstat") != 0U) {
        UartPrintf("\nUART RX ring overflow: %u", (unsigned int)OsUartGetRxOverflowCount());
    } else if (ShellStrEq(cmd, "mmu") != 0U) {
        ShellPrintMmuStatus();
    } else {
        UartPrintf("\nUnknown command: %s", cmd);
    }
}

OS_SEC_TEXT void ShellTask(uintptr_t param1, uintptr_t param2, uintptr_t param3, uintptr_t param4)
{
    U32 ret;
    char ch;
    char cmd[SHELL_SHOW_MAX_LEN];
    U32 idx;
    U32 lineOverflow;
    U32 lastWasCr = 0U;
    U32 escState = 0U;
    ShellCB *shellCB = (ShellCB *)param1;

    (void)param2;
    (void)param3;
    (void)param4;

    while (1) {
        UartPrintf("\nminiEuler # ");
        idx = 0U;
        lineOverflow = 0U;
        escState = 0U;
        for (int i = 0; i < SHELL_SHOW_MAX_LEN; i++) {
            cmd[i] = '\0';
        }

        while (1) {
            ret = PRT_SemPend(sem_uart_rx, OS_WAIT_FOREVER);
            if (ret != OS_OK) {
                continue;
            }
            ch = shellCB->shellBuf[shellCB->shellBufReadOffset];
            shellCB->shellBufReadOffset++;
            if (shellCB->shellBufReadOffset == SHELL_SHOW_MAX_LEN) {
                shellCB->shellBufReadOffset = 0U;
            }

            /* 过滤终端方向键等 ANSI ESC/CSI 控制序列 (\x1b[...) */
            if ((unsigned char)ch == 0x1BU) {
                escState = 1U;
                lastWasCr = 0U;
                continue;
            }
            if (escState == 1U) {
                if (ch == '[' || ch == 'O') {
                    escState = 2U;
                } else {
                    escState = 0U;
                }
                continue;
            }
            if (escState == 2U) {
                if ((unsigned char)ch >= 0x40U && (unsigned char)ch <= 0x7EU) {
                    escState = 0U;
                }
                continue;
            }

            if (ch == '\r') {
                lastWasCr = 1U;
                cmd[idx] = '\0';
                ShellExecuteCmd(cmd, idx, lineOverflow);
                break;
            }
            if (ch == '\n') {
                if (lastWasCr != 0U) {
                    lastWasCr = 0U;
                    continue;
                }
                cmd[idx] = '\0';
                ShellExecuteCmd(cmd, idx, lineOverflow);
                break;
            }
            lastWasCr = 0U;

            if (ch == '\b' || (unsigned char)ch == 0x7FU) {
                if (idx > 0U && lineOverflow == 0U) {
                    idx--;
                    cmd[idx] = '\0';
                    UartPrintf("\b \b");
                }
                continue;
            }

            if ((unsigned char)ch >= 0x20U && (unsigned char)ch < 0x7FU) {
                if (idx < (SHELL_SHOW_MAX_LEN - 1U)) {
                    cmd[idx] = ch;
                    idx++;
                    UartPrintf("%c", ch);
                } else {
                    lineOverflow = 1U;
                }
            }
        }
    }
}

OS_SEC_TEXT U32 ShellTaskInit(ShellCB *shellCB)
{
    U32 ret = 0;
    struct TskInitParam param = {0};

    param.taskEntry = (TskEntryFunc)ShellTask;
    param.taskPrio = 9;
    param.stackSize = 0x1000; //固定4096，参见prt_task_init.c的OsMemAllocAlign
    param.args[0] = (uintptr_t)shellCB;

    TskHandle tskHandle1;
    ret = PRT_TaskCreate(&tskHandle1, &param);
    if (ret) {
        return ret;
    }

    ret = PRT_TaskResume(tskHandle1);
    if (ret) {
        return ret;
    }

    return OS_OK;
}