/*
 * files_edge.c - the storage, for the host (edge/host/machine.mjs).
 *
 * The files are WasmFS's, whose default backend keeps them, the directories
 * and the open files in linear memory, so that they are saved and resumed
 * with everything else. At first boot the host brings them as one pack
 * (edge/tools/pack.rb), not embedded in the module: embedded files stay in
 * the data segment besides the copy the file system makes.
 *
 * All of this is called between pumps.
 */

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <emscripten/emscripten.h>

#define PACK_MAGIC "FMRBPAK1"
#define PATH_BYTES 512

static uint32_t get_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static int write_file(const char *path, const uint8_t *data, size_t len)
{
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    size_t done = 0;
    if (fd < 0) return -1;
    while (done < len) {
        ssize_t n = write(fd, data + done, len - done);
        if (n <= 0) break;
        done += (size_t)n;
    }
    return close(fd) == 0 && done == len ? 0 : -1;
}

/* The pack: the magic, then for every entry its kind ('d' or 'f'), the length
 * of its path and of its content (u32, little endian), the path and the
 * content. A directory comes before what is in it. Returns the number of
 * entries, or -1. */
EMSCRIPTEN_KEEPALIVE int fmrb_edge_unpack(const uint8_t *p, uint32_t len)
{
    const uint8_t *end = p + len;
    char path[PATH_BYTES];
    int count = 0;

    if (len < 8 || memcmp(p, PACK_MAGIC, 8) != 0) return -1;
    p += 8;
    while (p < end) {
        if (end - p < 9) return -1;
        uint8_t kind = p[0];
        uint32_t path_len = get_u32(p + 1), size = get_u32(p + 5);
        p += 9;
        if (path_len >= sizeof(path) || path_len > (size_t)(end - p) ||
            size > (size_t)(end - p) - path_len) return -1;
        memcpy(path, p, path_len);
        path[path_len] = '\0';
        p += path_len;
        if (kind == 'd') {
            if (mkdir(path, 0777) != 0 && errno != EEXIST) return -1;
        } else if (kind != 'f' || write_file(path, p, size) != 0) {
            return -1;
        }
        p += size;
        count++;
    }
    return count;
}

/* Paths as the apps see them ("/home/a.txt"); the root is "flash", as on every
 * hosted build (fmrb_hal_file_layout.h). */
static int real_path(char *out, const char *path)
{
    int n = snprintf(out, PATH_BYTES, "flash%s", path);
    return n > 0 && n < PATH_BYTES ? 0 : -1;
}

EMSCRIPTEN_KEEPALIVE int fmrb_edge_file_size(const char *path)
{
    char real[PATH_BYTES];
    struct stat st;
    if (real_path(real, path) != 0 || stat(real, &st) != 0 || !S_ISREG(st.st_mode)) return -1;
    return (int)st.st_size;
}

EMSCRIPTEN_KEEPALIVE int fmrb_edge_file_read(const char *path, uint8_t *out, uint32_t cap)
{
    char real[PATH_BYTES];
    uint32_t done = 0;
    int fd;
    if (real_path(real, path) != 0 || (fd = open(real, O_RDONLY)) < 0) return -1;
    while (done < cap) {
        ssize_t n = read(fd, out + done, cap - done);
        if (n <= 0) break;
        done += (uint32_t)n;
    }
    close(fd);
    return (int)done;
}

EMSCRIPTEN_KEEPALIVE int fmrb_edge_file_remove(const char *path)
{
    char real[PATH_BYTES];
    return real_path(real, path) == 0 ? unlink(real) : -1;
}

typedef struct {
    char *out;
    uint32_t cap, len;
} list_t;

/* One entry, and for a directory what is in it. `path` is extended in place;
 * `root` is how much of it the apps do not see. */
static void list_entry(list_t *list, char *path, size_t len, size_t root)
{
    struct stat st;
    if (stat(path, &st) != 0) return;
    const bool is_dir = S_ISDIR(st.st_mode);
    const bool room = list->len < list->cap;
    int n = snprintf(room ? list->out + list->len : NULL, room ? list->cap - list->len : 0,
                     "%c %u %lld.%09ld %s", is_dir ? 'd' : 'f',
                     is_dir ? 0u : (unsigned)st.st_size,
                     (long long)st.st_mtim.tv_sec, st.st_mtim.tv_nsec, path + root);
    list->len += (uint32_t)n + 1;
    if (!is_dir) return;

    DIR *dir = opendir(path);
    struct dirent *e;
    if (!dir) return;
    while ((e = readdir(dir)) != NULL) {
        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0) continue;
        int added = snprintf(path + len, PATH_BYTES - len, "/%s", e->d_name);
        if (added > 0 && (size_t)added < PATH_BYTES - len) {
            list_entry(list, path, len + (size_t)added, root);
        }
        path[len] = '\0';
    }
    closedir(dir);
}

/* What is at `path` and below, a directory before what is in it: for every
 * entry "<kind> <size> <mtime> <path>" and a zero byte. Returns the bytes the
 * whole list takes; it is complete when that is not more than `cap`. */
EMSCRIPTEN_KEEPALIVE int fmrb_edge_file_list(const char *path, char *out, uint32_t cap)
{
    char real[PATH_BYTES];
    list_t list = { out, cap, 0 };
    if (real_path(real, path) != 0) return -1;
    list_entry(&list, real, strlen(real), strlen("flash"));
    return (int)list.len;
}
