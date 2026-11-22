/* Host test for the path layer. scripts/test_sh_path.py compiles this with
 * src/sh_path.c against shimmed firmware headers, so the resolver's rules are checked
 * on the host and only their consequences (a file that is really there, a reboot that
 * forgets it) need the device.
 *
 * The scratch directory has no device spelling any more: it is RAM, its target kind
 * is its own, and the only way it becomes a syscall argument is through the store.
 * Boot mounts it; until then every name under it fails ENODEV, which this test checks
 * first, before making it available for the rest of the sweep.
 */
#include "sh_path.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>

static int failures;

/* The spellings the module owes the rest of the tree, written out here rather than
 * read back from it: the point of the check is that sh_path.c says this. */
#define TMP_POSIX "/tmp"
#define TMP_NAME "tmp"

#define CHECK(cond)                                                 \
    do {                                                            \
        if (!(cond)) {                                              \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                             \
        }                                                           \
    } while (0)

static void report(const char *what, const char *in, const char *got,
                   const char *want)
{
    printf("FAIL %s for \"%s\": got \"%s\", want \"%s\"\n", what, in,
           got ? got : "(null)", want ? want : "(null)");
    failures++;
}

#define DEFAULT_CWD "/ux0/data/home"
#define DEFAULT_HOME "/ux0/data/home"

static const char *kind_name(int kind)
{
    switch (kind) {
    case SH_TARGET_ROOT:
        return "ROOT";
    case SH_TARGET_DEVICE:
        return "DEVICE";
    case SH_TARGET_PATH:
        return "PATH";
    case SH_TARGET_PSEUDO:
        return "PSEUDO";
    case SH_TARGET_PSEUDO_DIR:
        return "PSEUDO_DIR";
    case SH_TARGET_SCRATCH:
        return "SCRATCH";
    default:
        return "?";
    }
}

/* One resolve and everything it promised. want_rc is -1 for the paths that must fail,
 * in which case want_errno names the errno and the rest is ignored. */
typedef struct {
    const char *cwd; /* NULL means DEFAULT_CWD */
    const char *in;
    int want_rc;
    int want_errno;
    sh_target_kind_t want_kind;
    const char *want_posix;
    const char *want_sce;
    const char *want_dev;  /* the device's POSIX name, "" for none */
    const char *want_root; /* what sh_target_root() must answer */
} case_t;

