/* Host test for src/sh_reboot.c; driven by scripts/test_sh_reboot.py. */
#include "sh_reboot.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond)                                                                 \
    do {                                                                            \
        if (!(cond)) {                                                              \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                 \
            failures++;                                                             \
        }                                                                           \
    } while (0)

#define US(n) ((unsigned long long)(n) * 1000000ULL)

enum {
    EV_ARM_NOW,
    EV_ARM_90,
    EV_CANCEL,
    EV_CLEAR,
    EV_TICK_1,
    EV_TICK_6,
    EV_TICK_60,
    EV_WARN,
    EV_CLOSE,
    EV_FIRE_FREE,
    EV_FIRE_BUSY,
    EV_COUNT
};

/* Written from the specification in sh_reboot.h, not from the module. */
typedef struct {
    int pending;
    int closing;
    int warned;
    unsigned long long deadline;
    unsigned long long close_at;
} model_t;

static sh_reboot_state_t model_state(const model_t *m, unsigned long long now)
{
    if (!m->pending) {
        return SH_REBOOT_IDLE;
    }
    if (m->closing || now >= m->deadline) {
        return SH_REBOOT_CLOSING;
    }
    if (now + SH_REBOOT_WARN_BEFORE_US >= m->deadline) {
        return SH_REBOOT_WARN;
    }
    return SH_REBOOT_WAITING;
}

static long model_remaining(const model_t *m, unsigned long long now)
{
    unsigned long long left;

    if (!m->pending || m->closing || now >= m->deadline) {
        return 0;
    }
    left = m->deadline - now;
    return (long)((left + 999999ULL) / 1000000ULL);
}

/* Applies one event to both the module and the model, and fails the sequence the first
 * time the two disagree about a return value. */
static void apply(sh_reboot_t *r, model_t *m, unsigned long long *now, int ev)
{
    switch (ev) {
    case EV_ARM_NOW:
        CHECK(sh_reboot_arm(r, *now, 0) == (m->pending ? -1 : 0));
        if (!m->pending) {
            m->pending = 1;
            m->closing = 0;
            m->warned = 0;
            m->deadline = *now;
        }
        break;
    case EV_ARM_90:
        CHECK(sh_reboot_arm(r, *now, 90) == (m->pending ? -1 : 0));
        if (!m->pending) {
            m->pending = 1;
            m->closing = 0;
            m->warned = 0;
            m->deadline = *now + US(90);
        }
        break;
    case EV_CANCEL:
        CHECK(sh_reboot_cancel(r) == (!m->pending ? -1 : (m->closing ? -2 : 0)));
        if (m->pending && !m->closing) {
            m->pending = 0;
            m->closing = 0;
            m->warned = 0;
        }
        break;
    case EV_CLEAR:
        sh_reboot_clear(r);
        m->pending = 0;
        m->closing = 0;
        m->warned = 0;
        break;
    case EV_TICK_1:
        *now += US(1);
        break;
    case EV_TICK_6:
        *now += US(6);
        break;
    case EV_TICK_60:
        *now += US(60);
        break;
    case EV_WARN: {
        int want = (m->pending && !m->closing && !m->warned && model_state(m, *now) == SH_REBOOT_WARN) ? 1 : 0;

        CHECK(sh_reboot_take_warn(r, *now) == want);
        if (want) {
            m->warned = 1;
        }
        break;
    }
    case EV_CLOSE:
        CHECK(sh_reboot_begin_close(r, *now) == (m->pending && !m->closing ? 0 : -1));
        if (m->pending && !m->closing) {
            m->closing = 1;
            m->close_at = *now;
        }
        break;
    case EV_FIRE_FREE:
        /* No sessions left: the reset goes out on this pass, grace or not. */
        CHECK(sh_reboot_fire_due(r, *now, 0) == (m->pending && m->closing ? 1 : 0));
        break;
    default: /* EV_FIRE_BUSY */
        CHECK(sh_reboot_fire_due(r, *now, 2) ==
              (m->pending && m->closing && (*now >= m->close_at + SH_REBOOT_FLUSH_US) ? 1 : 0));
        break;
    }
}

