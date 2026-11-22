#include "sh_tmp_store.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define BLOCK_BYTES 1024u

typedef struct {
    int next; /* Block indexes are one-based; zero ends a chain. */
    unsigned char data[BLOCK_BYTES];
} block_t;

typedef struct {
    char name[SH_TMP_NAME_MAX + 1]; /* Empty when unlinked or at the root. */
    size_t size;
    time_t mtime;
    int parent, first, last, refs;
    int used, dir;
} entry_t;

typedef struct {
    size_t offset;
    int entry; /* Zero without dir marks a free handle. */
    int flags, dir;
} handle_t;

struct sh_tmp_store {
    entry_t entries[SH_TMP_ENTRY_MAX];
    handle_t handles[SH_TMP_HANDLE_MAX];
    size_t blocks_total, blocks_free;
    int free_head;
    block_t blocks[];
};

static int fail(int error)
{
    errno = error;
    return -1;
}

size_t sh_tmp_store_arena_bytes(size_t data_blocks)
{
    return sizeof(sh_tmp_store_t) + data_blocks * sizeof(block_t);
}

sh_tmp_store_t *sh_tmp_store_init(void *arena, size_t bytes)
{
    sh_tmp_store_t *fs = arena;
    if (!arena || (uintptr_t)arena % _Alignof(sh_tmp_store_t) ||
        bytes < sizeof(*fs) + sizeof(block_t) || bytes > INT_MAX) {
        errno = EINVAL;
        return NULL;
    }
    memset(fs, 0, sizeof(*fs));
    fs->entries[0].used = fs->entries[0].dir = 1;
    fs->entries[0].mtime = time(NULL);
    fs->blocks_total = (bytes - sizeof(*fs)) / sizeof(block_t);
    fs->blocks_free = fs->blocks_total;
    fs->free_head = 1;
    for (size_t i = 0; i < fs->blocks_total; ++i)
        fs->blocks[i].next = i + 1 == fs->blocks_total ? 0 : (int)i + 2;
    return fs;
}

void sh_tmp_store_usage(const sh_tmp_store_t *fs, sh_tmp_usage_t *out)
{
    size_t i, entries = 0, handles = 0;

    for (i = 0; i < SH_TMP_ENTRY_MAX; ++i)
        if (fs->entries[i].used)
            ++entries;
    for (i = 0; i < SH_TMP_HANDLE_MAX; ++i)
        if (fs->handles[i].entry || fs->handles[i].dir)
            ++handles;
    out->data_total = fs->blocks_total * BLOCK_BYTES;
    out->data_used = (fs->blocks_total - fs->blocks_free) * BLOCK_BYTES;
    out->entries_used = entries;
    out->entry_limit = SH_TMP_ENTRY_MAX;
    out->handles_used = handles;
    out->handle_limit = SH_TMP_HANDLE_MAX;
}

size_t sh_tmp_store_capacity(const sh_tmp_store_t *fs)
{
    return fs->blocks_total * BLOCK_BYTES;
}

static int child(const sh_tmp_store_t *fs, int parent, const char *name, size_t len)
{
    for (int i = 1; i < SH_TMP_ENTRY_MAX; ++i) {
        const entry_t *e = &fs->entries[i];
        if (e->name[0] && e->parent == parent && strlen(e->name) == len &&
            memcmp(e->name, name, len) == 0)
            return i;
    }
    return -1;
}

/* A missing final component is distinct from an invalid or missing parent. */
static int resolve(const sh_tmp_store_t *fs, const char *path, int *entry,
                   int *parent, const char **name)
{
    if (!fs)
        return fail(ENODEV);
    if (!path || *path != '/')
        return fail(EINVAL);
    int at = 0;
    for (const char *p = path + 1; *p;) {
        const char *slash = strchr(p, '/');
        size_t len = slash ? (size_t)(slash - p) : strlen(p);
        if (!len || (len == 1 && p[0] == '.') ||
            (len == 2 && p[0] == '.' && p[1] == '.'))
            return fail(EINVAL);
        if (len > SH_TMP_NAME_MAX)
            return fail(ENAMETOOLONG);
        if (!fs->entries[at].dir)
            return fail(ENOTDIR);
        int next = child(fs, at, p, len);
        if (!slash) {
            *entry = next;
            *parent = at;
            *name = p;
            return 0;
        }
        if (next < 0)
            return fail(ENOENT);
        if (!slash[1])
            return fail(EINVAL);
        at = next;
        p = slash + 1;
    }
    *entry = 0;
    *parent = 0;
    *name = "";
    return 0;
}