static void run_case(const case_t *c)
{
    sh_fsctx_t fs;
    sh_target_t t;
    int rc;

    fs.cwd = (c->cwd != NULL) ? c->cwd : DEFAULT_CWD;
    fs.home = DEFAULT_HOME;

    rc = sh_path_resolve(&fs, c->in, &t);
    if (c->want_rc != 0) {
        if (rc == 0) {
            printf("FAIL \"%s\": resolved to %s %s, want errno %d\n", c->in,
                   kind_name(t.kind), t.posix, c->want_errno);
            failures++;
            return;
        }
        if (errno != c->want_errno) {
            printf("FAIL \"%s\": errno %d, want %d\n", c->in, errno,
                   c->want_errno);
            failures++;
        }
        return;
    }
    if (rc != 0) {
        printf("FAIL \"%s\": failed with errno %d, want %s \"%s\"\n", c->in,
               errno, kind_name(c->want_kind), c->want_posix);
        failures++;
        return;
    }
    if (t.kind != c->want_kind) {
        printf("FAIL \"%s\": kind %s, want %s\n", c->in, kind_name(t.kind),
               kind_name(c->want_kind));
        failures++;
    }
    if (strcmp(t.posix, c->want_posix) != 0) {
        report("posix", c->in, t.posix, c->want_posix);
    }
    if (strcmp(t.sce, c->want_sce) != 0) {
        report("sce", c->in, t.sce, c->want_sce);
    }
    if (c->want_dev[0] == '\0') {
        if (t.dev != NULL) {
            printf("FAIL \"%s\": dev %s, want none\n", c->in, t.dev->posix);
            failures++;
        }
    } else if (t.dev == NULL) {
        printf("FAIL \"%s\": no dev, want %s\n", c->in, c->want_dev);
        failures++;
    } else if (strcmp(t.dev->posix, c->want_dev) != 0) {
        report("dev", c->in, t.dev->posix, c->want_dev);
    }
    {
        const char *root = sh_target_root(&t);

        if (strcmp(root, c->want_root) != 0) {
            report("root", c->in, root, c->want_root);
        }
    }
    /* Nothing may survive into the string libc is handed that would take the call
     * above the prefix it was built from. */
    if (strstr(t.sce, "..") != NULL) {
        printf("FAIL \"%s\": sce keeps a \"..\": \"%s\"\n", c->in, t.sce);
        failures++;
    }
    /* AC2: a scratch path has no native spelling at all. Its sce stays empty,
     * and no component of it can read like a device prefix. */
    if (strncmp(t.posix, TMP_POSIX, strlen(TMP_POSIX)) == 0 &&
        (t.posix[strlen(TMP_POSIX)] == '\0' ||
         t.posix[strlen(TMP_POSIX)] == '/')) {
        if (t.sce[0] != '\0') {
            printf("FAIL \"%s\": %s has the native spelling \"%s\"\n", c->in,
                   t.posix, t.sce);
            failures++;
        }
        if (t.kind != SH_TARGET_SCRATCH) {
            printf("FAIL \"%s\": %s is %s, want SCRATCH\n", c->in, t.posix,
                   kind_name(t.kind));
            failures++;
        }
    }
    /* and the name a person typed never carries a device spelling */
    if (strstr(t.posix, "ur0:") != NULL) {
        printf("FAIL \"%s\": the device spelling leaked into \"%s\"\n", c->in,
               t.posix);
        failures++;
    }
}

/* Every path that must resolve, and to what. A device's sce spelling is its prefix
 * plus each component; the scratch directory's is nothing, because it is RAM. */
