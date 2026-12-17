#include "prt_task_external.h"
static void Worker(uintptr_t id, uintptr_t b, uintptr_t c, uintptr_t d)
{
    PRT_Printf("T%u run  priority=%u\n", (U32)id, (U32)RUNNING_TASK->priority);
    U64 start = PRT_TickGetCount();
    while (PRT_TickGetCount() - start < 8) __asm__ volatile("nop");
}

static U32 Launch(U32 id, U32 priority)
{
    struct TskInitParam param = {
        .taskEntry = Worker, .taskPrio = priority, .stackSize = 4096, .args = {id}
    };
    TskHandle handle;
    if (PRT_TaskCreate(&handle, &param)) return OS_FAIL;
    struct TagTskCb *task = GET_TCB_HANDLE(handle);
    U32 suspended = TSK_STATUS_TST(task, OS_TSK_SUSPEND);
    if (PRT_TaskResume(handle)) return OS_FAIL;
    PRT_Printf("T%u create.suspended=%u resume.ready=%u\n", id, suspended,
        (U32)TSK_STATUS_TST(task, OS_TSK_READY));
    return OS_OK;
}