static int create(sh_tmp_store_t *fs, int parent, const char *name, int dir)
{
    for (int i = 1; i < SH_TMP_ENTRY_MAX; ++i) {
        entry_t *e = &fs->entries[i];
        if (!e->used) {
            *e = (entry_t){.used = 1, .parent = parent, .dir = dir, .mtime = time(NULL)};
            strcpy(e->name, name);
            return i;
        }
    }
    return fail(ENOSPC);
}

static void truncate_entry(sh_tmp_store_t *fs, entry_t *e)
{
    e->mtime = time(NULL);
    for (int b = e->first; b;) {
        int next = fs->blocks[b - 1].next;
        fs->blocks[b - 1].next = fs->free_head;
        fs->free_head = b;
        ++fs->blocks_free;
        b = next;
    }
    e->size = 0;
    e->first = e->last = 0;
}

static void collect(sh_tmp_store_t *fs, entry_t *e)
{
    if (e != fs->entries && !e->name[0] && !e->refs) {
        truncate_entry(fs, e);
        e->used = 0;
    }
}

int sh_tmp_store_mkdir(sh_tmp_store_t *fs, const char *path)
{
    int entry, parent;
    const char *name;
    if (resolve(fs, path, &entry, &parent, &name) < 0)
        return -1;
    if (entry >= 0)
        return fail(EEXIST);
    return create(fs, parent, name, 1) < 0 ? -1 : 0;
}

static int remove_entry(sh_tmp_store_t *fs, const char *path, int dir)
{
    int entry, parent;
    const char *name;
    if (resolve(fs, path, &entry, &parent, &name) < 0)
        return -1;
    if (entry < 0)
        return fail(ENOENT);
    entry_t *e = &fs->entries[entry];
    if (e->dir != dir)
        return fail(dir ? ENOTDIR : EISDIR);
    if (entry == 0)
        return fail(EBUSY);
    if (dir) {
        for (int i = 1; i < SH_TMP_ENTRY_MAX; ++i)
            if (fs->entries[i].name[0] && fs->entries[i].parent == entry)
                return fail(ENOTEMPTY);
    }
    e->name[0] = '\0';
    collect(fs, e);
    return 0;
}

int sh_tmp_store_rmdir(sh_tmp_store_t *fs, const char *path)
{
    return remove_entry(fs, path, 1);
}

int sh_tmp_store_unlink(sh_tmp_store_t *fs, const char *path)
{
    return remove_entry(fs, path, 0);
}

static int lookup(sh_tmp_store_t *fs, const char *path)
{
    int entry, parent;
    const char *name;
    if (resolve(fs, path, &entry, &parent, &name) < 0)
        return -1;
    return entry >= 0 ? entry : fail(ENOENT);
}

static void stat_entry(const sh_tmp_store_t *fs, int entry, struct stat *st)
{
    const entry_t *e = &fs->entries[entry];
    memset(st, 0, sizeof(*st));
    st->st_mode = e->dir ? S_IFDIR | 0755 : S_IFREG | 0644;
    st->st_size = (off_t)e->size;
    st->st_nlink = 1;
    st->st_mtime = e->mtime;
    st->st_atime = e->mtime;
    st->st_ctime = e->mtime;
}

int sh_tmp_store_stat(sh_tmp_store_t *fs, const char *path, struct stat *st)
{
    int entry = lookup(fs, path);
    if (entry < 0)
        return -1;
    stat_entry(fs, entry, st);
    return 0;
}

int sh_tmp_store_rename(sh_tmp_store_t *fs, const char *from, const char *to)
{
    int src = lookup(fs, from), dst, parent;
    const char *name;
    if (src < 0 || resolve(fs, to, &dst, &parent, &name) < 0)
        return -1;
    if (src == 0 || dst == 0)
        return fail(EBUSY);
    if (src == dst)
        return 0;
    entry_t *e = &fs->entries[src];
    for (int i = parent; i != 0; i = fs->entries[i].parent)
        if (i == src)
            return fail(EINVAL);
    if (dst >= 0 && remove_entry(fs, to, e->dir) < 0)
        return -1;
    e->parent = parent;
    strcpy(e->name, name);
    return 0;
}

static int free_handle(const sh_tmp_store_t *fs)
{
    for (int h = 0; h < SH_TMP_HANDLE_MAX; ++h)
        if (!fs->handles[h].entry && !fs->handles[h].dir)
            return h;
    return fail(EMFILE);
}

