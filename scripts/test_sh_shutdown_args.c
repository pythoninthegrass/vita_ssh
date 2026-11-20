/* Host test for src/sh_shutdown_args.c; driven by scripts/test_sh_shutdown_args.py. */
#include "sh_shutdown_args.h"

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

#define NO_POWEROFF(word) (word ": there is no power-off on this device; only a reset exists")

/* is_shutdown picks the spelling; __VA_ARGS__ is the command line after the name. */
#define PARSE(rc, is_shutdown, a, msg, ...)                                         \
    do {                                                                            \
        char *av_[] = {"cmd", __VA_ARGS__};                                         \
        memset(&(a), 0, sizeof(a));                                                 \
        msg[0] = '\0';                                                              \
        (rc) = sh_shutdown_parse((is_shutdown), (int)(sizeof(av_) / sizeof(av_[0])), av_, &(a), msg,  \
                                 sizeof(msg));                                      \
    } while (0)

/* The line with no arguments at all, which the macro above cannot spell. */
static int parse_bare(int is_shutdown, sh_shutdown_args_t *a, char *msg, size_t cap)
{
    char *av[] = {"cmd"};

    memset(a, 0, sizeof(*a));
    msg[0] = '\0';
    return sh_shutdown_parse(is_shutdown, 1, av, a, msg, cap);
}

static void test_reboot_ok(void)
{
    sh_shutdown_args_t a;
    char msg[160];
    int rc;

    PARSE(rc, 0, a, msg, "now");
    CHECK(rc == 0 && a.verb == SH_SHUTDOWN_NOW && a.delay_s == 0 && !a.force_battery);
    PARSE(rc, 0, a, msg, "+90");
    CHECK(rc == 0 && a.verb == SH_SHUTDOWN_AT && a.delay_s == 90);
    PARSE(rc, 0, a, msg, "+1");
    CHECK(rc == 0 && a.verb == SH_SHUTDOWN_AT && a.delay_s == 1);
    PARSE(rc, 0, a, msg, "+3600");
    CHECK(rc == 0 && a.verb == SH_SHUTDOWN_AT && a.delay_s == 3600);
    PARSE(rc, 0, a, msg, "cancel");
    CHECK(rc == 0 && a.verb == SH_SHUTDOWN_CANCEL);
    PARSE(rc, 0, a, msg, "-f", "now");
    CHECK(rc == 0 && a.verb == SH_SHUTDOWN_NOW && a.force_battery);
    PARSE(rc, 0, a, msg, "now", "-f");
    CHECK(rc == 0 && a.verb == SH_SHUTDOWN_NOW && a.force_battery);
    PARSE(rc, 0, a, msg, "-f", "+90");
    CHECK(rc == 0 && a.verb == SH_SHUTDOWN_AT && a.delay_s == 90 && a.force_battery);
    /* +0 asks for the same thing 'now' does, so it is the same verb: the guards that
     * refuse 'now' have to refuse it too. */
    PARSE(rc, 0, a, msg, "+0");
    CHECK(rc == 0 && a.verb == SH_SHUTDOWN_NOW && a.delay_s == 0);
}

/* AC2: bare 'reboot' is the usage case, and it is the caller's usage line that says it
 * deliberately does nothing. Nothing is armed. */
static void test_bare_is_usage(void)
{
    sh_shutdown_args_t a;
    char msg[160];

    CHECK(parse_bare(0, &a, msg, sizeof(msg)) == 1 && msg[0] == '\0');
    CHECK(parse_bare(1, &a, msg, sizeof(msg)) == 1 && msg[0] == '\0');
}

