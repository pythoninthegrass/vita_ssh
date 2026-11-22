/*
 * The file-operation layer: one shape for device, scratch and pseudo targets.
 * See include/sh_fs.h for the rules this file is the only place allowed to
 * implement. Nothing here blocks, sleeps, or walks: those are the callers'
 * bounded loops, and they must use these calls rather than libc so a /tmp name
 * never reaches sceIo and a device name never reaches the RAM store.
 */
#include "sh_fs.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/time.h>
#include <unistd.h>

/* NAME_MAX only arrives through <sys/param.h> on this toolchain. */
#ifndef NAME_MAX
#define NAME_MAX 255
#endif

/* The store, set by boot. A scratch target cannot exist while it is NULL --
 * sh_path_resolve refuses with ENODEV -- so every scratch branch here that
 * finds NULL is racing only against the unmount on the way out, and ENODEV is
 * the honest answer either way. One poll loop runs everything; nothing locks. */
static sh_tmp_store_t *g_store;

void sh_fs_mount(sh_tmp_store_t *fs)
{
    g_store = fs;
    sh_tmp_set_available(fs != NULL);
}

sh_tmp_store_t *sh_fs_store(void)
{
    return g_store;
}

/*
 * fd encoding. A libc fd is itself and is never negative. A pseudo-file fd is
 * the slot's own encoding from sh_path.c (-(slot+2), so -2..-(PSEUDO_SLOTS+1)).
 * A scratch fd starts at -(64 + handle) with handle 0..SH_TMP_HANDLE_MAX-1, so
 * -64..-95: the two negative ranges cannot overlap, and neither can collide
 * with a real fd, which the Vita's sceIo table never pushes that low.
 */
#define PSEUDO_SLOTS 8
#define SCRATCH_FD_BIAS 64

typedef struct {
    const sh_pseudo_t *file;
    size_t off;
} pseudo_slot_t;

static pseudo_slot_t pseudo_slots[PSEUDO_SLOTS];

static int pseudo_open(const sh_pseudo_t *file)
{
    int i;

    for (i = 0; i < PSEUDO_SLOTS; i++) {
        if (pseudo_slots[i].file == NULL) {
            pseudo_slots[i].file = file;
            pseudo_slots[i].off = 0;
            return sh_pseudo_fd_encode(i);
        }
    }
    errno = EMFILE;
    return -1;
}

/* The scratch handle an fd names, or -1 when it names none. */
static int scratch_fd_handle(int fd)
{
    int h;

    if (fd > -SCRATCH_FD_BIAS) {
        return -1;
    }
    h = -fd - SCRATCH_FD_BIAS;
    return (h < SH_TMP_HANDLE_MAX) ? h : -1;
}

static int scratch_fd_encode(int handle)
{
    return -(SCRATCH_FD_BIAS + handle);
}

static int pseudo_fd_slot(int fd)
{
    int i;

    if (scratch_fd_handle(fd) >= 0) {
        return -1; /* sh_pseudo_fd_slot answers for every fd <= -2 */
    }
    i = sh_pseudo_fd_slot(fd);
    return (i >= 0 && i < PSEUDO_SLOTS && pseudo_slots[i].file != NULL) ? i : -1;
}

static int scratch_store_or_fail(void)
{
    if (g_store == NULL) {
        errno = ENODEV;
        return -1;
    }
    return 0;
}

static int fail_name_long(void)
{
    errno = ENAMETOOLONG;
    return -1;
}

int sh_fs_stat(const sh_target_t *t, struct stat *st)
{
    switch (t->kind) {
    case SH_TARGET_ROOT:
    case SH_TARGET_PSEUDO_DIR:
        memset(st, 0, sizeof(*st));
        st->st_mode = (mode_t)(S_IFDIR | 0555);
        return 0;
    case SH_TARGET_PSEUDO:
        /* A synthetic regular file; no mtime, since the clock says nothing about it. */
        memset(st, 0, sizeof(*st));
        st->st_mode = (mode_t)(S_IFREG | t->pseudo->mode);
        st->st_size = (off_t)t->pseudo->size;
        return 0;
    case SH_TARGET_SCRATCH:
        if (scratch_store_or_fail() != 0) {
            return -1;
        }
        return sh_tmp_store_stat(g_store, sh_target_scratch_path(t), st);
    default:
        return stat(t->sce, st);
    }
}