int sh_tmp_store_open(sh_tmp_store_t *fs, const char *path, int flags)
{
    int entry, parent;
    const char *name;
    if (resolve(fs, path, &entry, &parent, &name) < 0)
        return -1;
    if (entry < 0 && !(flags & O_CREAT))
        return fail(ENOENT);
    if (entry >= 0 && (flags & O_CREAT) && (flags & O_EXCL))
        return fail(EEXIST);
    if (entry >= 0 && fs->entries[entry].dir)
        return fail(EISDIR);
    int h = free_handle(fs);
    if (h < 0)
        return -1;
    if (entry < 0) {
        entry = create(fs, parent, name, 0);
        if (entry < 0)
            return -1;
    }
    entry_t *e = &fs->entries[entry];
    if ((flags & O_TRUNC) && (flags & O_ACCMODE) != O_RDONLY)
        truncate_entry(fs, e);
    ++e->refs;
    fs->handles[h] = (handle_t){.entry = entry, .flags = flags};
    return h;
}

static handle_t *get_handle(sh_tmp_store_t *fs, int h)
{
    if (!fs || h < 0 || h >= SH_TMP_HANDLE_MAX ||
        (!fs->handles[h].entry && !fs->handles[h].dir)) {
        errno = EBADF;
        return NULL;
    }
    return &fs->handles[h];
}

int sh_tmp_store_opendir(sh_tmp_store_t *fs, const char *path)
{
    int entry = lookup(fs, path);
    if (entry < 0)
        return -1;
    if (!fs->entries[entry].dir)
        return fail(ENOTDIR);
    int h = free_handle(fs);
    if (h < 0)
        return -1;
    ++fs->entries[entry].refs;
    fs->handles[h] = (handle_t){.entry = entry, .dir = 1, .offset = 1};
    return h;
}

int sh_tmp_store_readdir(sh_tmp_store_t *fs, int handle,
                         char name[SH_TMP_NAME_MAX + 1])
{
    handle_t *h = get_handle(fs, handle);
    if (!h || !h->dir)
        return fail(EBADF);
    while (h->offset < SH_TMP_ENTRY_MAX) {
        const entry_t *e = &fs->entries[h->offset++];
        if (e->name[0] && e->parent == h->entry) {
            strcpy(name, e->name);
            return 1;
        }
    }
    return 0;
}

int sh_tmp_store_close(sh_tmp_store_t *fs, int handle)
{
    handle_t *h = get_handle(fs, handle);
    if (!h)
        return -1;
    entry_t *e = &fs->entries[h->entry];
    *h = (handle_t){0};
    --e->refs;
    collect(fs, e);
    return 0;
}

static size_t blocks_for(size_t bytes)
{
    return bytes / BLOCK_BYTES + (bytes % BLOCK_BYTES != 0);
}

static void transfer(sh_tmp_store_t *fs, const entry_t *e, size_t offset,
                     void *out, const void *in, size_t len)
{
    int b = e->first;
    for (size_t i = 0; i < offset / BLOCK_BYTES; ++i)
        b = fs->blocks[b - 1].next;
    size_t start = offset % BLOCK_BYTES;
    for (size_t done = 0; done < len;) {
        block_t *block = &fs->blocks[b - 1];
        size_t n = BLOCK_BYTES - start;
        if (n > len - done)
            n = len - done;
        if (in)
            memcpy(block->data + start, (const char *)in + done, n);
        else if (out)
            memcpy((char *)out + done, block->data + start, n);
        else
            memset(block->data + start, 0, n);
        done += n;
        start = 0;
        b = block->next;
    }
}

ssize_t sh_tmp_store_read(sh_tmp_store_t *fs, int handle, void *buf, size_t len)
{
    handle_t *h = get_handle(fs, handle);
    if (!h || h->dir || (h->flags & O_ACCMODE) == O_WRONLY)
        return fail(EBADF);
    const entry_t *e = &fs->entries[h->entry];
    if (h->offset >= e->size || !len)
        return 0;
    if (len > e->size - h->offset)
        len = e->size - h->offset;
    transfer(fs, e, h->offset, buf, NULL, len);
    h->offset += len;
    return (ssize_t)len;
}

ssize_t sh_tmp_store_write(sh_tmp_store_t *fs, int handle, const void *buf,
                           size_t len)
{
    handle_t *h = get_handle(fs, handle);
    if (!h || h->dir || (h->flags & O_ACCMODE) == O_RDONLY)
        return fail(EBADF);
    if (!len)
        return 0;
    entry_t *e = &fs->entries[h->entry];
    size_t offset = h->flags & O_APPEND ? e->size : h->offset;
    size_t capacity = sh_tmp_store_capacity(fs);
    if (offset > capacity || len > capacity - offset)
        return fail(ENOSPC);
    size_t end = offset + len;
    size_t held = blocks_for(e->size);
    size_t need = blocks_for(end);
    if (need > held && need - held > fs->blocks_free)
        return fail(ENOSPC);
    for (size_t i = held; i < need; ++i) {
        int b = fs->free_head;
        fs->free_head = fs->blocks[b - 1].next;
        --fs->blocks_free;
        fs->blocks[b - 1].next = 0;
        if (e->last)
            fs->blocks[e->last - 1].next = b;
        else
            e->first = b;
        e->last = b;
    }
    /* A different handle may have truncated the file behind this offset. */
    if (offset > e->size)
        transfer(fs, e, e->size, NULL, NULL, offset - e->size);
    transfer(fs, e, offset, NULL, buf, len);
    if (end > e->size)
        e->size = end;
    e->mtime = time(NULL);
    h->offset = end;
    return (ssize_t)len;
}