static void test_reboot_refusals(void)
{
    sh_shutdown_args_t a;
    char msg[160];
    int rc;

    /* AC13: refused by name, never dropped. */
    PARSE(rc, 0, a, msg, "--force");
    CHECK(rc == -1 && strcmp(msg, "--force: not implemented") == 0);
    PARSE(rc, 0, a, msg, "-x", "now");
    CHECK(rc == -1 && strcmp(msg, "-x: not implemented") == 0);
    /* AC11: nothing meaning stop-instead-of-reboot reaches the reset, in either verb. */
    PARSE(rc, 0, a, msg, "-h", "now");
    CHECK(rc == -1 && strcmp(msg, NO_POWEROFF("-h")) == 0);
    PARSE(rc, 0, a, msg, "halt");
    CHECK(rc == -1 && strcmp(msg, NO_POWEROFF("halt")) == 0);
    PARSE(rc, 0, a, msg, "poweroff");
    CHECK(rc == -1 && strcmp(msg, NO_POWEROFF("poweroff")) == 0);
    /* A time argument is required, and a bad one says so with the text as typed. */
    PARSE(rc, 0, a, msg, "+90x");
    CHECK(rc == -1 && strcmp(msg, "+90x: not a number of seconds") == 0);
    PARSE(rc, 0, a, msg, "+");
    CHECK(rc == -1 && strcmp(msg, "+: not a number of seconds") == 0);
    PARSE(rc, 0, a, msg, "+3601");
    CHECK(rc == -1 && strcmp(msg, "+3601: the longest delay is 3600 s") == 0);
    PARSE(rc, 0, a, msg, "-90");
    CHECK(rc == -1 && strcmp(msg, "-90: not implemented") == 0);
    PARSE(rc, 0, a, msg, "now", "+90");
    CHECK(rc == -1 && strcmp(msg, "now and +90: choose one") == 0);
    PARSE(rc, 0, a, msg, "+90", "cancel");
    CHECK(rc == -1 && strcmp(msg, "+90 and cancel: choose one") == 0);
    PARSE(rc, 0, a, msg, "tomorrow");
    CHECK(rc == -1 && strcmp(msg, "tomorrow: expected now, +SECONDS or cancel") == 0);
    /* A flag this verb has not got is named whole, so a mistyped '+90' reads as the
     * word the shell actually saw. */
    PARSE(rc, 0, a, msg, "-90");
    CHECK(rc == -1 && strcmp(msg, "-90: not implemented") == 0);
    /* -f is not a time: the command still has to say when. */
    PARSE(rc, 0, a, msg, "-f");
    CHECK(rc == -1 && strcmp(msg, "a time is required: now or +SECONDS") == 0);
}

static void test_shutdown_ok(void)
{
    sh_shutdown_args_t a;
    char msg[160];
    int rc;

    /* AC10: 'shutdown -r now' is identical to 'reboot now'. */
    PARSE(rc, 1, a, msg, "-r", "now");
    CHECK(rc == 0 && a.verb == SH_SHUTDOWN_NOW && !a.force_battery);
    PARSE(rc, 1, a, msg, "-r", "+90");
    CHECK(rc == 0 && a.verb == SH_SHUTDOWN_AT && a.delay_s == 90);
    /* AC12: 'shutdown -c' is 'reboot cancel'. */
    PARSE(rc, 1, a, msg, "-c");
    CHECK(rc == 0 && a.verb == SH_SHUTDOWN_CANCEL);
    PARSE(rc, 1, a, msg, "-r", "-f", "now");
    CHECK(rc == 0 && a.verb == SH_SHUTDOWN_NOW && a.force_battery);
    /* -t N is what +N already is, and -k is what scheduling already does: neither
     * needs its own machinery, so neither changes the verdict. */
    PARSE(rc, 1, a, msg, "-r", "-t", "90");
    CHECK(rc == 0 && a.verb == SH_SHUTDOWN_AT && a.delay_s == 90);
    PARSE(rc, 1, a, msg, "-rt", "90");
    CHECK(rc == 0 && a.verb == SH_SHUTDOWN_AT && a.delay_s == 90);
    PARSE(rc, 1, a, msg, "-rt90");
    CHECK(rc == 0 && a.verb == SH_SHUTDOWN_AT && a.delay_s == 90);
    PARSE(rc, 1, a, msg, "-r", "-k", "now");
    CHECK(rc == 0 && a.verb == SH_SHUTDOWN_NOW);
    PARSE(rc, 1, a, msg, "-kr", "now");
    CHECK(rc == 0 && a.verb == SH_SHUTDOWN_NOW);
    PARSE(rc, 1, a, msg, "-r", "+90", "-k");
    CHECK(rc == 0 && a.verb == SH_SHUTDOWN_AT && a.delay_s == 90);
    /* The last -t wins, as it does for an option that repeats in this shell. */
    PARSE(rc, 1, a, msg, "-r", "-t", "90", "-t", "30");
    CHECK(rc == 0 && a.verb == SH_SHUTDOWN_AT && a.delay_s == 30);
    PARSE(rc, 1, a, msg, "-r", "-kt", "90");
    CHECK(rc == 0 && a.verb == SH_SHUTDOWN_AT && a.delay_s == 90);
    PARSE(rc, 1, a, msg, "-rf", "+90");
    CHECK(rc == 0 && a.verb == SH_SHUTDOWN_AT && a.delay_s == 90 && a.force_battery);
}