static int agrees(const sh_reboot_t *r, const model_t *m, unsigned long long now)
{
    return sh_reboot_state(r, now) == model_state(m, now) &&
           sh_reboot_remaining(r, now) == model_remaining(m, now);
}

static void run_sequence(const int *events, int len)
{
    sh_reboot_t r;
    model_t m;
    unsigned long long now = US(1000);
    int i;

    sh_reboot_init(&r);
    memset(&m, 0, sizeof(m));
    for (i = 0; i < len; i++) {
        apply(&r, &m, &now, events[i]);
        if (!agrees(&r, &m, now)) {
            printf("FAIL sequence of %d, diverged at step %d\n", len, i);
            failures++;
            return;
        }
    }
}

static void sweep_all(int max_len)
{
    int seq[8];
    int len, i;
    long total, n;

    for (len = 1; len <= max_len; len++) {
        total = 1;
        for (i = 0; i < len; i++) {
            total *= EV_COUNT;
        }
        for (n = 0; n < total; n++) {
            long rest = n;

            for (i = 0; i < len; i++) {
                seq[i] = (int)(rest % EV_COUNT);
                rest /= EV_COUNT;
            }
            run_sequence(seq, len);
        }
    }
}

static void test_fresh_is_idle(void)
{
    sh_reboot_t r;

    sh_reboot_init(&r);
    CHECK(sh_reboot_state(&r, 0) == SH_REBOOT_IDLE);
    CHECK(sh_reboot_state(&r, US(100000)) == SH_REBOOT_IDLE);
    CHECK(sh_reboot_remaining(&r, US(100)) == 0);
    CHECK(!sh_reboot_take_warn(&r, US(100)));
    CHECK(!sh_reboot_fire_due(&r, US(100), 0));
    CHECK(sh_reboot_cancel(&r) == -1);
    CHECK(sh_reboot_begin_close(&r, US(100)) == -1);
}

/* 'reboot now' means the loop starts closing sessions on this pass, and the reset is
 * issued once the sessions are gone: nothing waits a fixed interval first. */
static void test_now_closes_at_once(void)
{
    sh_reboot_t r;
    unsigned long long now = US(1000);

    sh_reboot_init(&r);
    CHECK(sh_reboot_arm(&r, now, 0) == 0);
    CHECK(sh_reboot_state(&r, now) == SH_REBOOT_CLOSING);
    CHECK(sh_reboot_remaining(&r, now) == 0);
    CHECK(sh_reboot_begin_close(&r, now) == 0);
    CHECK(sh_reboot_begin_close(&r, now) == -1); /* the broadcast is once, not every pass */
    CHECK(!sh_reboot_fire_due(&r, now, 1));      /* a session still holds the socket */
    CHECK(sh_reboot_fire_due(&r, now, 0));
}

/* A client that never answers its channel close cannot hold the device up forever. */
static void test_flush_grace_is_bounded(void)
{
    sh_reboot_t r;
    unsigned long long now = US(1000);

    sh_reboot_init(&r);
    sh_reboot_arm(&r, now, 0);
    sh_reboot_begin_close(&r, now);
    CHECK(!sh_reboot_fire_due(&r, now + SH_REBOOT_FLUSH_US - 1, 2));
    CHECK(sh_reboot_fire_due(&r, now + SH_REBOOT_FLUSH_US, 2));
}