int sh_fs_open(const sh_target_t *t, int flags, mode_t mode)
{
    switch (t->kind) {
    case SH_TARGET_ROOT:
    case SH_TARGET_PSEUDO_DIR:
        errno = EISDIR;
        return -1;
    case SH_TARGET_PSEUDO:
        if ((flags & O_ACCMODE) != O_RDONLY) {
            errno = EACCES;
            return -1;
        }
        return pseudo_open(t->pseudo);
    case SH_TARGET_SCRATCH:
        {
            int h;

            if (scratch_store_or_fail() != 0) {
                return -1;
            }
            /* The store reports one mode for every file; there is nothing to
             * apply a creation mode to, so `mode` only travels this far. */
            h = sh_tmp_store_open(g_store, sh_target_scratch_path(t), flags);

            return (h < 0) ? -1 : scratch_fd_encode(h);
        }
    default:
        return open(t->sce, flags, mode);
    }
}

ssize_t sh_fs_read(int fd, void *buf, size_t len)
{
    int h = scratch_fd_handle(fd);
    int i;

    if (h >= 0) {
        if (scratch_store_or_fail() != 0) {
            return -1;
        }
        return sh_tmp_store_read(g_store, h, buf, len);
    }
    i = pseudo_fd_slot(fd);
    if (i >= 0) {
        pseudo_slot_t *slot = &pseudo_slots[i];
        size_t left = slot->file->size - slot->off;
        size_t n = (len < left) ? len : left;

        memcpy(buf, slot->file->contents + slot->off, n);
        slot->off += n;
        return (ssize_t)n;
    }
    if (fd <= -2) {
        errno = EBADF; /* named a slot that was never opened or is closed */
        return -1;
    }
    return read(fd, buf, len);
}

ssize_t sh_fs_write(int fd, const void *buf, size_t len)
{
    int h = scratch_fd_handle(fd);

    if (h >= 0) {
        if (scratch_store_or_fail() != 0) {
            return -1;
        }
        return sh_tmp_store_write(g_store, h, buf, len);
    }
    if (fd <= -2) {
        errno = EACCES; /* a pseudo-file is read-only; a stale fd fails too */
        return -1;
    }
    return write(fd, buf, len);
}

off_t sh_fs_lseek(int fd, off_t offset, int whence)
{
    int h = scratch_fd_handle(fd);
    int i;

    if (h >= 0) {
        if (scratch_store_or_fail() != 0) {
            return -1;
        }
        return sh_tmp_store_lseek(g_store, h, offset, whence);
    }
    i = pseudo_fd_slot(fd);
    if (i >= 0) {
        pseudo_slot_t *slot = &pseudo_slots[i];
        off_t base;

        switch (whence) {
        case SEEK_SET:
            base = 0;
            break;
        case SEEK_CUR:
            base = (off_t)slot->off;
            break;
        case SEEK_END:
            base = (off_t)slot->file->size;
            break;
        default:
            errno = EINVAL;
            return -1;
        }
        if (base + offset < 0) {
            errno = EINVAL;
            return -1;
        }
        /* Past the end is allowed, as for a file: the next read gives 0. */
        slot->off = (size_t)(base + offset);
        return (off_t)slot->off;
    }
    if (fd <= -2) {
        errno = EBADF;
        return -1;
    }
    return lseek(fd, offset, whence);
}

int sh_fs_fstat(int fd, struct stat *st)
{
    int h = scratch_fd_handle(fd);

    if (h >= 0) {
        if (scratch_store_or_fail() != 0) {
            return -1;
        }
        return sh_tmp_store_fstat(g_store, h, st);
    }
    if (fd <= -2) {
        memset(st, 0, sizeof(*st));
        st->st_mode = (mode_t)(S_IFREG | 0444);
        return 0; /* a pseudo fd has no more to say than the table already does */
    }
    return fstat(fd, st);
}