static void test_shutdown_refusals(void)
{
    sh_shutdown_args_t a;
    char msg[160];
    int rc;

    /* AC11: every stop-instead-of-reboot spelling, on its own and clustered, and the
     * one that matters most first: -h with a time is the line a Linux user types. */
    PARSE(rc, 1, a, msg, "-h", "now");
    CHECK(rc == -1 && strcmp(msg, NO_POWEROFF("-h")) == 0);
    PARSE(rc, 1, a, msg, "-r", "-h", "now");
    CHECK(rc == -1 && strcmp(msg, NO_POWEROFF("-h")) == 0);
    PARSE(rc, 1, a, msg, "-rh", "now");
    CHECK(rc == -1 && strcmp(msg, NO_POWEROFF("-h")) == 0);
    PARSE(rc, 1, a, msg, "-P", "now");
    CHECK(rc == -1 && strcmp(msg, NO_POWEROFF("-P")) == 0);
    PARSE(rc, 1, a, msg, "-H", "now");
    CHECK(rc == -1 && strcmp(msg, NO_POWEROFF("-H")) == 0);
    PARSE(rc, 1, a, msg, "-p", "now");
    CHECK(rc == -1 && strcmp(msg, NO_POWEROFF("-p")) == 0);
    PARSE(rc, 1, a, msg, "-r", "halt");
    CHECK(rc == -1 && strcmp(msg, NO_POWEROFF("halt")) == 0);
    PARSE(rc, 1, a, msg, "-r", "poweroff");
    CHECK(rc == -1 && strcmp(msg, NO_POWEROFF("poweroff")) == 0);
    /* A stop word is reported before the missing time it happens to sit next to. */
    PARSE(rc, 1, a, msg, "-h");
    CHECK(rc == -1 && strcmp(msg, NO_POWEROFF("-h")) == 0);
    /* AC13: an unimplemented flag is refused by name rather than ignored. */
    PARSE(rc, 1, a, msg, "-r", "now", "--force");
    CHECK(rc == -1 && strcmp(msg, "--force: not implemented") == 0);
    PARSE(rc, 1, a, msg, "-r", "now", "--fast");
    CHECK(rc == -1 && strcmp(msg, "--fast: not implemented") == 0);
    PARSE(rc, 1, a, msg, "-rx", "now");
    CHECK(rc == -1 && strcmp(msg, "-x: not implemented") == 0);
    /* -r is the only action, so a bare '-k' or a bare time never resets: on Linux
     * 'shutdown' with no flag powers off, which is the one thing never to do here. */
    PARSE(rc, 1, a, msg, "now");
    CHECK(rc == -1 && strcmp(msg, "an action is required: -r resets") == 0);
    PARSE(rc, 1, a, msg, "-k", "now");
    CHECK(rc == -1 && strcmp(msg, "an action is required: -r resets") == 0);
    PARSE(rc, 1, a, msg, "-f", "now");
    CHECK(rc == -1 && strcmp(msg, "an action is required: -r resets") == 0);
    /* 'shutdown -r' with no time fails, as it does on Linux. */
    PARSE(rc, 1, a, msg, "-r");
    CHECK(rc == -1 && strcmp(msg, "a time is required: now or +SECONDS") == 0);
    PARSE(rc, 1, a, msg, "-r", "-k");
    CHECK(rc == -1 && strcmp(msg, "a time is required: now or +SECONDS") == 0);
    PARSE(rc, 1, a, msg, "-r", "-t");
    CHECK(rc == -1 && strcmp(msg, "-t needs a number of seconds") == 0);
    PARSE(rc, 1, a, msg, "-r", "-t", "soon");
    CHECK(rc == -1 && strcmp(msg, "soon: not a number of seconds") == 0);
    PARSE(rc, 1, a, msg, "-r", "-t", "3601");
    CHECK(rc == -1 && strcmp(msg, "3601: the longest delay is 3600 s") == 0);
    PARSE(rc, 1, a, msg, "-r", "+90", "-t", "30");
    CHECK(rc == -1 && strcmp(msg, "+90 and -t 30: choose one") == 0);
    PARSE(rc, 1, a, msg, "-r", "now", "+90");
    CHECK(rc == -1 && strcmp(msg, "now and +90: choose one") == 0);
    /* -c is the whole command: mixing it with an action or a time is a confusion, not
     * a cancellation with decorations. Both words are named as they were typed. */
    PARSE(rc, 1, a, msg, "-rc", "now");
    CHECK(rc == -1 && strcmp(msg, "-c cancels; -r resets: choose one") == 0);
    PARSE(rc, 1, a, msg, "-c", "-r", "now");
    CHECK(rc == -1 && strcmp(msg, "-c cancels; -r resets: choose one") == 0);
    PARSE(rc, 1, a, msg, "-c", "+90");
    CHECK(rc == -1 && strcmp(msg, "+90 and -c: choose one") == 0);
    PARSE(rc, 1, a, msg, "-c", "-t", "90");
    CHECK(rc == -1 && strcmp(msg, "-t 90 and -c: choose one") == 0);
    /* A long flag is named whole; a short one is named per letter, the way curl names
     * its unknown options, so 'shutdown -r -90' points at the digit that is the typo. */
    PARSE(rc, 1, a, msg, "-r", "-90");
    CHECK(rc == -1 && strcmp(msg, "-9: not implemented") == 0);
    PARSE(rc, 1, a, msg, "--");
    CHECK(rc == -1 && strcmp(msg, "--: not implemented") == 0);
    /* A time this shell does not have, refused rather than guessed at. */
    PARSE(rc, 1, a, msg, "-r", "18:30");
    CHECK(rc == -1 && strcmp(msg, "18:30: only now and +SECONDS are supported") == 0);
}

