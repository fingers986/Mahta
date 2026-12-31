#include <assert.h>
#include <stdio.h>
#include "../lginput-native-hook/command-hold.h"
int main(void) {
    int pair[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, pair) == 0);
    command_hold_release(pair[0]);
    close(pair[0]);
    assert(command_hold_wait(pair[1], 50) == COMMAND_TAP);
    close(pair[1]);
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, pair) == 0);
    assert(command_hold_wait(pair[1], 15) == COMMAND_HOLD);
    close(pair[1]);
    command_hold_release(pair[0]); /* must not terminate process on release after hold */
    close(pair[0]);
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, pair) == 0);
    close(pair[0]);
    assert(command_hold_wait(pair[1], 50) == COMMAND_CANCEL);
    close(pair[1]);
    input_event_t tap[4];
    command_key_tap_events(tap, 139);
    assert(sizeof(input_event_t) == 16);
    assert(tap[0].type == EV_KEY && tap[0].code == 139 && tap[0].value == 1);
    assert(tap[1].type == EV_SYN && tap[1].value == 0);
    assert(tap[2].type == EV_KEY && tap[2].code == 139 && tap[2].value == 0);
    assert(tap[3].type == EV_SYN && tap[3].value == 0);
    assert(COMMAND_HOLD_MS == 550);
    puts("gear trial: tap, timeout, late release without SIGPIPE and cancellation passed");
    return 0;
}
