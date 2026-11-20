/* The command lines of 'reboot' and 'shutdown'.

   One rule shapes everything here: a line that means "stop" must never reset, and a
   flag that is not implemented must never be quietly dropped. Accepting
   'shutdown -r now --force' and ignoring --force is the same lie as '-h' rebooting, so
   both are refused by name. */
#include "sh_shutdown_args.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static int refuse(char *msg, size_t cap, const char *fmt, ...)
{
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(msg, cap, fmt, ap);
    va_end(ap);
    return -1;
}

static int is_stop_flag(char c)
{
    return c == 'h' || c == 'P' || c == 'H' || c == 'p';
}

#define NO_POWEROFF "%s: there is no power-off on this device; only a reset exists"

/* The stop-instead-of-reboot spellings, in both verbs: 'shutdown -h now' on Linux and the
   same letters typed at this shell. As flags they are matched per letter, so a clustered
   '-rh' cannot slip through; as words they are matched whole. Checked over the whole line
   before anything else is reported, because this is the one thing the command must never
   do, and it should be the thing said out loud whatever else the line contains. */
static int stop_found(int is_shutdown, int argc, char **argv, char *msg, size_t cap)
{
    int i, j;

    for (i = 1; i < argc; i++) {
        const char *arg = argv[i];

        if (strcmp(arg, "halt") == 0 || strcmp(arg, "poweroff") == 0) {
            return refuse(msg, cap, NO_POWEROFF, arg);
        }
        if (arg[0] != '-' || arg[1] == '\0') {
            continue;
        }
        if (!is_shutdown) {
            /* 'reboot' takes no clusters, so a flag here is one letter or a long name. */
            if (is_stop_flag(arg[1]) && arg[2] == '\0') {
                return refuse(msg, cap, NO_POWEROFF, arg);
            }
            continue;
        }
        if (arg[1] == '-') {
            continue; /* a long flag is refused later, by name, as unimplemented */
        }
        for (j = 1; arg[j] != '\0'; j++) {
            if (is_stop_flag(arg[j])) {
                return refuse(msg, cap, "-%c: there is no power-off on this device; only a reset exists",
                              arg[j]);
            }
        }
    }
    return 0;
}

/* Digits only, and no longer than a wait the schedule will hold. `typed` is the word as the
   shell saw it, which is what a refusal names: for '+90x' the digits are '90x' but the
   line said '+90x'. */
static int parse_seconds(const char *digits, const char *typed, long *out, char *msg, size_t cap)
{
    const char *p;
    long v = 0;

    if (digits[0] == '\0') {
        return refuse(msg, cap, "%s: not a number of seconds", typed);
    }
    for (p = digits; *p != '\0'; p++) {
        if (*p < '0' || *p > '9') {
            return refuse(msg, cap, "%s: not a number of seconds", typed);
        }
        if (v <= SH_SHUTDOWN_MAX_DELAY_S) {
            v = v * 10 + (*p - '0'); /* stops growing past the cap, which is what the check reads */
        }
    }
    if (v > SH_SHUTDOWN_MAX_DELAY_S) {
        return refuse(msg, cap, "%s: the longest delay is %ld s", typed, (long)SH_SHUTDOWN_MAX_DELAY_S);
    }
    *out = v;
    return 0;
}

/* One time on the command line: the word as typed, and what it asks for. */
typedef struct {
    const char *text;
    long delay_s;
    int seen;
} time_word_t;

/* '-t N' reads as '-t N' in a refusal, not as the bare operand. */
static void t_word(const time_word_t *t, char *buf, size_t cap)
{
    snprintf(buf, cap, "-t %s", t->text ? t->text : "");
}

/* Merges a second time into one that is already there, which is a confusion rather than a
 * delay: the two can disagree and silence would pick one. */
static int add_time(time_word_t *first, const char *text, long delay_s, char *msg, size_t cap)
{
    if (!first->seen) {
        first->text = text;
        first->delay_s = delay_s;
        first->seen = 1;
        return 0;
    }
    return refuse(msg, cap, "%s and %s: choose one", first->text, text);
}

static int parse_time_word(const char *arg, time_word_t *when, char *msg, size_t cap, int is_shutdown)
{
    long seconds;

    if (strcmp(arg, "now") == 0) {
        return add_time(when, arg, 0, msg, cap);
    }
    if (arg[0] == '+') {
        if (parse_seconds(arg + 1, arg, &seconds, msg, cap) != 0) {
            return -1;
        }
        return add_time(when, arg, seconds, msg, cap);
    }
    return refuse(msg, cap, is_shutdown ? "%s: only now and +SECONDS are supported"
                                        : "%s: expected now, +SECONDS or cancel",
                  arg);
}