/* A word that is not an option is never read as one, so a URL-shaped argument could not
 * turn into a flag; and '-' alone is text, the way this shell's other parsers treat it. */
static void test_dashes(void)
{
    sh_shutdown_args_t a;
    char msg[160];
    int rc;

    PARSE(rc, 1, a, msg, "-r", "-");
    CHECK(rc == -1 && strcmp(msg, "-: only now and +SECONDS are supported") == 0);
    PARSE(rc, 0, a, msg, "--");
    CHECK(rc == -1 && strcmp(msg, "--: not implemented") == 0);
}

/* AC11, written independently of the parser: a line that says "stop" must never arm a reset,
 * in either verb, however the words are ordered or clustered. */
static int contains_stop(int is_shutdown, int n, char **tok)
{
    int i, j;

    for (i = 0; i < n; i++) {
        const char *t = tok[i];

        if (strcmp(t, "halt") == 0 || strcmp(t, "poweroff") == 0) {
            return 1;
        }
        if (t[0] != '-' || t[1] == '\0') {
            continue;
        }
        if (!is_shutdown) {
            if (strcmp(t, "-h") == 0 || strcmp(t, "-P") == 0 || strcmp(t, "-H") == 0 || strcmp(t, "-p") == 0) {
                return 1;
            }
            continue;
        }
        if (t[1] == '-') {
            continue;
        }
        for (j = 1; t[j] != '\0'; j++) {
            if (t[j] == 'h' || t[j] == 'P' || t[j] == 'H' || t[j] == 'p') {
                return 1;
            }
        }
    }
    return 0;
}

static int all_digits(const char *s)
{
    if (s[0] == '\0') {
        return 0;
    }
    for (; *s != '\0'; s++) {
        if (*s < '0' || *s > '9') {
            return 0;
        }
    }
    return 1;
}

