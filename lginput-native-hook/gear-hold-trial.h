#ifndef MAHTA_GEAR_HOLD_TRIAL_H
#define MAHTA_GEAR_HOLD_TRIAL_H

#include <errno.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

enum gear_hold_choice { GEAR_CANCEL, GEAR_TAP, GEAR_HOLD };
#define GEAR_HOLD_MS 550
#define GEAR_KEY_CODE 139
#define GEAR_TRIAL_SHORT "sh /var/lib/homehook/gear.sh"

/* One socket per press. Peer close without a byte cancels the pending action.
 * A byte is sent only on release. No other key or repeat resolves this timer. */
static enum gear_hold_choice gear_hold_wait(int fd, int timeout_ms) {
    struct pollfd input = { .fd = fd, .events = POLLIN };
    int result = poll(&input, 1, timeout_ms);
    if (result == 0) return GEAR_HOLD;
    if (result > 0 && (input.revents & POLLIN)) {
        char tap;
        if (recv(fd, &tap, 1, 0) == 1 && tap == '1') return GEAR_TAP;
    }
    return GEAR_CANCEL;
}

/* The timed reader may already have left. Do not deliver SIGPIPE to lginput2. */
static void gear_hold_release(int fd) {
    while (send(fd, "1", 1, MSG_NOSIGNAL) < 0 && errno == EINTR) {}
}

#endif