static const case_t cases[] = {
    /* the scratch directory: one kind for the directory and everything under it,
     * its own name as the root of its namespace, no device, no sce spelling. */
    {NULL, "/tmp", 0, 0, SH_TARGET_SCRATCH, "/tmp", "", "", "/tmp"},
    {NULL, "/tmp/", 0, 0, SH_TARGET_SCRATCH, "/tmp", "", "", "/tmp"},
    {NULL, "//tmp//f", 0, 0, SH_TARGET_SCRATCH, "/tmp/f", "", "", "/tmp"},
    {NULL, "/tmp/a/b", 0, 0, SH_TARGET_SCRATCH, "/tmp/a/b", "", "", "/tmp"},
    {NULL, "/tmp/./f", 0, 0, SH_TARGET_SCRATCH, "/tmp/f", "", "", "/tmp"},
    {NULL, "tmp", 0, 0, SH_TARGET_PATH, "/ux0/data/home/tmp",
     "ux0:/data/home/tmp", "/ux0", "/ux0"},
    {"/", "tmp", 0, 0, SH_TARGET_SCRATCH, "/tmp", "", "", "/tmp"},
    {"/tmp", "f", 0, 0, SH_TARGET_SCRATCH, "/tmp/f", "", "", "/tmp"},
    {"/tmp", "./f", 0, 0, SH_TARGET_SCRATCH, "/tmp/f", "", "", "/tmp"},
    {"/tmp", "tmp", 0, 0, SH_TARGET_SCRATCH, "/tmp/tmp", "", "", "/tmp"},
    {"/tmp/a", "../f", 0, 0, SH_TARGET_SCRATCH, "/tmp/f", "", "", "/tmp"},
    {"/tmp", "a/../f", 0, 0, SH_TARGET_SCRATCH, "/tmp/f", "", "", "/tmp"},
    {"/tmp", "", 0, 0, SH_TARGET_SCRATCH, "/tmp", "", "", "/tmp"},

    /* AC2 (was AC3): ".." leaves the scratch directory for the synthetic root, and
     * reaching another device takes naming it absolutely. */
    {NULL, "/tmp/..", 0, 0, SH_TARGET_ROOT, "/", "", "", "/"},
    {"/tmp", "..", 0, 0, SH_TARGET_ROOT, "/", "", "", "/"},
    {"/tmp", "../..", 0, 0, SH_TARGET_ROOT, "/", "", "", "/"},
    {NULL, "/tmp/../../x", -1, ENOENT, 0, "", "", "", ""},
    {NULL, "/tmp/a/../ux0/data/x", 0, 0, SH_TARGET_SCRATCH, "/tmp/ux0/data/x",
     "", "", "/tmp"},
    {"/tmp/a", "..", 0, 0, SH_TARGET_SCRATCH, "/tmp", "", "", "/tmp"},
    {"/tmp/a", "../..", 0, 0, SH_TARGET_ROOT, "/", "", "", "/"},
    {NULL, "/tmp/../ux0/data/x", 0, 0, SH_TARGET_PATH, "/ux0/data/x",
     "ux0:/data/x", "/ux0", "/ux0"},
    {NULL, "/tmp/../../ux0/data/x", 0, 0, SH_TARGET_PATH, "/ux0/data/x",
     "ux0:/data/x", "/ux0", "/ux0"},
    {"/tmp", "../ux0/data/x", 0, 0, SH_TARGET_PATH, "/ux0/data/x", "ux0:/data/x",
     "/ux0", "/ux0"},
    /* Below the scratch root every ".." stays inside it, so a relative walk cannot
     * reach another device: the component after it is an ordinary name in tmp. Two
     * ".." from /tmp/a is "/", and reaching a device from there takes naming it. */
    {NULL, "/tmp/a/../../ux0/data/x", 0, 0, SH_TARGET_PATH, "/ux0/data/x",
     "ux0:/data/x", "/ux0", "/ux0"},
    {NULL, "/tmp/ux0/data/x", 0, 0, SH_TARGET_SCRATCH, "/tmp/ux0/data/x", "",
     "", "/tmp"},
    /* and once a device is named, that device's own rule applies again: its root
     * clamps, even for a path that came through the scratch directory. */
    {NULL, "/tmp/../ux0/../../vs0/x", 0, 0, SH_TARGET_PATH, "/ux0/vs0/x",
     "ux0:/vs0/x", "/ux0", "/ux0"},

    /* ur0 is an ordinary device now: its own tmp directory is just a name on it,
     * a different place from the scratch directory, which the resolver must not
     * touch. These rows pin that the old alias is gone. */
    {NULL, "/ur0", 0, 0, SH_TARGET_DEVICE, "/ur0", "ur0:", "/ur0", "/ur0"},
    {NULL, "/ur0/tmp", 0, 0, SH_TARGET_PATH, "/ur0/tmp", "ur0:/tmp", "/ur0",
     "/ur0"},
    {NULL, "/ur0/tmp/f", 0, 0, SH_TARGET_PATH, "/ur0/tmp/f", "ur0:/tmp/f",
     "/ur0", "/ur0"},

    /* the device rules, unchanged: ".." clamps at the device root, so a relative path
     * cannot leave its device and "/" is never reached from one. */
    {NULL, "/ux0", 0, 0, SH_TARGET_DEVICE, "/ux0", "ux0:", "/ux0", "/ux0"},
    {NULL, "/ux0/..", 0, 0, SH_TARGET_DEVICE, "/ux0", "ux0:", "/ux0", "/ux0"},
    {NULL, "/ux0/../vs0/x", 0, 0, SH_TARGET_PATH, "/ux0/vs0/x", "ux0:/vs0/x",
     "/ux0", "/ux0"},
    {NULL, "/ux0/../../vs0/x", 0, 0, SH_TARGET_PATH, "/ux0/vs0/x", "ux0:/vs0/x",
     "/ux0", "/ux0"},
    {"/ux0/data", "../..", 0, 0, SH_TARGET_DEVICE, "/ux0", "ux0:", "/ux0",
     "/ux0"},
    {"/ux0/data", "../../vs0/x", 0, 0, SH_TARGET_PATH, "/ux0/vs0/x",
     "ux0:/vs0/x", "/ux0", "/ux0"},
    {NULL, "/", 0, 0, SH_TARGET_ROOT, "/", "", "", "/"},
    {NULL, "", 0, 0, SH_TARGET_PATH, "/ux0/data/home", "ux0:/data/home", "/ux0",
     "/ux0"},
    {NULL, "~", 0, 0, SH_TARGET_PATH, "/ux0/data/home", "ux0:/data/home", "/ux0",
     "/ux0"},
    {NULL, "~/x", 0, 0, SH_TARGET_PATH, "/ux0/data/home/x", "ux0:/data/home/x",
     "/ux0", "/ux0"},

    /* the names that are not there, still ENOENT: these synthetic names are all there
     * are, so a typo stays a typo rather than landing on a device. */
    {NULL, "/tmpx", -1, ENOENT, 0, "", "", "", ""},
    {NULL, "/tmpx/f", -1, ENOENT, 0, "", "", "", ""},
    {NULL, "/Tmp", -1, ENOENT, 0, "", "", "", ""},
    {NULL, "/etc/passwd", -1, ENOENT, 0, "", "", "", ""},
    {NULL, "/nosuch", -1, ENOENT, 0, "", "", "", ""},
    {"/tmp", "../nosuch", -1, ENOENT, 0, "", "", "", ""},
    {"/tmp", "../tmpx", -1, ENOENT, 0, "", "", "", ""},

    /* the pseudo-file table, still served by the same resolver, and only by its own
     * name: a file that happens to be named os-release under the scratch directory is
     * an ordinary file. */
    {NULL, "/etc/os-release", 0, 0, SH_TARGET_PSEUDO, "/etc/os-release", "", "",
     "/etc"},
    {NULL, "/etc", 0, 0, SH_TARGET_PSEUDO_DIR, "/etc", "", "", "/etc"},
    {NULL, "/tmp/etc/os-release", 0, 0, SH_TARGET_SCRATCH,
     "/tmp/etc/os-release", "", "", "/tmp"},
};

