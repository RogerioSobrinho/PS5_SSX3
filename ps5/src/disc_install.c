/* Install only the files identified by the build's verified PAL manifest.
 * Image-provided names are never used as destination paths. */
#include "xiso.h"
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static const struct { const char *name; uint32_t size, crc; } files[] = {
#include "pal_files.inc"
};
#define COUNT (sizeof files / sizeof files[0])
#define BLOCK (1024 * 1024)

/* The console's sandbox accepts only the widest mode (see reUndr 2's working
 * extractor, which creates folders with 0777). A narrower mode is refused. */
static char s_error[192];

static const char *failed(const char *what, const char *path)
{
    snprintf(s_error, sizeof s_error, "%s (%s, errno %d)", what, path, errno);
    return s_error;
}

static uint32_t crc_table[256];

static void init_crc(void)
{
    for (unsigned i = 0; i < 256; i++) {
        uint32_t v = i;
        for (int b = 0; b < 8; b++)
            v = (v >> 1) ^ ((v & 1) ? 0xedb88320u : 0);
        crc_table[i] = v;
    }
}

static uint32_t update_crc(uint32_t v, const unsigned char *p, size_t n)
{
    while (n--) v = crc_table[(v ^ *p++) & 255] ^ (v >> 8);
    return v;
}

/* Identify the PAL executable before writing anything. Use the same check
 * on a manually supplied file so an equal-sized wrong revision cannot boot. */
static int valid_xbe(xiso *iso, const xiso_entry *entry, int fd)
{
    unsigned char buf[16384];
    uint32_t crc = ~0u;
    init_crc();
    for (size_t pos = 0; pos < files[0].size;) {
        size_t n = files[0].size - pos;
        if (n > sizeof buf) n = sizeof buf;
        long long got = iso ? xiso_pread(iso, entry, buf, n, pos) : read(fd, buf, n);
        if (got <= 0) return 0;
        crc = update_crc(crc, buf, (size_t)got);
        pos += (size_t)got;
    }
    return ~crc == files[0].crc;
}

int disc_ready(const char *dir)
{
    char path[768];
    struct stat st;
    if (!dir || strlen(dir) > 512) return 0;
    for (size_t i = 0; i < COUNT; i++) {
        snprintf(path, sizeof path, "%s/%s", dir, files[i].name);
        if (stat(path, &st) || !S_ISREG(st.st_mode) || st.st_size != files[i].size) return 0;
    }
    snprintf(path, sizeof path, "%s/default.xbe", dir);
    int fd = open(path, O_RDONLY);
    if (fd < 0) return 0;
    int valid = valid_xbe(NULL, NULL, fd);
    close(fd);
    return valid;
}

static const char *inspect(xiso *iso, xiso_entry *entries)
{
    for (size_t i = 0; i < COUNT; i++) {
        if (!xiso_find(iso, files[i].name, &entries[i]) || entries[i].is_dir ||
            entries[i].size != files[i].size)
            return "Choose a complete European SSX 3 Xbox ISO.";
    }
    if (!valid_xbe(iso, entries, -1)) return "Check the disc region and image integrity.";
    return NULL;
}

const char *disc_check_image(const char *image)
{
    xiso_entry entries[COUNT];
    xiso *iso = xiso_open(image, NULL, 0);
    if (!iso) return "Cannot read ISO. Check the file and drive.";
    const char *error = inspect(iso, entries);
    xiso_close(iso);
    return error;
}

/* A new staging folder belongs exclusively to this attempt. */
static void discard(const char *stage)
{
    char path[768];
    for (size_t i = COUNT; i-- > 0;) {
        snprintf(path, sizeof path, "%s/%s", stage, files[i].name);
        unlink(path);
        char *slash;
        while ((slash = strrchr(path, '/')) && slash > path + strlen(stage)) {
            *slash = 0;
            rmdir(path);
        }
    }
    rmdir(stage);
}

static const char *copy_file(xiso *iso, xiso_entry *entry, size_t i,
                             const char *stage, unsigned char *buf,
                             uint64_t *done, uint64_t total, int (*progress)(int))
{
    char path[768];
    snprintf(path, sizeof path, "%s/%s", stage, files[i].name);
    for (char *p = path + strlen(stage) + 1; *p; p++) {
        if (*p != '/') continue;
        *p = 0;
        if (mkdir(path, 0777) && errno != EEXIST) { *p = '/'; return failed("Cannot create folders", path); }
        *p = '/';
    }
    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0666);
    if (fd < 0) return failed("Cannot create file", path);
    const char *error = NULL;
    uint32_t crc = ~0u;
    for (uint64_t pos = 0; pos < entry->size;) {
        size_t n = entry->size - pos > BLOCK ? BLOCK : entry->size - pos;
        if (xiso_pread(iso, entry, buf, n, pos) != (long long)n) {
            error = "Read failed. Check disc or USB";
            break;
        }
        crc = update_crc(crc, buf, n);
        size_t offset = 0;
        while (offset < n) {
            ssize_t written = write(fd, buf + offset, n - offset);
            if (written <= 0) { error = "Write failed. Check free space"; break; }
            offset += written;
        }
        if (error) break;
        pos += n;
        *done += n;
        if (!progress((int)(*done * 100 / total))) { error = "Install cancelled"; break; }
    }
    if (close(fd) && !error) error = "Write failed. Check free space";
    if (!error && ~crc != files[i].crc) error = "Checksum mismatch. Check PAL disc";
    if (error) fprintf(stderr, "[Setup] %s: %s\n", files[i].name, error);
    return error;
}

const char *disc_install(const char *image, const char *dir, int (*progress)(int))
{
    char stage[576], backup[576], why[256] = {0};
    struct stat st;
    xiso_entry entries[COUNT];
    uint64_t total = 0, done = 0;
    unsigned char *buf = NULL;
    if (!dir || strlen(dir) > 512) return "Invalid install path";
    xiso *iso = xiso_open(image, why, sizeof why);
    if (!iso) {
        fprintf(stderr, "[Setup] %s\n", why);
        return "Cannot read Xbox ISO";
    }
    const char *error = inspect(iso, entries);
    if (error) goto out;
    for (size_t i = 0; i < COUNT; i++) total += entries[i].size;
    error = "Out of memory";
    buf = malloc(BLOCK);
    if (!buf) goto out;
    error = "Cannot write to install folder";
    for (int n = 0; ; n++) {
        if (n == 100) goto out;
        snprintf(stage, sizeof stage, "%s.install-%d", dir, n);
        snprintf(backup, sizeof backup, "%s.previous-%d", dir, n);
        if (!stat(backup, &st) || errno != ENOENT) continue;
        if (!mkdir(stage, 0777)) break;
        if (errno != EEXIST) { error = failed("Cannot write to install folder", stage); goto out; }
    }
    for (size_t i = 0; i < COUNT; i++) {
        error = copy_file(iso, &entries[i], i, stage, buf, &done, total, progress);
        if (error) { discard(stage); goto out; }
    }
    /* Preserve a previous partial dump or user files. Never replace saves. */
    int moved = rename(dir, backup) == 0;
    if ((!moved && errno != ENOENT) || rename(stage, dir)) {
        if (moved && rename(backup, dir))
            fprintf(stderr, "[Setup] Previous files preserved at %s\n", backup);
        error = "Cannot activate game files";
        discard(stage);
    }
out:
    free(buf);
    xiso_close(iso);
    return error;
}
