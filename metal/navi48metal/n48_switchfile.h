// Opening a switch or setting file that an unprivileged user may create (under /private/tmp, /private/var/tmp, /Users/Shared).
//
// These files are read on WindowServer's own threads (the frame path and the 1 s keep-alive tick). A plain open(O_RDONLY) of a
// FIFO waits for a writer that never comes, so one `mkfifo` at such a path stopped the picture, and a FIFO under /Users/Shared
// did it again at every start. n48_switch_open never waits: O_NONBLOCK, no symbolic link as the last component, and only a
// regular file counts. Anything else reads as "the file is not there".
#pragma once
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

static inline int n48_switch_open(const char *path) {
    const int fd = open(path, O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return -1;
    struct stat st;
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) { close(fd); return -1; }
    return fd;
}
