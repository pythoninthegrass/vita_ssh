#ifndef SH_TMP_STORE_H
#define SH_TMP_STORE_H

#include <stddef.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>

#define SH_TMP_ENTRY_MAX 128 /* Includes the root. */
#define SH_TMP_HANDLE_MAX 32
#define SH_TMP_NAME_MAX 255
#define SH_TMP_DATA_BLOCKS 4096 /* 1 KiB each: 4 MiB data budget, as documented. */

typedef struct sh_tmp_store sh_tmp_store_t;

/* Bytes of arena sh_tmp_store_init() needs for a data quota of that many
 * blocks, so the caller can size one memblock to exactly fit. */
size_t sh_tmp_store_arena_bytes(size_t data_blocks);

/* Reset an aligned caller-owned arena. All store memory comes from this arena. */
sh_tmp_store_t *sh_tmp_store_init(void *arena, size_t bytes);
size_t sh_tmp_store_capacity(const sh_tmp_store_t *fs);

/* What the caller set the quotas to and how much of each is in use. The three
 * bounds are counted apart, so an ENOSPC from data says something different
 * from an ENOSPC from entries; handles report EMFILE. */
typedef struct {
  size_t data_total; /* bytes of the data quota, fixed at init */
  size_t data_used;  /* bytes held by file contents, in whole blocks */
  size_t entries_used;  /* files and directories, including the root */
  size_t entry_limit;   /* SH_TMP_ENTRY_MAX */
  size_t handles_used;  /* open files and directories */
  size_t handle_limit;  /* SH_TMP_HANDLE_MAX */
} sh_tmp_usage_t;
void sh_tmp_store_usage(const sh_tmp_store_t *fs, sh_tmp_usage_t *out);

/* Paths are normalized, absolute within the store, and do not include /tmp. */
int sh_tmp_store_mkdir(sh_tmp_store_t *fs, const char *path);
int sh_tmp_store_rmdir(sh_tmp_store_t *fs, const char *path);
int sh_tmp_store_unlink(sh_tmp_store_t *fs, const char *path);
int sh_tmp_store_stat(sh_tmp_store_t *fs, const char *path, struct stat *st);
int sh_tmp_store_rename(sh_tmp_store_t *fs, const char *from, const char *to);
int sh_tmp_store_open(sh_tmp_store_t *fs, const char *path, int flags);
int sh_tmp_store_opendir(sh_tmp_store_t *fs, const char *path);
/* Returns 1 for an entry, 0 at end, or -1 on failure; omits "." and "..". */
int sh_tmp_store_readdir(sh_tmp_store_t *fs, int handle,
                         char name[SH_TMP_NAME_MAX + 1]);
int sh_tmp_store_close(sh_tmp_store_t *fs, int handle);
ssize_t sh_tmp_store_read(sh_tmp_store_t *fs, int handle, void *buf, size_t len);
/* A write that cannot fit fails with ENOSPC without changing data or offset. */
ssize_t sh_tmp_store_write(sh_tmp_store_t *fs, int handle, const void *buf,
                           size_t len);
/* Moves the handle's offset; a seek past the end is allowed and a later write
 * zero-fills the hole. A directory handle gives ESPIPE; a negative result gives
 * EINVAL. Returns the new offset or -1. */
off_t sh_tmp_store_lseek(sh_tmp_store_t *fs, int handle, off_t offset,
                         int whence);
int sh_tmp_store_fstat(const sh_tmp_store_t *fs, int handle, struct stat *st);
/* Shrinks (freeing whole blocks) or grows with a zero fill. Growing past the
 * data quota fails ENOSPC and leaves the size alone. A read-only handle or a
 * directory handle gives EBADF; a negative length gives EINVAL. */
int sh_tmp_store_ftruncate(sh_tmp_store_t *fs, int handle, off_t len);
int sh_tmp_store_truncate(sh_tmp_store_t *fs, const char *path, off_t len);
/* Replaces the modification time stat reports, for touch. */
int sh_tmp_store_set_mtime(sh_tmp_store_t *fs, const char *path, time_t when);

#endif
