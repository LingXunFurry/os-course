/* Capture at the event, print in CheckDemos after the six tasks have stopped.
 * Producer/consumer are ordered by priority and the slot semaphores.
 * Only the guard owner appends a counter update. The two rendezvous tasks
 * have distinct priorities and only switch at the semaphore boundaries. */
static U32 tryRc, finiteRc;
static bool finiteTried;
static struct SlotOp { const char *op; U32 item, used; } slots[2 * ITEM_COUNT];
static U32 nSlots;
static struct Update { U32 id, from, to, owners, start, end; } updates[2 * COUNTER_ROUNDS];
static U32 nUpdates;
static struct Meeting { U32 id; const char *op; U32 peerArrived; } meeting[6];
static U32 nMeeting;

static void RecordSlot(const char *op, U32 item)
{
    if (nSlots < 2 * ITEM_COUNT)
        slots[nSlots++] = (struct SlotOp){op, item, g_produced - g_consumed};
}

static void RecordMeeting(U32 id, const char *op)
{
    if (nMeeting < 6)
        meeting[nMeeting++] = (struct Meeting){id, op, g_arrived[1U - id]};
}

static void ShowTrace(void)
{
    PRT_Printf("[1] Empty semaphore: timeout=0 rc=0x%x", tryRc);
    if (finiteTried) PRT_Printf("  timeout=1 rc=0x%x", finiteRc);
    PRT_Printf("\n[2] FIFO capacity=%u: operation(item) -> used slots\n", BUFFER_CAPACITY);
    for (U32 i = 0; i < nSlots; ++i) {
        PRT_Printf("%s(%u)->%u%s", slots[i].op, slots[i].item, slots[i].used,
            ((i+1U)%4U == 0 || i+1U == nSlots) ? "\n" : "   ");
    }
    PRT_Printf("consumer saw full=%u   produced=%u   consumed=%u\n",
        (U32)g_consumerSawFull, g_produced, g_consumed);
    PRT_Printf("[3] Counter: contention=%u\n", (U32)g_counterContended);
    for (U32 i = 0; i < nUpdates; ++i) {
        struct Update *u = &updates[i];
        PRT_Printf("T%u  tick=%u..%u  counter=%u->%u  owners=%u\n",
            u->id, u->start, u->end, u->from, u->to, u->owners);
    }
    PRT_Printf("[4] Rendezvous: first waited=%u\n", (U32)g_firstWaited);
    for (U32 i = 0; i < nMeeting; ++i) {
        struct Meeting *m = &meeting[i];
        PRT_Printf("T%u %s  peer_arrived=%u\n", m->id, m->op, m->peerArrived);
    }
}
