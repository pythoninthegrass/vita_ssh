/* The command lines of 'reboot' and 'shutdown': no I/O and no Vita APIs, so host tests run this code. */
#ifndef SH_SHUTDOWN_ARGS_H
#define SH_SHUTDOWN_ARGS_H

#include <stddef.h>

typedef enum {
    SH_SHUTDOWN_NOW,   /* reset as soon as the sessions have flushed */
    SH_SHUTDOWN_AT,    /* reset delay_s from now */
    SH_SHUTDOWN_CANCEL /* abort a scheduled reset */
} sh_shutdown_verb_t;

typedef struct {
    sh_shutdown_verb_t verb;
    long delay_s;      /* SH_SHUTDOWN_AT: seconds from now */
    int force_battery; /* -f: override the low-battery guard */
} sh_shutdown_args_t;

/* The longest wait anyone can ask for. The schedule lives in RAM, so a reset further
 * out than this is a job for a person, not for a server that can be restarted. */
#define SH_SHUTDOWN_MAX_DELAY_S 3600L

/* argv[0] is the command name; is_shutdown picks the Linux spelling ('shutdown' takes
 * -r with a time, -c to cancel, and -k and -t N mapped onto what scheduling already
 * does). Returns 0 with *a filled in, 1 for a usage error with msg untouched -- that is
 * no arguments at all, which is where a bare 'reboot' declines to act on purpose -- or
 * -1 with a sentence in msg naming what was found: a stop-instead-of-reboot flag or
 * word (-h, -P, -H, -p, halt, poweroff), any other unimplemented flag by name, -c
 * mixed with an action or a time, a missing action, a missing time, or a time that is
 * not a number of seconds. A stop word is refused before anything else is reported,
 * because it is the one case the command line must never be allowed to do. Repeating
 * -t is harmless (the last one wins); '+N' together with '-t N' is two times and is
 * refused, because the two can disagree and silence picks one. */
int sh_shutdown_parse(int is_shutdown, int argc, char **argv, sh_shutdown_args_t *a, char *msg, size_t cap);

#endif