int sh_fs_ftruncate(int fd, off_t len)
{
    int h = scratch_fd_handle(fd);

    if (h >= 0) {
        if (scratch_store_or_fail() != 0) {
            return -1;
        }
        return sh_tmp_store_ftruncate(g_store, h, len);
    }
    if (fd <= -2) {
        errno = EACCES;
        return -1;
    }
    return ftruncate(fd, len);
}

int sh_fs_truncate(const sh_target_t *t, off_t len)
{
    if (t->kind == SH_TARGET_SCRATCH) {
        if (scratch_store_or_fail() != 0) {
            return -1;
        }
        return sh_tmp_store_truncate(g_store, sh_target_scratch_path(t), len);
    }
    if (t->kind == SH_TARGET_PSEUDO || t->kind == SH_TARGET_PSEUDO_DIR ||
        t->kind == SH_TARGET_ROOT) {
        errno = EACCES;
        return -1;
    }
    return truncate(t->sce, len);
}

int sh_fs_set_mtime(const sh_target_t *t, time_t when)
{
    if (t->kind == SH_TARGET_SCRATCH) {
        if (scratch_store_or_fail() != 0) {
            return -1;
        }
        return sh_tmp_store_set_mtime(g_store, sh_target_scratch_path(t), when);
    }
    if (t->kind == SH_TARGET_PSEUDO || t->kind == SH_TARGET_PSEUDO_DIR ||
        t->kind == SH_TARGET_ROOT) {
        errno = EACCES;
        return -1;
    }
    {
        struct timeval times[2];

        times[0].tv_sec = times[1].tv_sec = when;
        times[0].tv_usec = times[1].tv_usec = 0;
        return utimes(t->sce, times);
    }
}

int sh_fs_close(int fd)
{
    int h = scratch_fd_handle(fd);

    if (h >= 0) {
        if (scratch_store_or_fail() != 0) {
            return -1;
        }
        return sh_tmp_store_close(g_store, h);
    }
    if (fd <= -2) {
        int i = sh_pseudo_fd_slot(fd);

        if (i >= 0 && i < PSEUDO_SLOTS) {
            pseudo_slots[i].file = NULL;
            return 0;
        }
        errno = EBADF;
        return -1;
    }
    return close(fd);
}

int sh_fs_opendir(const sh_target_t *t, sh_fs_dir_t *dir)
{
    dir->real = NULL;
    dir->scratch = -1;
    switch (t->kind) {
    case SH_TARGET_ROOT:
        errno = ENOTSUP; /* not a directory: `ls /` prints the device table */
        return -1;
    case SH_TARGET_PSEUDO:
        errno = ENOTDIR;
        return -1;
    case SH_TARGET_PSEUDO_DIR:
        errno = ENOTSUP; /* `ls /etc` answers from the pseudo table, not a walk */
        return -1;
    case SH_TARGET_SCRATCH:
        {
            int h;

            if (scratch_store_or_fail() != 0) {
                return -1;
            }
            h = sh_tmp_store_opendir(g_store, sh_target_scratch_path(t));
            if (h < 0) {
                return -1;
            }
            dir->scratch = h;
            return 0;
        }
    default:
        dir->real = opendir(t->sce);
        if (dir->real == NULL) {
            return -1;
        }
        return 0;
    }
}

int sh_fs_readdir(sh_fs_dir_t *dir, char *name, size_t namelen)
{
    if (namelen < NAME_MAX + 1) {
        errno = EINVAL;
        return -1;
    }
    if (dir->scratch >= 0) {
        if (scratch_store_or_fail() != 0) {
            return -1;
        }
        return sh_tmp_store_readdir(g_store, dir->scratch, name);
    }
    if (dir->real != NULL) {
        struct dirent *ent = readdir((DIR *)dir->real);

        if (ent == NULL) {
            return 0; /* newlib's readdir answers NULL at the end, errno untouched */
        }
        if (strlen(ent->d_name) + 1 > namelen) {
            errno = ENAMETOOLONG;
            return -1;
        }
        strcpy(name, ent->d_name);
        return 1;
    }
    errno = EBADF;
    return -1;
}

