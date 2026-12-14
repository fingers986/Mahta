#ifndef MAHTA_COMMAND_HOLD_H
#define MAHTA_COMMAND_HOLD_H

#include <errno.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

enum command_hold_choice { COMMAND_CANCEL, COMMAND_TAP, COMMAND_HOLD };
#define COMMAND_HOLD_MS 550

/* One socket per press. Peer close without a byte cancels the pending action.
 * A byte is sent only on release. No other key or repeat resolves this timer. */
static enum command_hold_choice command_hold_wait(int fd, int timeout_ms) {
    struct pollfd input = { .fd = fd, .events = POLLIN };
    int result = poll(&input, 1, timeout_ms);
    if (result == 0) return COMMAND_HOLD;
    if (result > 0 && (input.revents & POLLIN)) {
        char tap;
        if (recv(fd, &tap, 1, 0) == 1 && tap == '1') return COMMAND_TAP;
    }
    return COMMAND_CANCEL;
}

/* The timed reader may already have left. Do not deliver SIGPIPE to lginput2. */
static void command_hold_release(int fd) {
    while (send(fd, "1", 1, MSG_NOSIGNAL) < 0 && errno == EINTR) {}
}

#endif