#define N_CASES (sizeof(cases) / sizeof(cases[0]))

/* AC5: before boot mounts the RAM store, /tmp is not there. Nothing may resolve
 * into it, and the failure is ENODEV, not a silent fall onto some device. */
static void check_unmounted(void)
{
    sh_fsctx_t fs;
    sh_target_t t;
    const struct {
        const char *in;
    } names[] = {{"/tmp"}, {"/tmp/f"}, {"/tmp/a/b"}};
    size_t i;

    fs.cwd = DEFAULT_CWD;
    fs.home = DEFAULT_HOME;
    if (sh_tmp_available() != 0) {
        printf("FAIL the scratch directory reports available before boot mounts it\n");
        failures++;
    }
    for (i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        errno = 0;
        if (sh_path_resolve(&fs, names[i].in, &t) == 0) {
            printf("FAIL \"%s\" resolved to %s \"%s\" with no store mounted\n",
                   names[i].in, kind_name(t.kind), t.posix);
            failures++;
        } else if (errno != ENODEV) {
            printf("FAIL \"%s\": errno %d, want ENODEV with no store mounted\n",
                   names[i].in, errno);
            failures++;
        }
    }
    /* Paths that only pass through the name are not scratch paths: two ".." land
     * on "/" and the next component decides, so the refusal names nothing here. */
    errno = 0;
    if (sh_path_resolve(&fs, "/tmp/..", &t) != 0) {
        printf("FAIL \"/tmp/..\" failed with %d while the store was down\n", errno);
        failures++;
    } else if (t.kind != SH_TARGET_ROOT) {
        printf("FAIL \"/tmp/..\" resolved to %s \"%s\", want ROOT\n",
               kind_name(t.kind), t.posix);
        failures++;
    }
}

