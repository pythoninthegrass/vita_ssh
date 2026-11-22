#ifndef SH_FS_H
#define SH_FS_H

/*
 * The file-operation layer above the path layer.
 *
 * sh_path.c turns a name into an sh_target_t; this file is the only place that
 * turns a target into an operation. Every builtin, redirect and completion walk
 * goes through it, because a target's bytes live in one of three places:
 *
 *   - a device, reached through libc, which newlib maps onto sceIo*;
 *   - the RAM scratch store (/tmp), reached through src/sh_tmp_store.c;
 *   - a pseudo-file table (/etc/os-release), held in memory here.
 *
 * A scratch target has no sceIo spelling -- sh_path_sce() refuses it -- so
 * nothing may call libc with it, and a device target has no store spelling.
 * Keeping both routes behind one set of calls is what lets a builtin hold one
 * shape for "/ux0/data/x" and "/tmp/x".
 *
 * fds and directory handles are ints owned by this file: a libc fd is itself,
 * a pseudo-file fd and a scratch fd are negative codes that only sh_fs_read,
 * sh_fs_write and sh_fs_close understand, and nothing else may hold or pass
 * them to libc.
 */

#include <fcntl.h>
#include <stddef.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>

#include "sh_path.h"
#include "sh_tmp_store.h"

/* Boot calls this with the initialized store, or NULL to unmount it; it drives
 * sh_tmp_set_available(), so resolve and the operations agree on whether /tmp
 * exists. The arena belongs to the caller. */
void sh_fs_mount(sh_tmp_store_t *fs);

/* The mounted store, or NULL. For the callers that report usage (df /tmp). */
sh_tmp_store_t *sh_fs_store(void);

/* stat a target: synthesized for the synthetic kinds, the store for a scratch
 * target, libc's stat on t->sce otherwise. */
int sh_fs_stat(const sh_target_t *t, struct stat *st);

/* Open flags are the O_* codes; the store understands RDONLY/RDWR/WRONLY,
 * CREAT, EXCL, TRUNC and APPEND. mode is the creation mode, ignored unless
 * O_CREAT. A pseudo-file opens read-only or fails EACCES.
 * Returns an fd for sh_fs_read/write/lseek/ftruncate/fstat/close, or -1 on
 * failure (scratch and pseudo fds are negative but never -1, so check == -1). */
int sh_fs_open(const sh_target_t *t, int flags, mode_t mode);

ssize_t sh_fs_read(int fd, void *buf, size_t len);
ssize_t sh_fs_write(int fd, const void *buf, size_t len);
off_t sh_fs_lseek(int fd, off_t offset, int whence);
int sh_fs_fstat(int fd, struct stat *st);
int sh_fs_ftruncate(int fd, off_t len);
int sh_fs_truncate(const sh_target_t *t, off_t len);
/* touch: set the modification time, creating nothing. */
int sh_fs_set_mtime(const sh_target_t *t, time_t when);
int sh_fs_close(int fd);

/* A directory handle: one of the two representations, tagged. Callers use it
 * through sh_fs_opendir/readdir/closedir only, never by reading the fields. */
typedef struct {
  void *real;   /* DIR * for a device directory, NULL for a store one */
  int scratch;  /* store handle for a /tmp directory, -1 for a device one */
} sh_fs_dir_t;

int sh_fs_opendir(const sh_target_t *t, sh_fs_dir_t *dir);
/* Copies the next entry name into name (NUL-terminated); returns 1 for an
 * entry, 0 at the end, -1 on failure. "." and ".." are never returned. */
int sh_fs_readdir(sh_fs_dir_t *dir, char *name, size_t namelen);
int sh_fs_closedir(sh_fs_dir_t *dir);

/* The entry named by dir + "/" + name, without a filesystem call: the walk
 * buffers builtins already hold are targets, not strings, so a child is made
 * by appending the component to both spellings. Fails ENOTDIR for a child of a
 * pseudo-file or the root, ENAMETOOLONG for an over-long result. */
int sh_fs_child(sh_target_t *out, const sh_target_t *dir, const char *name);

/* True when fd names a scratch handle: a caller that decides "regular file"
 * from `fd >= 0` would read a scratch fd as no-file at all. */
int sh_fs_fd_is_scratch(int fd);

int sh_fs_mkdir(const sh_target_t *t, mode_t mode);
int sh_fs_rmdir(const sh_target_t *t);
int sh_fs_unlink(const sh_target_t *t);
/* A rename across the scratch/device boundary fails EXDEV: there is no atomic
 * route between RAM and a device, and a builtin that silently copied would be
 * lying about what happened. */
int sh_fs_rename(const sh_target_t *from, const sh_target_t *to);

#endif /* SH_FS_H */
