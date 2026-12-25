#include <errno.h>
#include <signal.h>
#include <stdint.h>
#include <unistd.h>

int32_t mt_write_sample(const uint8_t *bytes, size_t size) {
    if (signal(SIGPIPE, SIG_IGN) == SIG_ERR) {
        return errno;
    }
    while (size > 0) {
        ssize_t written = write(STDOUT_FILENO, bytes, size);
        if (written < 0) {
            if (errno == EINTR) {
                continue;
            }
            return errno == EPIPE ? 0 : errno;
        }
        if (written == 0) {
            return EIO;
        }
        bytes += written;
        size -= (size_t)written;
    }
    return 0;
}
