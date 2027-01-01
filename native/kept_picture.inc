// Only the directory up to the newline is ours. Hold it while resolving each name beneath it. Neither a link
// nor replacing a directory while we are looking may lead to a file elsewhere.
#include <fcntl.h>
#include <string.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef PICTURE_LIMIT
#define PICTURE_LIMIT (4 << 20)
#endif

static int kept_picture(const char *name, size_t *size) {
    const char *split = strchr(name, '\n');
    if (!split || name[0] != '/' || !split[1]) return -1;
    char *dir = strndup(name, (size_t)(split - name));
    if (!dir) return -1;
    int fd = open(dir, O_DIRECTORY | O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    free(dir);
    const char *p = split + 1;
    while (fd >= 0) {
        const char *end = strchr(p, '/');
        size_t len = end ? (size_t)(end - p) : strlen(p);
        char *part = strndup(p, len);
        int next = -1;
        if (part && len && strcmp(part, ".") && strcmp(part, ".."))
            next = openat(fd, part, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK | (end ? O_DIRECTORY : 0));
        free(part);
        close(fd);
        fd = next;
        if (!end) break;
        p = end + 1;
    }
    if (fd < 0) return -1;
    struct stat st;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_nlink != 1 || st.st_size <= 0 || st.st_size > PICTURE_LIMIT) {
        close(fd);
        return -1;
    }
    *size = (size_t)st.st_size;
    return fd;
}