/* Every word of a line the parser accepted must be a form the parser documents. This is the
 * AC13 invariant -- an accepted line can never contain a word the parser merely ignored --
 * written from the specification rather than from the module, so it can fail while the
 * module agrees with itself. */
static int accepted_forms_only(int is_shutdown, int n, char **tok)
{
    int i, j;

    for (i = 0; i < n; i++) {
        const char *t = tok[i];

        if (t[0] != '-') {
            if (strcmp(t, "now") == 0) {
                continue;
            }
            if (t[0] == '+' && all_digits(t + 1)) {
                continue;
            }
            if (!is_shutdown && strcmp(t, "cancel") == 0) {
                continue;
            }
            return 0;
        }
        if (t[1] == '\0') {
            return 0; /* a bare '-' is text, and text here is a time */
        }
        if (t[1] == '-') {
            return 0; /* there are no long flags to accept */
        }
        if (!is_shutdown) {
            if (strcmp(t, "-f") != 0) {
                return 0;
            }
            continue;
        }
        for (j = 1; t[j] != '\0'; j++) {
            if (strchr("rckft", t[j]) == NULL) {
                return 0;
            }
            if (t[j] != 't') {
                continue;
            }
            for (j++; t[j] != '\0'; j++) { /* -t90: the rest of the cluster is the operand */
                if (t[j] < '0' || t[j] > '9') {
                    return 0;
                }
            }
            if (t[j - 1] == 't') { /* -t with nothing after it takes the next word */
                if (++i >= n || !all_digits(tok[i])) {
                    return 0;
                }
            }
            break;
        }
    }
    return 1;
}

static void sweep(int max_len)
{
    static char *toks[] = {"-r", "-c", "-k", "-f", "-t", "now", "+9", "cancel", "halt", "poweroff", "-h",
                           "--force", "-9", "-", "30", "+"};
    enum { NT = (int)(sizeof(toks) / sizeof(toks[0])) };
    sh_shutdown_args_t a;
    char msg[256];
    int len, i, is_shutdown;
    long total, n;

    for (len = 1; len <= max_len; len++) {
        total = 1;
        for (i = 0; i < len; i++) {
            total *= NT;
        }
        for (n = 0; n < total; n++) {
            char *line[9];
            char *tok[8];
            long rest = n;
            int rc;

            for (i = 0; i < len; i++) {
                tok[i] = toks[rest % NT];
                rest /= NT;
            }
            line[0] = "cmd"; /* argv[0] is the command name, never an argument */
            for (i = 0; i < len; i++) {
                line[i + 1] = tok[i];
            }
            for (is_shutdown = 0; is_shutdown <= 1; is_shutdown++) {
                memset(&a, 0, sizeof(a));
                msg[0] = '\0';
                rc = sh_shutdown_parse(is_shutdown, len + 1, line, &a, msg, sizeof(msg));
                if (contains_stop(is_shutdown, len, tok)) {
                    CHECK(rc == -1);
                    CHECK(strstr(msg, "no power-off") != NULL);
                    continue;
                }
                if (rc == 0) {
                    CHECK(accepted_forms_only(is_shutdown, len, tok));
                    CHECK(a.delay_s >= 0 && a.delay_s <= SH_SHUTDOWN_MAX_DELAY_S);
                    CHECK((a.verb == SH_SHUTDOWN_AT) == (a.delay_s > 0));
                } else if (rc == 1) {
                    CHECK(len == 0); /* only an empty line is a usage case */
                    CHECK(msg[0] == '\0');
                } else {
                    CHECK(rc == -1);
                    CHECK(msg[0] != '\0'); /* a refusal always says what it refused */
                }
            }
        }
    }
}

int main(void)
{
    test_reboot_ok();
    test_bare_is_usage();
    test_reboot_refusals();
    test_shutdown_ok();
    test_shutdown_refusals();
    test_dashes();
    sweep(4);
    if (failures != 0) {
        printf("%d check(s) failed\n", failures);
        return 1;
    }
    printf("sh_shutdown_args: all checks passed\n");
    return 0;
}
