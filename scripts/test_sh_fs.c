/* Host test for the file-operation layer. scripts/test_sh_fs.py compiles this
 * with src/sh_fs.c, src/sh_path.c and src/sh_tmp_store.c against shimmed
 * firmware headers, so the routing rule -- a /tmp name reaches only the RAM
 * store, a device name only libc with the resolver's sce string, a pseudo-file
 * only the table -- is checked on the host, and the store's bounds are reached
 * through the shape every builtin actually uses.
 *
 * The device half works on the host because a sce spelling ("ux0:/data/x") is
 * a legal relative POSIX path: the test makes directories literally named
 * "ux0:" and "ux0:/data" in its scratch cwd, so a file appearing there is
 * proof the call went to libc with the resolver's string, and a /tmp name
 * missing from the host filesystem is proof it did not go there.
 */
#include "sh_fs.h"
#include "sh_path.h"
#include "sh_tmp_store.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int failures;
static int checks;

#define CHECK(cond)                                                    \
    do {                                                               \
        checks++;                                                      \
        if (!(cond)) {                                                 \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);    \
            failures++;                                                \
        }                                                              \
    } while (0)

#define CHECK_ERRNO(cond, want)                                        \
    do {                                                               \
        int got_ = errno;                                              \
        checks++;                                                      \
        if (!(cond)) {                                                 \
            printf("FAIL %s:%d: %s (errno %d, want %d)\n", __FILE__,   \
                   __LINE__, #cond, got_, (int)(want));                \
            failures++;                                                \
        }                                                              \
    } while (0)

/* A libc fd is never negative; a scratch fd is -(64 + handle). */
static int looks_scratch(int fd)
{
    return fd <= -64 && fd >= -(64 + (int)SH_TMP_HANDLE_MAX) + 1;
}

static sh_tmp_store_t *mount_store(void)
{
    size_t bytes = sh_tmp_store_arena_bytes(SH_TMP_DATA_BLOCKS);
    void *arena = malloc(bytes);

    if (arena == NULL) {
        printf("FAIL no arena\n");
        exit(1);
    }
    sh_fs_mount(sh_tmp_store_init(arena, bytes));
    return sh_fs_store();
}

static int resolve(const sh_fsctx_t *ctx, const char *in, sh_target_t *t)
{
    memset(t, 0, sizeof(*t));
    if (sh_path_resolve(ctx, in, t) != 0) {
        printf("FAIL resolve(%s): errno %d\n", in, errno);
        failures++;
        return -1;
    }
    return 0;
}

static void scratch_target(const sh_fsctx_t *ctx, const char *rel, sh_target_t *t)
{
    char path[SH_POSIX_PATH_MAX];

    snprintf(path, sizeof(path), "/tmp%s", rel);
    if (resolve(ctx, path, t) == 0) {
        CHECK(t->kind == SH_TARGET_SCRATCH);
        CHECK(t->sce[0] == '\0'); /* no sceIo spelling exists for it */
    }
}

static void write_all(int fd, const char *text)
{
    CHECK(sh_fs_write(fd, text, strlen(text)) == (ssize_t)strlen(text));
}

/* --- scratch routing ---------------------------------------------------- */

static void test_scratch_file(sh_tmp_store_t *fs, const sh_fsctx_t *ctx)
{
    sh_target_t t, to;
    struct stat st;
    char buf[64];
    int fd;

    scratch_target(ctx, "/hello.txt", &t);

    fd = sh_fs_open(&t, O_WRONLY | O_CREAT, 0644);
    CHECK(looks_scratch(fd));
    CHECK(sh_fs_fd_is_scratch(fd));
    write_all(fd, "hello ram");
    CHECK(sh_fs_close(fd) == 0);

    /* The bytes are in the store under the store path -- "/tmp" stripped --
     * and no host file of that name exists: the write never reached libc. */
    CHECK(sh_tmp_store_stat(fs, "/hello.txt", &st) == 0);
    CHECK(st.st_size == 9);
    CHECK(lstat("hello.txt", &st) != 0);
    CHECK(lstat("ux0:/hello.txt", &st) != 0);

    fd = sh_fs_open(&t, O_RDONLY, 0);
    CHECK(looks_scratch(fd));
    memset(buf, 0, sizeof(buf));
    CHECK(sh_fs_read(fd, buf, sizeof(buf)) == 9);
    CHECK(strcmp(buf, "hello ram") == 0);
    CHECK(sh_fs_lseek(fd, 0, SEEK_SET) == 0);
    memset(buf, 0, sizeof(buf));
    CHECK(sh_fs_read(fd, buf, 5) == 5);
    CHECK(memcmp(buf, "hello", 5) == 0);
    CHECK(sh_fs_lseek(fd, 0, SEEK_END) == 9);
    CHECK(sh_fs_fstat(fd, &st) == 0 && st.st_size == 9);
    CHECK(sh_fs_close(fd) == 0);

    /* Truncate through the path, mtime through the touch surface. */
    CHECK(sh_fs_truncate(&t, 3) == 0);
    CHECK(sh_fs_stat(&t, &st) == 0 && st.st_size == 3);
    CHECK(sh_fs_set_mtime(&t, 1234567) == 0);
    CHECK(sh_fs_stat(&t, &st) == 0 && st.st_mtime == 1234567);

    /* Rename stays inside the store; the old name is gone. */
    scratch_target(ctx, "/renamed.txt", &to);
    CHECK(sh_fs_rename(&t, &to) == 0);
    CHECK(sh_fs_stat(&to, &st) == 0 && st.st_size == 3);
    CHECK(sh_fs_stat(&t, &st) == -1 && errno == ENOENT);
    CHECK(sh_fs_unlink(&to) == 0);
}

static void test_scratch_dirs(sh_tmp_store_t *fs, const sh_fsctx_t *ctx)
{
    sh_target_t dir, file, inner;
    struct stat st;
    char name[SH_TMP_NAME_MAX + 1];
    sh_fs_dir_t d;
    int fd, seen;

    scratch_target(ctx, "/d", &dir);
    CHECK(sh_fs_mkdir(&dir, 0755) == 0);
    CHECK(sh_fs_stat(&dir, &st) == 0 && S_ISDIR(st.st_mode));

    /* A child of a scratch directory is scratch, named by the adapter. */
    memset(&file, 0, sizeof(file));
    CHECK(sh_fs_child(&file, &dir, "in.txt") == 0);
    CHECK(file.kind == SH_TARGET_SCRATCH);
    CHECK(strcmp(file.posix, "/tmp/d/in.txt") == 0);
    CHECK(strcmp(sh_target_scratch_path(&file), "/d/in.txt") == 0);
    fd = sh_fs_open(&file, O_WRONLY | O_CREAT, 0644);
    CHECK(looks_scratch(fd));
    write_all(fd, "inside");
    CHECK(sh_fs_close(fd) == 0);
    CHECK(sh_tmp_store_stat(fs, "/d/in.txt", &st) == 0);
    CHECK(st.st_size == 6);
    CHECK(lstat("in.txt", &st) != 0);

    /* The store's readdir omits "." and "..", so every name a caller sees is
     * a real entry. */
    CHECK(sh_fs_opendir(&dir, &d) == 0);
    seen = 0;
    while (sh_fs_readdir(&d, name, sizeof(name)) == 1) {
        CHECK(strcmp(name, ".") != 0 && strcmp(name, "..") != 0);
        if (strcmp(name, "in.txt") == 0) {
            seen++;
        }
    }
    CHECK(seen == 1);
    CHECK(sh_fs_closedir(&d) == 0);

    /* A child of a scratch file is a path the store will refuse at open time
     * with ENOTDIR (the adapter builds names, it does not stat); a name with
     * a slash is EINVAL, because a readdir name is one component. */
    memset(&file, 0, sizeof(file));
    scratch_target(ctx, "/d/in.txt", &file);
    {
        sh_target_t kid;

        memset(&kid, 0, sizeof(kid));
        CHECK(sh_fs_child(&kid, &dir, "a/b") == -1 && errno == EINVAL);
        fd = sh_fs_open(&file, O_RDONLY, 0);
        CHECK(looks_scratch(fd));
        CHECK(sh_fs_close(fd) == 0);
        memset(&kid, 0, sizeof(kid));
        if (sh_fs_child(&kid, &file, "x") == 0) {
            CHECK(sh_fs_open(&kid, O_RDONLY, 0) == -1 && errno == ENOTDIR);
        }
    }

    /* rmdir refuses a non-empty directory, and works once it is empty. */
    CHECK(sh_fs_rmdir(&dir) == -1 && errno == ENOTEMPTY);
    scratch_target(ctx, "/d/in.txt", &inner);
    CHECK(sh_fs_unlink(&inner) == 0);
    CHECK(sh_fs_rmdir(&dir) == 0);
}

/* --- the three bounds, reached through the adapter ----------------------- */

static void test_bounds(const sh_fsctx_t *ctx)
{
    sh_target_t t;
    struct stat st;
    int fds[SH_TMP_HANDLE_MAX + 2];
    int opened = 0, i, fd;

    /* Data quota: writes fill the quota exactly, the write that cannot fit
     * fails whole with ENOSPC (AC4's "No space left on device"), and removing
     * the file frees the blocks for the next one. */
    scratch_target(ctx, "/big", &t);
    fd = sh_fs_open(&t, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    CHECK(looks_scratch(fd));
    {
        char block[1024];

        memset(block, 'x', sizeof(block));
        for (i = 0; i < SH_TMP_DATA_BLOCKS; i++) {
            if (sh_fs_write(fd, block, sizeof(block)) != (ssize_t)sizeof(block)) {
                break;
            }
        }
        CHECK(i == SH_TMP_DATA_BLOCKS);
        CHECK(sh_fs_write(fd, block, sizeof(block)) == -1);
        CHECK_ERRNO(errno == ENOSPC, ENOSPC);
        CHECK(sh_fs_write(fd, "z", 1) == -1);
        CHECK_ERRNO(errno == ENOSPC, ENOSPC);
        CHECK(sh_fs_fstat(fd, &st) == 0 && st.st_size == SH_TMP_DATA_BLOCKS * 1024);
    }
    CHECK(sh_fs_close(fd) == 0);
    CHECK(sh_fs_unlink(&t) == 0);
    fd = sh_fs_open(&t, O_WRONLY | O_CREAT, 0644);
    CHECK(looks_scratch(fd));
    write_all(fd, "room again");
    CHECK(sh_fs_close(fd) == 0);
    CHECK(sh_fs_unlink(&t) == 0);

    /* Entry quota: the table holds the root plus SH_TMP_ENTRY_MAX - 1 names,
     * the next name says ENOSPC too, and freeing one makes room. */
    for (i = 0; i < SH_TMP_ENTRY_MAX; i++) {
        char rel[32];

        snprintf(rel, sizeof(rel), "/e%d", i);
        scratch_target(ctx, rel, &t);
        fd = sh_fs_open(&t, O_WRONLY | O_CREAT, 0644);
        if (fd == -1) {
            break;
        }
        CHECK(sh_fs_close(fd) == 0);
    }
    CHECK(i == SH_TMP_ENTRY_MAX - 1); /* the root holds the last slot */
    scratch_target(ctx, "/e100000", &t);
    CHECK(sh_fs_open(&t, O_WRONLY | O_CREAT, 0644) == -1);
    CHECK_ERRNO(errno == ENOSPC, ENOSPC);
    {
        char rel[32];

        snprintf(rel, sizeof(rel), "/e%d", 0);
        scratch_target(ctx, rel, &t);
        CHECK(sh_fs_unlink(&t) == 0);
        fd = sh_fs_open(&t, O_WRONLY | O_CREAT, 0644);
        CHECK(looks_scratch(fd)); /* freeing a name made room */
        if (fd != -1) {
            CHECK(sh_fs_close(fd) == 0);
        }
        CHECK(sh_fs_unlink(&t) == 0);
    }
    for (i = 1; i < SH_TMP_ENTRY_MAX - 1; i++) {
        char rel[32];

        snprintf(rel, sizeof(rel), "/e%d", i);
        scratch_target(ctx, rel, &t);
        CHECK(sh_fs_unlink(&t) == 0);
    }

    /* Handle quota: the store shares one table between files and directories,
     * so SH_TMP_HANDLE_MAX opens succeed and the next says "Too many open
     * files"; closing one makes room again. */
    scratch_target(ctx, "/h", &t);
    fd = sh_fs_open(&t, O_WRONLY | O_CREAT, 0644);
    CHECK(looks_scratch(fd));
    CHECK(sh_fs_close(fd) == 0);
    for (i = 0; i < SH_TMP_HANDLE_MAX + 2; i++) {
        fds[i] = sh_fs_open(&t, O_RDONLY, 0);
        if (fds[i] == -1) {
            break;
        }
        opened++;
    }
    CHECK(opened == SH_TMP_HANDLE_MAX);
    CHECK(fds[opened] == -1);
    CHECK_ERRNO(errno == EMFILE, EMFILE);
    CHECK(sh_fs_close(fds[0]) == 0);
    fd = sh_fs_open(&t, O_RDONLY, 0);
    CHECK(looks_scratch(fd));
    if (fd != -1) {
        CHECK(sh_fs_close(fd) == 0);
    }
    for (i = 1; i < opened; i++) {
        CHECK(sh_fs_close(fds[i]) == 0);
    }
    CHECK(sh_fs_unlink(&t) == 0);
}

/* A rename that would cross the RAM/device boundary is EXDEV, not a silent
 * copy, in both directions. */
static void test_cross_boundary(const sh_fsctx_t *ctx)
{
    sh_target_t mem, disk;

    scratch_target(ctx, "/across", &mem);
    if (resolve(ctx, "/ux0/data/across", &disk) != 0) {
        return;
    }
    CHECK(sh_fs_rename(&mem, &disk) == -1 && errno == EXDEV);
    CHECK(sh_fs_rename(&disk, &mem) == -1 && errno == EXDEV);
}

/* --- device routing ------------------------------------------------------- */

static void test_device(const sh_fsctx_t *ctx)
{
    sh_target_t file, other;
    struct stat st;
    char buf[32];
    int fd;

    /* The cwd holds directories literally named "ux0:" and its child "data",
     * so the resolver's sce string is a real host path and its use is proof
     * the device branch handed libc exactly that string. */
    if (resolve(ctx, "/ux0/data/ondevice.txt", &file) != 0) {
        return;
    }
    CHECK(file.kind == SH_TARGET_PATH);
    CHECK(strcmp(file.sce, "ux0:/data/ondevice.txt") == 0);

    fd = sh_fs_open(&file, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    CHECK(fd >= 0); /* a real libc fd */
    CHECK(!sh_fs_fd_is_scratch(fd));
    write_all(fd, "on device");
    CHECK(sh_fs_close(fd) == 0);
    CHECK(lstat("ux0:/data/ondevice.txt", &st) == 0 && st.st_size == 9);

    fd = sh_fs_open(&file, O_RDONLY, 0);
    CHECK(fd >= 0);
    memset(buf, 0, sizeof(buf));
    CHECK(sh_fs_read(fd, buf, sizeof(buf)) == 9);
    CHECK(strcmp(buf, "on device") == 0);
    CHECK(sh_fs_lseek(fd, 0, SEEK_END) == 9);
    CHECK(sh_fs_close(fd) == 0);

    memset(&other, 0, sizeof(other));
    if (resolve(ctx, "/ux0/data/moved.txt", &other) == 0) {
        CHECK(sh_fs_rename(&file, &other) == 0);
        CHECK(lstat("ux0:/data/ondevice.txt", &st) != 0);
        CHECK(lstat("ux0:/data/moved.txt", &st) == 0);
        CHECK(sh_fs_unlink(&other) == 0);
    }

    /* An over-long child is refused whole, not truncated into another path. */
    {
        char *longname = malloc(SH_POSIX_PATH_MAX + 64);
        sh_target_t dir, kid;

        longname[0] = '\0';
        memset(longname, 'x', SH_POSIX_PATH_MAX + 63);
        longname[SH_POSIX_PATH_MAX + 63] = '\0';
        if (resolve(ctx, "/ux0/data", &dir) == 0) {
            memset(&kid, 0, sizeof(kid));
            CHECK(sh_fs_child(&kid, &dir, longname) == -1 && errno == ENAMETOOLONG);
        }
        free(longname);
    }
}

/* --- pseudo-files and the synthetic root ----------------------------------- */

static void test_pseudo(const sh_fsctx_t *ctx)
{
    sh_target_t osr, root;
    struct stat st;
    char buf[512];
    sh_fs_dir_t d;
    int fd, total = 0, n;

    if (resolve(ctx, "/etc/os-release", &osr) != 0) {
        return;
    }
    CHECK(osr.kind == SH_TARGET_PSEUDO);
    CHECK(osr.sce[0] == '\0');

    CHECK(sh_fs_stat(&osr, &st) == 0 && st.st_size > 0);
    CHECK(S_ISREG(st.st_mode));
    fd = sh_fs_open(&osr, O_RDONLY, 0);
    CHECK(fd != -1 && !sh_fs_fd_is_scratch(fd));
    CHECK(sh_fs_lseek(fd, 0, SEEK_SET) == 0);
    memset(buf, 0, sizeof(buf));
    while ((n = (int)sh_fs_read(fd, buf + total, sizeof(buf) - 1 - (size_t)total)) > 0) {
        total += n;
    }
    CHECK(n == 0);
    CHECK(total == (int)st.st_size);
    CHECK(strncmp(buf, "NAME=", 5) == 0); /* the shim's rendering, whole */
    CHECK(sh_fs_lseek(fd, 0, SEEK_END) == (off_t)st.st_size);
    CHECK(sh_fs_close(fd) == 0);

    /* A pseudo-file is read-only through every surface. */
    CHECK(sh_fs_open(&osr, O_WRONLY, 0) == -1 && errno == EACCES);
    CHECK(sh_fs_truncate(&osr, 0) == -1 && errno == EACCES);
    CHECK(sh_fs_set_mtime(&osr, 1) == -1 && errno == EACCES);

    /* The synthetic root is a listing, not a directory: stat synthesizes,
     * open and opendir refuse, and no walk reaches through it. */
    if (resolve(ctx, "/", &root) != 0) {
        return;
    }
    CHECK(root.kind == SH_TARGET_ROOT);
    CHECK(sh_fs_stat(&root, &st) == 0 && S_ISDIR(st.st_mode));
    CHECK(sh_fs_open(&root, O_RDONLY, 0) == -1 && errno == EISDIR);
    CHECK(sh_fs_opendir(&root, &d) == -1 && errno == ENOTSUP);
    {
        sh_target_t kid;

        memset(&kid, 0, sizeof(kid));
        CHECK(sh_fs_child(&kid, &root, "anything") == -1 && errno == ENOTDIR);
    }
}

/* --- the unmounted store ---------------------------------------------------- */

static void test_unmounted(const sh_fsctx_t *ctx)
{
    sh_target_t t;

    /* With no store mounted the resolver refuses every /tmp name with ENODEV
     * rather than letting it land on a device. */
    sh_fs_mount(NULL);
    CHECK(sh_fs_store() == NULL);
    memset(&t, 0, sizeof(t));
    CHECK(sh_path_resolve(ctx, "/tmp/x", &t) == -1 && errno == ENODEV);
    memset(&t, 0, sizeof(t));
    CHECK(sh_path_resolve(ctx, "/tmp", &t) == -1 && errno == ENODEV);
}

int main(void)
{
    sh_fsctx_t ctx;
    sh_tmp_store_t *fs;
    char tmpdir[] = "sh_fs_test_XXXXXX";
    static const char *cwd = "/ux0/data";
    static const char *home = "/ux0/data";

    if (!mkdtemp(tmpdir) || chdir(tmpdir)) {
        printf("FAIL cannot make a scratch cwd\n");
        return 1;
    }
    /* The device half's stand-in: directories literally named "ux0:" and its
     * child "data", which is where "ux0:/data/x" lands in this cwd. */
    if (mkdir("ux0:", 0755) != 0 || mkdir("ux0:/data", 0755) != 0) {
        printf("FAIL cannot make the device stand-in\n");
        return 1;
    }

    ctx.cwd = cwd;
    ctx.home = home;

    test_unmounted(&ctx);
    fs = mount_store();
    CHECK(fs != NULL);
    test_scratch_file(fs, &ctx);
    test_scratch_dirs(fs, &ctx);
    test_bounds(&ctx);
    test_cross_boundary(&ctx);
    test_device(&ctx);
    test_pseudo(&ctx);

    printf(failures == 0 ? "PASS: %d checks\n" : "FAIL: %d of %d checks failed\n",
           failures == 0 ? checks : failures, checks);
    return failures ? 1 : 0;
}