/* Paths past the buffers: the prefix costs bytes like any component would, and a path
 * that does not fit must fail rather than hand libc a cut-off name. */
static void check_bounds(void)
{
    static const char *PREFIXES[] = {TMP_POSIX, "/ux0"};
    char long_name[SH_POSIX_PATH_MAX + 64];
    char deep[SH_POSIX_PATH_MAX * 2];
    sh_fsctx_t fs;
    sh_target_t t;
    size_t p, i;

    fs.cwd = DEFAULT_CWD;
    fs.home = DEFAULT_HOME;
    memset(long_name, 'a', sizeof(long_name) - 1);
    long_name[sizeof(long_name) - 1] = '\0';
    deep[0] = '\0';
    for (i = 0; i < 70; i++) {
        strcat(deep, "/abcdefghijklmnop");
    }

    for (p = 0; p < sizeof(PREFIXES) / sizeof(PREFIXES[0]); p++) {
        char buf[SH_POSIX_PATH_MAX * 2];

        snprintf(buf, sizeof(buf), "%s/%s", PREFIXES[p], long_name);
        errno = 0;
        if (sh_path_resolve(&fs, buf, &t) == 0) {
            printf("FAIL \"%s/aaa...\": an over-long component resolved to \"%s\"\n",
                   PREFIXES[p], t.posix);
            failures++;
        } else if (errno != ENAMETOOLONG) {
            printf("FAIL \"%s/aaa...\": errno %d, want ENAMETOOLONG\n",
                   PREFIXES[p], errno);
            failures++;
        }

        snprintf(buf, sizeof(buf), "%s%s", PREFIXES[p], deep);
        errno = 0;
        if (sh_path_resolve(&fs, buf, &t) == 0) {
            printf("FAIL \"%s/deep...\": 70 components resolved to \"%s\"\n",
                   PREFIXES[p], t.posix);
            failures++;
        } else if (errno != ENAMETOOLONG) {
            printf("FAIL \"%s/deep...\": errno %d, want ENAMETOOLONG\n",
                   PREFIXES[p], errno);
            failures++;
        }
    }
}

/* sh_path_sce() is what every libc call needs: the scratch directory has no
 * spelling, so it fails there exactly as it does for "/" and the pseudo-files. */
static void check_sce(void)
{
    sh_fsctx_t fs;
    char sce[SH_SCE_PATH_MAX];
    const struct {
        const char *in;
        int want_rc;
        int want_errno;
        const char *want;
    } wants[] = {
        {TMP_POSIX, -1, ENOTSUP, ""},
        {TMP_POSIX "/f", -1, ENOTSUP, ""},
        {"/tmp/..", -1, ENOTSUP, ""},
        {"/", -1, ENOTSUP, ""},
        {"/etc/os-release", -1, ENOTSUP, ""},
        {"/etc", -1, ENOTSUP, ""},
        {"/ux0", 0, 0, "ux0:"},
    };
    size_t i;

    fs.cwd = DEFAULT_CWD;
    fs.home = DEFAULT_HOME;
    for (i = 0; i < sizeof(wants) / sizeof(wants[0]); i++) {
        int rc;

        sce[0] = '\0';
        errno = 0;
        rc = sh_path_sce(&fs, wants[i].in, sce, sizeof(sce));
        if (rc != wants[i].want_rc) {
            printf("FAIL sh_path_sce(\"%s\"): rc %d errno %d, want rc %d errno %d\n",
                   wants[i].in, rc, errno, wants[i].want_rc, wants[i].want_errno);
            failures++;
            continue;
        }
        if (wants[i].want_rc == 0 && strcmp(sce, wants[i].want) != 0) {
            report("sh_path_sce", wants[i].in, sce, wants[i].want);
        }
    }
}