static void test_scheduled_warns_once_inside_the_window(void)
{
    sh_reboot_t r;
    unsigned long long now = US(1000);

    sh_reboot_init(&r);
    sh_reboot_arm(&r, now, 90);
    CHECK(sh_reboot_state(&r, now) == SH_REBOOT_WAITING);
    CHECK(sh_reboot_remaining(&r, now) == 90);
    CHECK(!sh_reboot_take_warn(&r, now)); /* nobody is warned 90 s out */
    CHECK(sh_reboot_state(&r, now + US(84)) == SH_REBOOT_WAITING);
    CHECK(sh_reboot_state(&r, now + US(85)) == SH_REBOOT_WARN);
    CHECK(sh_reboot_remaining(&r, now + US(85)) == 5);
    CHECK(sh_reboot_take_warn(&r, now + US(85)) == 1);
    CHECK(!sh_reboot_take_warn(&r, now + US(86))); /* and not again */
    CHECK(sh_reboot_state(&r, now + US(90)) == SH_REBOOT_CLOSING);
}

/* AC3: 'reboot cancel' aborts a scheduled reset before it begins, and after that the
 * schedule is clean -- it can be armed again. */
static void test_cancel_then_rearm(void)
{
    sh_reboot_t r;
    unsigned long long now = US(1000);

    sh_reboot_init(&r);
    sh_reboot_arm(&r, now, 90);
    CHECK(sh_reboot_cancel(&r) == 0);
    CHECK(sh_reboot_state(&r, now + US(91)) == SH_REBOOT_IDLE);
    CHECK(!sh_reboot_fire_due(&r, now + US(200), 0));
    CHECK(sh_reboot_arm(&r, now, 0) == 0);
    CHECK(sh_reboot_state(&r, now) == SH_REBOOT_CLOSING);
}

/* Once the reset has begun there is nothing left to cancel: saying so beats a
 * cancellation that silently does nothing. */
static void test_cancel_after_closing_is_too_late(void)
{
    sh_reboot_t r;
    unsigned long long now = US(1000);

    sh_reboot_init(&r);
    sh_reboot_arm(&r, now, 0);
    sh_reboot_begin_close(&r, now);
    CHECK(sh_reboot_cancel(&r) == -2);
    CHECK(sh_reboot_state(&r, now) == SH_REBOOT_CLOSING);
}

/* A second 'reboot now' while a reset is closing changes nothing; a reset that failed
 * to happen is cleared and can be asked for again. */
static void test_arm_while_pending_and_after_failure(void)
{
    sh_reboot_t r;
    unsigned long long now = US(1000);

    sh_reboot_init(&r);
    CHECK(sh_reboot_arm(&r, now, 90) == 0);
    CHECK(sh_reboot_arm(&r, now, 0) == -1);
    CHECK(sh_reboot_state(&r, now) == SH_REBOOT_WAITING); /* the first delay still stands */
    sh_reboot_clear(&r);
    CHECK(sh_reboot_state(&r, now) == SH_REBOOT_IDLE);
    CHECK(sh_reboot_arm(&r, now, 0) == 0);
}

/* A scheduled reset that nobody cancelled begins on its own, from the loop's next pass
 * after the deadline. */
static void test_deadline_begins_the_close(void)
{
    sh_reboot_t r;
    unsigned long long now = US(1000);

    sh_reboot_init(&r);
    sh_reboot_arm(&r, now, 90);
    CHECK(sh_reboot_state(&r, now + US(89)) == SH_REBOOT_WARN);
    CHECK(!sh_reboot_fire_due(&r, now + US(89), 0));
    CHECK(sh_reboot_state(&r, now + US(90)) == SH_REBOOT_CLOSING);
    CHECK(sh_reboot_begin_close(&r, now + US(90)) == 0);
    CHECK(sh_reboot_fire_due(&r, now + US(90), 0));
}

int main(void)
{
    test_fresh_is_idle();
    test_now_closes_at_once();
    test_flush_grace_is_bounded();
    test_scheduled_warns_once_inside_the_window();
    test_cancel_then_rearm();
    test_cancel_after_closing_is_too_late();
    test_arm_while_pending_and_after_failure();
    test_deadline_begins_the_close();
    sweep_all(5);
    if (failures != 0) {
        printf("%d check(s) failed\n", failures);
        return 1;
    }
    printf("sh_reboot: all checks passed\n");
    return 0;
}
