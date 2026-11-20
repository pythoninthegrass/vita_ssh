/* When to reset the device after 'reboot' or 'shutdown' asked for one: no I/O and no Vita APIs. */
#ifndef SH_REBOOT_H
#define SH_REBOOT_H

/* How far ahead of the reset every session is told it is coming, and how long the
 * poll loop waits for sessions to flush their output once the reset has begun. The
 * warning window has to be shorter than any delay anyone can schedule, and the flush
 * grace is what stops a client that never answers its channel close from holding the
 * device up forever. */
#define SH_REBOOT_WARN_BEFORE_US 5000000ULL
#define SH_REBOOT_FLUSH_US 5000000ULL

typedef enum {
    SH_REBOOT_IDLE,    /* nothing pending */
    SH_REBOOT_WAITING, /* scheduled, further off than the warning window */
    SH_REBOOT_WARN,    /* scheduled, inside the warning window */
    SH_REBOOT_CLOSING  /* the reset has begun: the sessions are being closed out */
} sh_reboot_state_t;

typedef struct {
    int pending;
    int closing;
    int warned;                  /* the warning inside SH_REBOOT_WARN_BEFORE_US has been sent */
    unsigned long long deadline_us; /* when the reset begins */
    unsigned long long close_us;    /* when closing began; the flush grace runs from here */
} sh_reboot_t;

void sh_reboot_init(sh_reboot_t *r);

/* Ask for a reset delay_s from now. 0 arms it, -1 when one is already pending -- a
 * second 'reboot now' while a reset is closing changes nothing. */
int sh_reboot_arm(sh_reboot_t *r, unsigned long long now_us, long delay_s);

/* Abort a scheduled reset: 0 cancelled one, -1 when nothing is pending, -2 when the
 * reset has begun and is too late to stop. */
int sh_reboot_cancel(sh_reboot_t *r);

/* Forget a reset that did not happen, so the loop stops asking. The one caller is a
 * scePowerRequestColdReset() that returned an error. */
void sh_reboot_clear(sh_reboot_t *r);

sh_reboot_state_t sh_reboot_state(const sh_reboot_t *r, unsigned long long now_us);

/* Seconds left before the reset begins, 0 once it has begun. */
long sh_reboot_remaining(const sh_reboot_t *r, unsigned long long now_us);

/* 1 the first time it is asked while the reset is inside the warning window, then 0
 * until the next arming: everybody is told once, not every poll pass. */
int sh_reboot_take_warn(sh_reboot_t *r, unsigned long long now_us);

/* Begin closing the sessions out: 0 on the transition, -1 when nothing is pending or
 * the close has already begun. */
int sh_reboot_begin_close(sh_reboot_t *r, unsigned long long now_us);

/* The reset may be issued now: the sessions have all gone, or the flush grace ran out. */
int sh_reboot_fire_due(const sh_reboot_t *r, unsigned long long now_us, int sessions_left);

#endif