int sh_shutdown_parse(int is_shutdown, int argc, char **argv, sh_shutdown_args_t *a, char *msg, size_t cap)
{
    time_word_t when;
    time_word_t t_opt; /* -t N, which is what '+N' already is */
    const char *cancel_text = NULL;
    int action = 0;
    int force = 0;
    int i, j;

    if (argc <= 1) {
        return 1; /* no arguments: the caller's usage line, and a bare 'reboot' does nothing */
    }
    memset(a, 0, sizeof(*a));
    memset(&when, 0, sizeof(when));
    memset(&t_opt, 0, sizeof(t_opt));

    if (stop_found(is_shutdown, argc, argv, msg, cap) != 0) {
        return -1;
    }

    for (i = 1; i < argc; i++) {
        const char *arg = argv[i];

        if (!is_shutdown) {
            if (strcmp(arg, "-f") == 0) {
                force = 1;
            } else if (strcmp(arg, "cancel") == 0) {
                cancel_text = arg;
            } else if (arg[0] == '-') {
                return refuse(msg, cap, "%s: not implemented", arg);
            } else if (parse_time_word(arg, &when, msg, cap, 0) != 0) {
                return -1;
            }
            continue;
        }
        if (arg[0] != '-' || arg[1] == '\0') {
            if (parse_time_word(arg, &when, msg, cap, 1) != 0) {
                return -1;
            }
            continue;
        }
        if (arg[1] == '-') {
            return refuse(msg, cap, "%s: not implemented", arg); /* a long flag, named whole */
        }
        for (j = 1; arg[j] != '\0'; j++) {
            const char *operand;

            switch (arg[j]) {
            case 'r':
                action = 1;
                continue;
            case 'c':
                cancel_text = "-c";
                continue;
            case 'k': /* warn only, which is what scheduling already does: nothing for it to set */
                continue;
            case 'f':
                force = 1;
                continue;
            case 't':
                /* -t90 and -t 90, the two forms this shell's other option parsers take. */
                if (arg[j + 1] != '\0') {
                    operand = arg + j + 1;
                } else if (i + 1 < argc) {
                    operand = argv[++i];
                } else {
                    return refuse(msg, cap, "-t needs a number of seconds");
                }
                if (parse_seconds(operand, operand, &t_opt.delay_s, msg, cap) != 0) {
                    return -1;
                }
                t_opt.text = operand;
                t_opt.seen = 1; /* a repeated -t is harmless: the last one wins */
                j = (int)strlen(arg) - 1; /* the loop's ++ lands on the NUL: -t took the rest */
                break;
            default:
                return refuse(msg, cap, "-%c: not implemented", arg[j]);
            }
        }
    }

    if (cancel_text != NULL) {
        char tbuf[40];

        /* Cancel is the whole command: it is not a reset with decorations on it. */
        if (action) {
            return refuse(msg, cap, "-c cancels; -r resets: choose one");
        }
        if (when.seen) {
            return refuse(msg, cap, "%s and %s: choose one", when.text, cancel_text);
        }
        if (t_opt.seen) {
            t_word(&t_opt, tbuf, sizeof(tbuf));
            return refuse(msg, cap, "%s and %s: choose one", tbuf, cancel_text);
        }
        a->verb = SH_SHUTDOWN_CANCEL;
        return 0;
    }
    if (is_shutdown && !action) {
        /* Linux's 'shutdown' with no flag powers off, which is the one thing never to do. */
        return refuse(msg, cap, "an action is required: -r resets");
    }
    if (!when.seen && !t_opt.seen) {
        return refuse(msg, cap, "a time is required: now or +SECONDS");
    }
    if (when.seen && t_opt.seen) {
        char tbuf[40];

        t_word(&t_opt, tbuf, sizeof(tbuf));
        return refuse(msg, cap, "%s and %s: choose one", when.text, tbuf);
    }
    a->delay_s = when.seen ? when.delay_s : t_opt.delay_s;
    a->verb = (a->delay_s == 0) ? SH_SHUTDOWN_NOW : SH_SHUTDOWN_AT;
    a->force_battery = force;
    return 0;
}
