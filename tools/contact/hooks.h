/* Host-only event counters for tools/contact/check.h. Included by
 * port/game.c before schedule.h when SF_CONTACT_CHECK is defined. Counts
 * every interrupt entry and host yield without changing either. */
static unsigned sf_ct_events;
#define SF_CONTACT_PROBE_IRQ(vector, begin) ((void)(vector), (void)((begin) && ++sf_ct_events))

static void sf_ct_suspend(void *context)
{
    ++sf_ct_events;
    suspend(context);
}
#define suspend sf_ct_suspend
