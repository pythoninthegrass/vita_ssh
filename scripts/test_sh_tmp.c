#include "sh_tmp_store.h"

#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define FAILS(expr, error) \
    do { errno = 0; assert((expr) == -1); assert(errno == (error)); } while (0)

int main(void)
{
    const size_t arena_size = 128 * 1024;
    void *arena = malloc(arena_size);
    assert(arena);
    assert(sh_tmp_store_init(NULL, arena_size) == NULL);
    assert(sh_tmp_store_init(arena, 1) == NULL);
    sh_tmp_store_t *fs = sh_tmp_store_init(arena, arena_size);
    assert(fs);
    const size_t capacity = sh_tmp_store_capacity(fs);
    assert(capacity > 4096 && capacity < arena_size);
    char *data = malloc(capacity);
    char *out = malloc(capacity);
    assert(data && out);
    for (size_t i = 0; i < capacity; ++i)
        data[i] = (char)(i % 127);

    FAILS(sh_tmp_store_open(fs, "/missing/file", O_CREAT | O_WRONLY), ENOENT);
    assert(sh_tmp_store_mkdir(fs, "/dir") == 0);
    int fd = sh_tmp_store_open(fs, "/dir/file", O_CREAT | O_RDWR);
    assert(fd >= 0);
    assert(sh_tmp_store_write(fs, fd, data, capacity - 1) == (ssize_t)(capacity - 1));
    FAILS(sh_tmp_store_write(fs, fd, "ab", 2), ENOSPC);
    assert(sh_tmp_store_write(fs, fd, "z", 1) == 1);
    int reader = sh_tmp_store_open(fs, "/dir/file", O_RDONLY);
    assert(reader >= 0);
    FAILS(sh_tmp_store_write(fs, reader, "x", 1), EBADF);
    assert(sh_tmp_store_read(fs, reader, out, capacity) == (ssize_t)capacity);
    assert(memcmp(data, out, capacity - 1) == 0 && out[capacity - 1] == 'z');
    FAILS(sh_tmp_store_rmdir(fs, "/dir"), ENOTEMPTY);
    assert(sh_tmp_store_unlink(fs, "/dir/file") == 0);
    FAILS(sh_tmp_store_open(fs, "/dir/file", O_RDONLY), ENOENT);
    assert(sh_tmp_store_close(fs, fd) == 0);
    fd = sh_tmp_store_open(fs, "/dir/file", O_CREAT | O_WRONLY);
    assert(fd >= 0);
    FAILS(sh_tmp_store_write(fs, fd, "x", 1), ENOSPC);
    assert(sh_tmp_store_close(fs, reader) == 0);
    assert(sh_tmp_store_write(fs, fd, data, capacity) == (ssize_t)capacity);
    assert(sh_tmp_store_close(fs, fd) == 0);
    fd = sh_tmp_store_open(fs, "/dir/file", O_WRONLY | O_TRUNC);
    assert(fd >= 0);
    int appender = sh_tmp_store_open(fs, "/dir/file", O_WRONLY | O_APPEND);
    assert(appender >= 0);
    assert(sh_tmp_store_write(fs, appender, "a", 1) == 1);
    int other = sh_tmp_store_open(fs, "/dir/file", O_WRONLY | O_APPEND);
    assert(other >= 0);
    assert(sh_tmp_store_write(fs, other, "b", 1) == 1);
    assert(sh_tmp_store_write(fs, appender, "c", 1) == 1);
    reader = sh_tmp_store_open(fs, "/dir/file", O_RDONLY);
    assert(reader >= 0 && sh_tmp_store_read(fs, reader, out, 4) == 3);
    assert(memcmp(out, "abc", 3) == 0);
    assert(sh_tmp_store_close(fs, reader) == 0);
    assert(sh_tmp_store_close(fs, other) == 0);
    assert(sh_tmp_store_close(fs, appender) == 0);
    assert(sh_tmp_store_close(fs, fd) == 0);

    struct stat st;
    assert(sh_tmp_store_stat(fs, "/", &st) == 0 && S_ISDIR(st.st_mode));
    assert(sh_tmp_store_stat(fs, "/dir/file", &st) == 0 &&
           S_ISREG(st.st_mode) && st.st_size == 3);
    FAILS(sh_tmp_store_stat(fs, "/dir/file/child", &st), ENOTDIR);
    FAILS(sh_tmp_store_rename(fs, "/dir", "/dir/sub"), EINVAL);
    assert(sh_tmp_store_mkdir(fs, "/dest") == 0);
    assert(sh_tmp_store_rename(fs, "/dir", "/dest") == 0);
    FAILS(sh_tmp_store_stat(fs, "/dir", &st), ENOENT);
    assert(sh_tmp_store_stat(fs, "/dest/file", &st) == 0 && st.st_size == 3);
    int dir = sh_tmp_store_opendir(fs, "/dest");
    assert(dir >= 0);
    char name[SH_TMP_NAME_MAX + 1];
    assert(sh_tmp_store_readdir(fs, dir, name) == 1 && strcmp(name, "file") == 0);
    assert(sh_tmp_store_readdir(fs, dir, name) == 0);
    assert(sh_tmp_store_close(fs, dir) == 0);
    assert(sh_tmp_store_rename(fs, "/dest", "/dir") == 0);

    fd = sh_tmp_store_open(fs, "/dir/file", O_WRONLY | O_TRUNC);
    assert(fd >= 0 && sh_tmp_store_write(fs, fd, data, 4097) == 4097);
    other = sh_tmp_store_open(fs, "/dir/file", O_WRONLY | O_TRUNC);
    assert(other >= 0 && sh_tmp_store_close(fs, other) == 0);
    assert(sh_tmp_store_write(fs, fd, "z", 1) == 1);
    assert(sh_tmp_store_close(fs, fd) == 0);
    reader = sh_tmp_store_open(fs, "/dir/file", O_RDONLY);
    assert(reader >= 0 && sh_tmp_store_read(fs, reader, out, 4098) == 4098);
    for (size_t i = 0; i < 4097; ++i)
        assert(out[i] == '\0');
    assert(out[4097] == 'z');
    assert(sh_tmp_store_close(fs, reader) == 0);

    int fds[SH_TMP_HANDLE_MAX];
    for (size_t i = 0; i < SH_TMP_HANDLE_MAX; ++i) {
        fds[i] = sh_tmp_store_open(fs, "/dir/file", O_RDONLY);
        assert(fds[i] >= 0);
    }
    FAILS(sh_tmp_store_opendir(fs, "/dir"), EMFILE);
    FAILS(sh_tmp_store_open(fs, "/not-created", O_CREAT | O_WRONLY), EMFILE);
    assert(sh_tmp_store_close(fs, fds[0]) == 0);
    FAILS(sh_tmp_store_open(fs, "/not-created", O_RDONLY), ENOENT);
    fds[0] = sh_tmp_store_open(fs, "/dir/file", O_RDONLY);
    assert(fds[0] >= 0);
    for (size_t i = 0; i < SH_TMP_HANDLE_MAX; ++i)
        assert(sh_tmp_store_close(fs, fds[i]) == 0);

    /* lseek: SEEK_SET, SEEK_CUR, SEEK_END with a negative offset, refusal of a
     * seek before zero, and ESPIPE on a directory handle. */
    fd = sh_tmp_store_open(fs, "/dir/file", O_RDWR | O_TRUNC);
    assert(fd >= 0);
    assert(sh_tmp_store_write(fs, fd, "hello", 5) == 5);
    assert(sh_tmp_store_lseek(fs, fd, 1, SEEK_SET) == 1);
    assert(sh_tmp_store_lseek(fs, fd, 1, SEEK_CUR) == 2);
    assert(sh_tmp_store_lseek(fs, fd, -1, SEEK_END) == 4);
    FAILS(sh_tmp_store_lseek(fs, fd, -1, SEEK_SET), EINVAL);
    FAILS(sh_tmp_store_lseek(fs, fd, 0, 99), EINVAL);
    /* A seek past the end then a write leaves a hole that reads back as zero. */
    assert(sh_tmp_store_lseek(fs, fd, 8, SEEK_SET) == 8);
    assert(sh_tmp_store_write(fs, fd, "x", 1) == 1);
    assert(sh_tmp_store_fstat(fs, fd, &st) == 0 && st.st_size == 9 &&
           S_ISREG(st.st_mode));
    assert(sh_tmp_store_lseek(fs, fd, 0, SEEK_SET) == 0);
    char hole[16];
    assert(sh_tmp_store_read(fs, fd, hole, 9) == 9);
    assert(memcmp(hole, "hello\0\0\0x", 9) == 0);
    /* ftruncate shrinks and frees, and grows with a zero fill. */
    assert(sh_tmp_store_ftruncate(fs, fd, 2) == 0);
    assert(sh_tmp_store_fstat(fs, fd, &st) == 0 && st.st_size == 2);
    assert(sh_tmp_store_ftruncate(fs, fd, 5) == 0);
    assert(sh_tmp_store_lseek(fs, fd, 0, SEEK_SET) == 0);
    assert(sh_tmp_store_read(fs, fd, hole, 16) == 5);
    assert(memcmp(hole, "he\0\0\0", 5) == 0);
    FAILS(sh_tmp_store_ftruncate(fs, fd, -1), EINVAL);
    assert(sh_tmp_store_close(fs, fd) == 0);
    /* A read-only handle cannot truncate. */
    reader = sh_tmp_store_open(fs, "/dir/file", O_RDONLY);
    assert(reader >= 0);
    FAILS(sh_tmp_store_ftruncate(fs, reader, 0), EBADF);
    assert(sh_tmp_store_close(fs, reader) == 0);
    /* lseek and ftruncate on a directory handle: ESPIPE and EBADF. */
    dir = sh_tmp_store_opendir(fs, "/dir");
    assert(dir >= 0);
    FAILS(sh_tmp_store_lseek(fs, dir, 0, SEEK_SET), ESPIPE);
    FAILS(sh_tmp_store_ftruncate(fs, dir, 0), EBADF);
    assert(sh_tmp_store_close(fs, dir) == 0);
    /* truncate by path. */
    assert(sh_tmp_store_truncate(fs, "/dir/file", 7) == 0);
    assert(sh_tmp_store_stat(fs, "/dir/file", &st) == 0 && st.st_size == 7);
    FAILS(sh_tmp_store_truncate(fs, "/dir/none", 1), ENOENT);
    FAILS(sh_tmp_store_truncate(fs, "/dir", 1), EISDIR);
    FAILS(sh_tmp_store_truncate(fs, "/dir/file", -1), EINVAL);
    /* mtime: stat reports one, and set_mtime replaces it. */
    assert(sh_tmp_store_stat(fs, "/dir/file", &st) == 0 && st.st_mtime > 1700000000);
    assert(sh_tmp_store_set_mtime(fs, "/dir/file", 1234567) == 0);
    assert(sh_tmp_store_stat(fs, "/dir/file", &st) == 0 && st.st_mtime == 1234567);
    FAILS(sh_tmp_store_set_mtime(fs, "/nope", 1), ENOENT);
    /* usage: data bytes, entries and handles, counted apart. */
    sh_tmp_usage_t u;
    sh_tmp_store_usage(fs, &u);
    assert(u.data_total == capacity);
    assert(u.entries_used > 0 && u.entries_used <= SH_TMP_ENTRY_MAX);
    assert(u.handles_used == 0);
    size_t used_before = u.data_used;
    size_t entries_before = u.entries_used;
    assert(used_before <= capacity);
    fds[0] = sh_tmp_store_open(fs, "/usage", O_CREAT | O_WRONLY);
    assert(fds[0] >= 0);
    assert(sh_tmp_store_write(fs, fds[0], data, 2048) == 2048);
    sh_tmp_store_usage(fs, &u);
    assert(u.data_used == used_before + 2048);
    assert(u.handles_used == 1);
    assert(u.entries_used == entries_before + 1);
    assert(sh_tmp_store_close(fs, fds[0]) == 0);
    sh_tmp_store_usage(fs, &u);
    assert(u.handles_used == 0);
    assert(sh_tmp_store_unlink(fs, "/usage") == 0);
    sh_tmp_store_usage(fs, &u);
    assert(u.data_used == used_before);
    assert(u.entries_used == entries_before);

    for (unsigned i = 3; i < SH_TMP_ENTRY_MAX; ++i) {
        char name[24];
        snprintf(name, sizeof(name), "/d%u", i);
        assert(sh_tmp_store_mkdir(fs, name) == 0);
    }
    FAILS(sh_tmp_store_mkdir(fs, "/full"), ENOSPC);
    assert(sh_tmp_store_rmdir(fs, "/d3") == 0);
    assert(sh_tmp_store_mkdir(fs, "/full") == 0);
    fs = sh_tmp_store_init(arena, arena_size);
    assert(fs);
    FAILS(sh_tmp_store_open(fs, "/dir/file", O_RDONLY), ENOENT);
    assert(sh_tmp_store_mkdir(fs, "/full") == 0);

    free(out);
    free(data);
    free(arena);
    puts("scratch store: data, entry, and handle quotas and recovery passed");
    return 0;
}