int sh_fs_closedir(sh_fs_dir_t *dir)
{
    if (dir->scratch >= 0) {
        int rc;

        if (scratch_store_or_fail() != 0) {
            return -1;
        }
        rc = sh_tmp_store_close(g_store, dir->scratch);
        dir->scratch = -1;
        return rc;
    }
    if (dir->real != NULL) {
        int rc = closedir((DIR *)dir->real);

        dir->real = NULL;
        return rc;
    }
    errno = EBADF;
    return -1;
}

int sh_fs_child(sh_target_t *out, const sh_target_t *dir, const char *name)
{
    sh_target_t t;

    if (dir->kind == SH_TARGET_ROOT || dir->kind == SH_TARGET_PSEUDO ||
        dir->kind == SH_TARGET_PSEUDO_DIR) {
        errno = ENOTDIR; /* no walk reaches these; `ls /` and /etc print tables */
        return -1;
    }
    if (name[0] == '\0' || strchr(name, '/') != NULL) {
        errno = EINVAL; /* a readdir name is one component; a slash means a bug */
        return -1;
    }
    t = *dir;
    if (sh_join(t.posix, sizeof(t.posix), dir->posix, name) != 0) {
        return fail_name_long();
    }
    if (t.kind == SH_TARGET_SCRATCH) {
        *out = t;
        return 0;
    }
    t.kind = SH_TARGET_PATH;
    if (sh_join(t.sce, sizeof(t.sce), dir->sce, name) != 0) {
        return fail_name_long();
    }
    *out = t;
    return 0;
}

int sh_fs_fd_is_scratch(int fd)
{
    return scratch_fd_handle(fd) >= 0;
}

int sh_fs_mkdir(const sh_target_t *t, mode_t mode)
{
    if (t->kind == SH_TARGET_SCRATCH) {
        if (scratch_store_or_fail() != 0) {
            return -1;
        }
        return sh_tmp_store_mkdir(g_store, sh_target_scratch_path(t));
    }
    if (t->kind != SH_TARGET_DEVICE && t->kind != SH_TARGET_PATH) {
        errno = EACCES;
        return -1;
    }
    return mkdir(t->sce, mode);
}

int sh_fs_rmdir(const sh_target_t *t)
{
    if (t->kind == SH_TARGET_SCRATCH) {
        if (scratch_store_or_fail() != 0) {
            return -1;
        }
        return sh_tmp_store_rmdir(g_store, sh_target_scratch_path(t));
    }
    if (t->kind != SH_TARGET_DEVICE && t->kind != SH_TARGET_PATH) {
        errno = EACCES;
        return -1;
    }
    return rmdir(t->sce);
}

int sh_fs_unlink(const sh_target_t *t)
{
    if (t->kind == SH_TARGET_SCRATCH) {
        if (scratch_store_or_fail() != 0) {
            return -1;
        }
        return sh_tmp_store_unlink(g_store, sh_target_scratch_path(t));
    }
    if (t->kind != SH_TARGET_DEVICE && t->kind != SH_TARGET_PATH) {
        errno = EACCES;
        return -1;
    }
    return unlink(t->sce);
}

int sh_fs_rename(const sh_target_t *from, const sh_target_t *to)
{
    if (from->kind == SH_TARGET_SCRATCH || to->kind == SH_TARGET_SCRATCH) {
        if (from->kind != to->kind) {
            errno = EXDEV; /* RAM to a device is a copy, and this is rename */
            return -1;
        }
        if (scratch_store_or_fail() != 0) {
            return -1;
        }
        return sh_tmp_store_rename(g_store, sh_target_scratch_path(from),
                                   sh_target_scratch_path(to));
    }
    if (from->kind != SH_TARGET_DEVICE && from->kind != SH_TARGET_PATH) {
        errno = EACCES;
        return -1;
    }
    if (to->kind != SH_TARGET_DEVICE && to->kind != SH_TARGET_PATH) {
        errno = EACCES;
        return -1;
    }
    return rename(from->sce, to->sce);
}