off_t sh_tmp_store_lseek(sh_tmp_store_t *fs, int handle, off_t offset,
                         int whence)
{
    handle_t *h = get_handle(fs, handle);
    if (!h)
        return -1;
    if (h->dir)
        return fail(ESPIPE);
    off_t base;
    switch (whence) {
    case SEEK_SET:
        base = 0;
        break;
    case SEEK_CUR:
        base = (off_t)h->offset;
        break;
    case SEEK_END:
        base = (off_t)fs->entries[h->entry].size;
        break;
    default:
        return fail(EINVAL);
    }
    if (offset > 0 && base > INT64_MAX - offset)
        return fail(EINVAL);
    off_t at = base + offset;
    if (at < 0)
        return fail(EINVAL);
    h->offset = (size_t)at;
    return at;
}

int sh_tmp_store_fstat(const sh_tmp_store_t *fs, int handle, struct stat *st)
{
    if (!fs || handle < 0 || handle >= SH_TMP_HANDLE_MAX ||
        (!fs->handles[handle].entry && !fs->handles[handle].dir)) {
        return fail(EBADF);
    }
    stat_entry(fs, fs->handles[handle].entry, st);
    return 0;
}

/* Shrinks (releasing whole blocks) or grows (zero-filling) to an exact size.
 * A growth the data quota cannot cover fails ENOSPC and leaves the size alone. */
static int truncate_to(sh_tmp_store_t *fs, entry_t *e, size_t len)
{
    size_t capacity = sh_tmp_store_capacity(fs);
    if (len > capacity)
        return fail(ENOSPC);
    size_t held = blocks_for(e->size), need = blocks_for(len);
    if (need > held && need - held > fs->blocks_free)
        return fail(ENOSPC);
    if (need < held) {
        int prev = 0, b = e->first;
        for (size_t i = 0; i < need; ++i) {
            prev = b;
            b = fs->blocks[b - 1].next;
        }
        for (; b;) {
            int next = fs->blocks[b - 1].next;
            fs->blocks[b - 1].next = fs->free_head;
            fs->free_head = b;
            ++fs->blocks_free;
            b = next;
        }
        if (need)
            fs->blocks[prev - 1].next = 0;
        e->first = need ? e->first : 0;
        e->last = need ? prev : 0;
    } else if (need > held) {
        for (size_t i = held; i < need; ++i) {
            int b = fs->free_head;
            fs->free_head = fs->blocks[b - 1].next;
            --fs->blocks_free;
            fs->blocks[b - 1].next = 0;
            if (e->last)
                fs->blocks[e->last - 1].next = b;
            else
                e->first = b;
            e->last = b;
        }
    }
    if (len > e->size)
        transfer(fs, e, e->size, NULL, NULL, len - e->size);
    e->size = len;
    e->mtime = time(NULL);
    return 0;
}

int sh_tmp_store_ftruncate(sh_tmp_store_t *fs, int handle, off_t len)
{
    handle_t *h = get_handle(fs, handle);
    if (!h || h->dir)
        return fail(EBADF);
    if ((h->flags & O_ACCMODE) == O_RDONLY)
        return fail(EBADF);
    if (len < 0)
        return fail(EINVAL);
    return truncate_to(fs, &fs->entries[h->entry], (size_t)len);
}

int sh_tmp_store_truncate(sh_tmp_store_t *fs, const char *path, off_t len)
{
    int entry = lookup(fs, path);
    if (entry < 0)
        return -1;
    if (fs->entries[entry].dir)
        return fail(EISDIR);
    if (len < 0)
        return fail(EINVAL);
    return truncate_to(fs, &fs->entries[entry], (size_t)len);
}

int sh_tmp_store_set_mtime(sh_tmp_store_t *fs, const char *path, time_t when)
{
    int entry = lookup(fs, path);
    if (entry < 0)
        return -1;
    fs->entries[entry].mtime = when;
    return 0;
}
