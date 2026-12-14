#include <assert.h>
#include <stdio.h>
#include "../lginput-native-hook/gear-hold-trial.h"
int main(void) {
    int pair[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, pair) == 0);
    gear_hold_release(pair[0]);
    close(pair[0]);
    assert(gear_hold_wait(pair[1], 50) == GEAR_TAP);
    close(pair[1]);
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, pair) == 0);
    assert(gear_hold_wait(pair[1], 15) == GEAR_HOLD);
    close(pair[1]);
    gear_hold_release(pair[0]); /* must not terminate process on release after hold */
    close(pair[0]);
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, pair) == 0);
    close(pair[0]);
    assert(gear_hold_wait(pair[1], 50) == GEAR_CANCEL);
    close(pair[1]);
    assert(GEAR_HOLD_MS == 550);
    puts("gear trial: tap, timeout, late release without SIGPIPE and cancellation passed");
    return 0;
}