/* The model the sweep checks against: a resolver written from the rules in the header
 * rather than from the module. The tree is "/" with one child per device plus the
 * scratch name. ".." cancels the component before it except one that is the root of a
 * namespace: a device at the start of the path clamps, the scratch name cancels to
 * "/", and above "/" is a no-op. The device names and prefixes come from the table,
 * because the table is data this check is not about; the scratch name resolves to
 * nothing native, which is written out here rather than read back. */
#define M_MAX 64

static int m_tokens(char *raw, const char *tok[M_MAX])
{
    int n = 0;
    size_t r = 0;

    for (;;) {
        size_t start, len, sep;
        int ended;

        while (raw[r] == '/') {
            r++;
        }
        if (raw[r] == '\0') {
            break;
        }
        start = r;
        while (raw[r] != '\0' && raw[r] != '/') {
            r++;
        }
        sep = r;
        len = sep - start;
        ended = (raw[sep] == '\0');
        raw[sep] = '\0';
        if (len == 1 && raw[start] == '.') {
            if (ended) {
                break;
            }
            r = sep + 1;
            continue;
        }
        if (n >= M_MAX) {
            return -1;
        }
        tok[n++] = &raw[start];
        if (ended) {
            break;
        }
        r = sep + 1;
    }
    return n;
}

static const sh_device_t *m_device(const char *name)
{
    const sh_device_t *devices;
    size_t count, i;

    devices = sh_devices(&count);
    for (i = 0; i < count; i++) {
        if (strcmp(devices[i].posix + 1, name) == 0) {
            return &devices[i];
        }
    }
    return NULL;
}

static int m_is_dotdot(const char *tok)
{
    return tok[0] == '.' && tok[1] == '.' && tok[2] == '\0';
}

static int m_is_tmp(const char *tok)
{
    return strcmp(tok, TMP_NAME) == 0;
}

/* head then one "/" plus each part: "ux0:" with {data,x} is "ux0:/data/x". */
static int m_join(char *dst, size_t dstlen, const char *head,
                  const char *const *parts, int nparts)
{
    size_t p = strlen(head), i;

    if (p + 1 > dstlen) {
        return -1;
    }
    memcpy(dst, head, p + 1);
    for (i = 0; i < (size_t)nparts; i++) {
        size_t l = strlen(parts[i]);

        if (p + 1 + l + 1 > dstlen) {
            return -2;
        }
        dst[p++] = '/';
        memcpy(dst + p, parts[i], l);
        p += l;
    }
    dst[p] = '\0';
    return 0;
}

/* Resolves the absolute path raw the way the header says. Returns 0, -1 for an unknown
 * first component, -2 for anything that does not fit. */
static int m_resolve(const char *raw, char *posix, char *sce,
                     sh_target_kind_t *kind, const char **dev)
{
    char copy[SH_POSIX_PATH_MAX];
    const char *tok[M_MAX];
    const char *stack[M_MAX];
    int n = 0, i, m;

    if (strlen(raw) + 1 > sizeof(copy)) {
        return -2;
    }
    strcpy(copy, raw);
    m = m_tokens(copy, tok);
    if (m < 0) {
        return -2;
    }
    for (i = 0; i < m; i++) {
        if (m_is_dotdot(tok[i])) {
            if (n == 0) {
                continue; /* above "/" is a no-op */
            }
            if (n == 1 && !m_is_tmp(stack[0])) {
                continue; /* a device root clamps */
            }
            n--;
            continue;
        }
        if (n >= M_MAX) {
            return -2;
        }
        stack[n++] = tok[i];
    }
    if (n == 0) {
        strcpy(posix, "/");
        sce[0] = '\0';
        *kind = SH_TARGET_ROOT;
        *dev = NULL;
        return 0;
    }
    if (m_is_tmp(stack[0])) {
        /* The scratch directory: its own kind, no device, no native spelling. */
        *dev = NULL;
        *kind = SH_TARGET_SCRATCH;
        sce[0] = '\0';
    } else {
        const sh_device_t *d = m_device(stack[0]);

        if (d == NULL) {
            return -1;
        }
        *dev = d->posix;
        *kind = (n == 1) ? SH_TARGET_DEVICE : SH_TARGET_PATH;
        if (m_join(sce, SH_SCE_PATH_MAX, d->sce, stack + 1, n - 1) != 0) {
            return -2;
        }
    }
    if (m_join(posix, SH_POSIX_PATH_MAX, "", stack, n) != 0) {
        return -2;
    }
    return 0;
}

