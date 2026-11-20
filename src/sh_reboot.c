/* When to reset the device, once 'reboot' or 'shutdown' asked for one.

   The poll loop owns this clock: it asks what state the schedule is in, tells everyone
   once when the reset comes close, starts closing sessions when the deadline arrives, and
   issues the reset when the sessions are gone or the flush grace has run out. Nothing here
   touches libssh, sockets or scePower, which is what lets a host test sweep it. */
#include "sh_reboot.h"

static void forget(sh_reboot_t *r)
{
    r->pending = 0;
    r->closing = 0;
    r->warned = 0;
    r->deadline_us = 0;
    r->close_us = 0;
}

void sh_reboot_init(sh_reboot_t *r)
{
    forget(r);
}

int sh_reboot_arm(sh_reboot_t *r, unsigned long long now_us, long delay_s)
{
    if (r->pending) {
        return -1; /* one reset at a time; a second ask changes nothing */
    }
    r->pending = 1;
    r->closing = 0;
    r->warned = 0;
    r->close_us = 0;
    r->deadline_us = now_us + (unsigned long long)delay_s * 1000000ULL;
    return 0;
}

int sh_reboot_cancel(sh_reboot_t *r)
{
    if (!r->pending) {
        return -1;
    }
    if (r->closing) {
        return -2; /* the sessions are already being closed out */
    }
    forget(r);
    return 0;
}

void sh_reboot_clear(sh_reboot_t *r)
{
    forget(r);
}

sh_reboot_state_t sh_reboot_state(const sh_reboot_t *r, unsigned long long now_us)
{
    if (!r->pending) {
        return SH_REBOOT_IDLE;
    }
    if (r->closing || now_us >= r->deadline_us) {
        return SH_REBOOT_CLOSING;
    }
    if (now_us + SH_REBOOT_WARN_BEFORE_US >= r->deadline_us) {
        return SH_REBOOT_WARN;
    }
    return SH_REBOOT_WAITING;
}

long sh_reboot_remaining(const sh_reboot_t *r, unsigned long long now_us)
{
    unsigned long long left;

    if (!r->pending || r->closing || now_us >= r->deadline_us) {
        return 0;
    }
    left = r->deadline_us - now_us;
    return (long)((left + 999999ULL) / 1000000ULL); /* a part-second left still counts as a second */
}

int sh_reboot_take_warn(sh_reboot_t *r, unsigned long long now_us)
{
    if (r->warned || sh_reboot_state(r, now_us) != SH_REBOOT_WARN) {
        return 0;
    }
    r->warned = 1;
    return 1;
}

int sh_reboot_begin_close(sh_reboot_t *r, unsigned long long now_us)
{
    if (!r->pending || r->closing) {
        return -1; /* the broadcast and the exit-status sequence run once */
    }
    r->closing = 1;
    r->close_us = now_us;
    return 0;
}

int sh_reboot_fire_due(const sh_reboot_t *r, unsigned long long now_us, int sessions_left)
{
    if (!r->pending || !r->closing) {
        return 0;
    }
    if (sessions_left <= 0) {
        return 1; /* everyone flushed: the reset is the only thing left to do */
    }
    return now_us >= r->close_us + SH_REBOOT_FLUSH_US; /* a client that never answers its close */
}
