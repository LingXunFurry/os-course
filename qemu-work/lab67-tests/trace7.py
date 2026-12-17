"""Add optional observation points to a private copy of Lab 7."""


def instrument(path):
    t = path.read_text(encoding='utf8')

    def replace(a, b):
        nonlocal t
        if t.count(a) != 1:
            raise ValueError('Ambiguous trace point: ' + a)
        t=t.replace(a,b)

    replace('static bool g_waitErrorsPassed;', r'''static bool g_waitErrorsPassed;

#include "trace7.h"''')
    replace('''    g_waitErrorsPassed =
        PRT_SemPend(g_filledSlots, 0) == OS_ERRNO_SEM_UNAVAILABLE &&
        PRT_SemPend(g_filledSlots, 1U) == OS_ERRNO_SEM_FUNC_NOT_SUPPORT;''','''    tryRc = PRT_SemPend(g_filledSlots, 0);
    finiteTried = (tryRc == OS_ERRNO_SEM_UNAVAILABLE);
    if (finiteTried) finiteRc = PRT_SemPend(g_filledSlots, 1U);
    g_waitErrorsPassed = finiteTried && finiteRc == OS_ERRNO_SEM_FUNC_NOT_SUPPORT;''')
    replace('        ++g_produced;', '''        ++g_produced;
        RecordSlot("put", g_buffer[i % BUFFER_CAPACITY]);''')
    replace('        ++g_consumed;', '''        ++g_consumed;
        RecordSlot("get", item);''')
    replace('        --g_counterOwners;', '''        if (nUpdates < 2 * COUNTER_ROUNDS)
            updates[nUpdates++] = (struct Update){(U32)worker, previous, g_counter,
                g_counterOwners, (U32)start, (U32)PRT_TickGetCount()};
        --g_counterOwners;''')
    replace('    g_arrived[worker] = true;', '''    g_arrived[worker] = true;
    RecordMeeting((U32)worker, "arrive ");''')
    replace('    if (!CheckStatus(PRT_SemPend(g_arrival[peer]', '''    RecordMeeting((U32)worker, "P.begin");
    if (!CheckStatus(PRT_SemPend(g_arrival[peer]''')
    replace('    g_passedRendezvous[worker] = g_arrived[peer];','''    g_passedRendezvous[worker] = g_arrived[peer];
    RecordMeeting((U32)worker, "P.done ");''')
    replace('    PRT_Printf("lab7: bounded producer-consumer:', '''    ShowTrace();
    PRT_Printf("lab7: bounded producer-consumer:''')
    path.write_text(t,encoding='utf8')