/* Every sequence of up to four components from a small alphabet, absolute and relative
 * to a device and to two places inside the scratch directory, each against the model. */
static const char *ALPHA[] = {"ux0", "ur0", "tmp", "a", ".", ".."};
#define N_ALPHA (sizeof(ALPHA) / sizeof(ALPHA[0]))
#define MAX_TOK 4
static const char *CWDS[] = {DEFAULT_CWD, "/tmp", "/tmp/a"};
#define N_MODES (int)(sizeof(CWDS) / sizeof(CWDS[0]))

static void sweep(void)
{
    long checked = 0;
    int depth;

    for (depth = 1; depth <= MAX_TOK; depth++) {
        long total = 1, t;
        int d;

        for (d = 0; d < depth; d++) {
            total *= (long)N_ALPHA;
        }
        for (t = 0; t < total; t++) {
            const char *toks[MAX_TOK];
            char joined[64];
            long v = t;
            int mode;

            for (d = depth - 1; d >= 0; d--) {
                toks[d] = ALPHA[v % (long)N_ALPHA];
                v /= (long)N_ALPHA;
            }
            joined[0] = '\0';
            for (d = 0; d < depth; d++) {
                strcat(joined, "/");
                strcat(joined, toks[d]);
            }
            for (mode = 0; mode < N_MODES; mode++) {
                sh_fsctx_t fs;
                sh_target_t got;
                char raw[SH_POSIX_PATH_MAX];
                char want_posix[SH_POSIX_PATH_MAX];
                char want_sce[SH_SCE_PATH_MAX];
                const char *want_dev = NULL;
                sh_target_kind_t want_kind = SH_TARGET_ROOT;
                int rc, mrc;

                snprintf(raw, sizeof(raw), "%s%s", CWDS[mode], joined);
                fs.cwd = CWDS[mode];
                fs.home = DEFAULT_HOME;
                mrc = m_resolve(raw, want_posix, want_sce, &want_kind, &want_dev);
                rc = sh_path_resolve(&fs, raw, &got);
                checked++;
                if (mrc == -1) {
                    if (rc == 0) {
                        printf("FAIL sweep \"%s\" from %s: resolved to %s %s, want"
                               " ENOENT\n", raw, fs.cwd, kind_name(got.kind),
                               got.posix);
                        failures++;
                    } else if (errno != ENOENT && errno != ENAMETOOLONG) {
                        printf("FAIL sweep \"%s\" from %s: errno %d, want ENOENT\n",
                               raw, fs.cwd, errno);
                        failures++;
                    }
                    continue;
                }
                if (mrc != 0) {
                    if (rc == 0) {
                        printf("FAIL sweep \"%s\" from %s: resolved to \"%s\", want"
                               " it refused\n", raw, fs.cwd, got.posix);
                        failures++;
                    } else if (errno != ENAMETOOLONG) {
                        printf("FAIL sweep \"%s\" from %s: errno %d, want"
                               " ENAMETOOLONG\n", raw, fs.cwd, errno);
                        failures++;
                    }
                    continue;
                }
                if (rc != 0) {
                    printf("FAIL sweep \"%s\" from %s: errno %d, want %s \"%s\"\n",
                           raw, fs.cwd, errno, kind_name(want_kind), want_posix);
                    failures++;
                    continue;
                }
                if (got.kind != want_kind ||
                    strcmp(got.posix, want_posix) != 0 ||
                    strcmp(got.sce, want_sce) != 0) {
                    printf("FAIL sweep \"%s\" from %s: got %s \"%s\" -> \"%s\"; want"
                           " %s \"%s\" -> \"%s\"\n", raw, fs.cwd,
                           kind_name(got.kind), got.posix, got.sce,
                           kind_name(want_kind), want_posix, want_sce);
                    failures++;
                }
                if ((want_dev == NULL) != (got.dev == NULL) ||
                    (want_dev != NULL &&
                     strcmp(got.dev->posix, want_dev) != 0)) {
                    printf("FAIL sweep \"%s\" from %s: dev %s, want %s\n", raw,
                           fs.cwd, got.dev ? got.dev->posix : "(none)",
                           want_dev ? want_dev : "(none)");
                    failures++;
                }
            }
        }
    }
    printf("sweep: %ld paths checked\n", checked);
}

/* What `devices` and `help` tell a reader about the scratch directory, and the
 * name TMPCMD and TMPDIR are set from: the POSIX name, and a note that says the
 * bytes are RAM and that a reboot forgets them. */
static void check_surface(void)
{
    const sh_tmp_t *tmp = sh_tmp();

    if (tmp == NULL) {
        printf("FAIL sh_tmp() returned NULL\n");
        failures++;
        return;
    }
    if (strcmp(tmp->posix, TMP_POSIX) != 0) {
        report("sh_tmp()->posix", "posix", tmp->posix, TMP_POSIX);
    }
    if (strstr(tmp->note, "RAM") == NULL ||
        strstr(tmp->note, "reboot") == NULL) {
        printf("FAIL the note \"%s\" says neither RAM nor reboot\n", tmp->note);
        failures++;
    }
    /* the note is printed to a person, so it names no device */
    if (strstr(tmp->note, "ur0:") != NULL) {
        printf("FAIL the note \"%s\" names the device\n", tmp->note);
        failures++;
    }
}

static void check_is_root(void)
{
    sh_fsctx_t fs;
    sh_target_t t;

    fs.cwd = DEFAULT_CWD;
    fs.home = DEFAULT_HOME;
    if (sh_path_resolve(&fs, TMP_POSIX, &t) == 0) {
        CHECK(sh_target_is_root(&t) == 1);
    } else {
        printf("FAIL %s did not resolve for is_root\n", TMP_POSIX);
        failures++;
    }
    if (sh_path_resolve(&fs, TMP_POSIX "/f", &t) == 0) {
        CHECK(sh_target_is_root(&t) == 0);
    }
    if (sh_path_resolve(&fs, "/ux0", &t) == 0) {
        CHECK(sh_target_is_root(&t) == 1);
    }
    if (sh_path_resolve(&fs, "/ur0", &t) == 0) {
        CHECK(sh_target_is_root(&t) == 1);
    }
    if (sh_path_resolve(&fs, "/ux0/data", &t) == 0) {
        CHECK(sh_target_is_root(&t) == 0);
    }
    if (sh_path_resolve(&fs, "/", &t) == 0) {
        CHECK(sh_target_is_root(&t) == 1);
    }
}

int main(int argc, char **argv)
{
    size_t i;

    (void)argc;
    (void)argv;
    check_unmounted();
    sh_tmp_set_available(1);
    if (sh_tmp_available() != 1) {
        printf("FAIL the scratch directory reports unavailable after the mount\n");
        failures++;
    }
    for (i = 0; i < N_CASES; i++) {
        run_case(&cases[i]);
    }
    check_bounds();
    check_sce();
    check_surface();
    check_is_root();
    sweep();
    if (failures != 0) {
        printf("%d check(s) failed\n", failures);
        return 1;
    }
    printf("ok\n");
    return 0;
}
