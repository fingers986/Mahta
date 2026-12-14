/*
 * lginput-hook.c
 * LD_PRELOAD hook for lginput2 on webOS 24 (9.x)
 *
 * Build:
 *   arm-linux-gnueabi-gcc -shared -fPIC -O2 -o lginput-hook.so lginput-hook.c \
 *       -nostartfiles -march=armv7-a \
 *       -Wl,--dynamic-linker=/lib/ld-linux.so.3
 *
 * Config: /home/root/.config/lginputhook/keybinds.json
 * {
 *   "1037": {"action": "disable"},
 *   "1038": {"action": "launch", "id": "youtube.leanback.v4"},
 *   "1042": {"action": "replace", "keycode": 102},
 *   "hold_bindings": {"1042": {"action": "disable"}},
 *   "reload": "1"
 * }
 * Actions: disable, replace, launch, exec (requires enable_commands and a trusted file).
 *
 * Revert:
 *   rm /var/systemd/system/env/lginput2.env && systemctl restart lginput2
 */

#include <stdarg.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <linux/stat.h>
#include "bindings.h"
#include "command-hold.h"

/* ------------------------------------------------------------------ */
/* Raw ARM syscalls — zero glibc version dependencies                   */
/* ------------------------------------------------------------------ */
static ssize_t raw_write(int fd, const void *buf, size_t count) {
    register int        r0 __asm__("r0") = fd;
    register const void *r1 __asm__("r1") = buf;
    register size_t     r2 __asm__("r2") = count;
    register int        r7 __asm__("r7") = __NR_write;
    register ssize_t   res __asm__("r0");
    __asm__ __volatile__("swi #0"
        : "=r"(res) : "r"(r0),"r"(r1),"r"(r2),"r"(r7) : "memory");
    return res;
}

static int raw_fork(void) {
    register int r7 __asm__("r7") = __NR_fork;
    register int res __asm__("r0");
    __asm__ __volatile__("swi #0" : "=r"(res) : "r"(r7) : "memory");
    return res;
}

static int raw_execve(const char *path, char *const argv[], char *const envp[]) {
    register const char      *r0 __asm__("r0") = path;
    register char *const     *r1 __asm__("r1") = argv;
    register char *const     *r2 __asm__("r2") = envp;
    register int              r7 __asm__("r7") = __NR_execve;
    register int             res __asm__("r0");
    __asm__ __volatile__("swi #0"
        : "=r"(res) : "r"(r0),"r"(r1),"r"(r2),"r"(r7) : "memory");
    return res;
}

static void raw_exit(int code) {
    register int r0 __asm__("r0") = code;
    register int r7 __asm__("r7") = __NR_exit;
    __asm__ __volatile__("swi #0" : : "r"(r0),"r"(r7) : "memory");
}

/* statx on the open descriptor, avoiding newer glibc symbols. */
static int config_stat(int fd, struct statx *result) {
#ifdef __NR_statx
    register int r0 __asm__("r0") = fd;
    register const char *r1 __asm__("r1") = "";
    register int r2 __asm__("r2") = 0x1000; /* AT_EMPTY_PATH */
    register int r3 __asm__("r3") = STATX_BASIC_STATS;
    register struct statx *r4 __asm__("r4") = result;
    register int r7 __asm__("r7") = __NR_statx;
    register int ret __asm__("r0");
    __asm__ __volatile__("swi #0"
        : "=r"(ret) : "r"(r0),"r"(r1),"r"(r2),"r"(r3),"r"(r4),"r"(r7) : "memory");
    return ret;
#else
    (void)fd;
    (void)result;
    return -1;
#endif
}

/* ------------------------------------------------------------------ */
/* input_event (16 bytes on 32-bit ARM)                                 */
/* ------------------------------------------------------------------ */
#define EV_REL 0x02

/* EV_REL sub-codes: pointer motion vs. scroll wheel are separable */
#define REL_X      0x00
#define REL_Y      0x01
#define REL_HWHEEL 0x06
#define REL_WHEEL  0x08

/* EV_KEY codes the remote emits to show/hide the pointer cursor */
#define KEY_CURSOR_SHOW 1198
#define KEY_CURSOR_HIDE 1199

/*
 * Pointer/scroll suppression is OFF by default and controlled at runtime by
 * two flags in keybinds.json:
 *     "disable_pointer": true   -> drop cursor motion (REL_X / REL_Y)
 *     "disable_scroll":  true   -> drop scroll wheel  (REL_WHEEL / REL_HWHEEL)
 * With neither set (the default after a fresh install), nothing is suppressed.
 */

#define CONFIG_PATH "/home/root/.config/lginputhook/keybinds.json"
#define LOG_PATH    "/tmp/lginput-hook-native.log"
#define MAX_FDS 64
#define MAX_CONFIG (256 * 1024)

/* ------------------------------------------------------------------ */
/* State                                                                */
/* ------------------------------------------------------------------ */
static keybind_t g_keybinds[MAX_KEYBINDS];
static int       g_keybind_count   = 0;
static int       g_disable_pointer = 0;   /* runtime flag from config */
static int       g_disable_scroll  = 0;   /* runtime flag from config */
static int       g_commands_enabled = 0;
static long      g_config_size     = -1;
static int       g_meta_valid      = 0;
static struct statx g_config_meta;
static char      g_config_buf[MAX_CONFIG];
static int       g_log_fd          = -1;
static int       g_uinput_fds[MAX_FDS];
static int       g_uinput_fd_count = 0;

static ssize_t (*real_write)(int, const void *, size_t) = NULL;

/* ------------------------------------------------------------------ */
/* Logging                                                              */
/* ------------------------------------------------------------------ */
static void hook_log(const char *msg) {
    if (g_log_fd < 0)
        g_log_fd = open(LOG_PATH, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (g_log_fd < 0) return;
    raw_write(g_log_fd, msg, strlen(msg));
    raw_write(g_log_fd, "\n", 1);
}

static void log_int(const char *prefix, int val) {
    char buf[80]; int n = 0;
    while (prefix[n]) { buf[n] = prefix[n]; n++; }
    char tmp[16]; int ti = 0, v = val < 0 ? -val : val;
    if (val < 0) buf[n++] = '-';
    if (v == 0) { buf[n++] = '0'; }
    else { while (v > 0) { tmp[ti++] = '0' + v % 10; v /= 10; }
           for (int i = ti-1; i >= 0; i--) buf[n++] = tmp[i]; }
    buf[n++] = '\n';
    if (g_log_fd < 0)
        g_log_fd = open(LOG_PATH, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (g_log_fd >= 0) raw_write(g_log_fd, buf, n);
}

/* ------------------------------------------------------------------ */
/* App launcher — forks and runs luna-send without any glibc popen     */
/* ------------------------------------------------------------------ */
static void launch_app(const char *app_id) {
    /* Build luna-send command string */
    static char cmd[512];
    static char arg_payload[256];

    /* payload: {"id":"<app_id>"} */
    int i = 0, j = 0;
    const char *pre  = "{\"id\":\"";
    const char *post = "\"}";
    while (pre[j])  arg_payload[i++] = pre[j++];
    j = 0;
    while (app_id[j] && i < 240) arg_payload[i++] = app_id[j++];
    j = 0;
    while (post[j]) arg_payload[i++] = post[j++];
    arg_payload[i] = '\0';

    log_int("[hook] launching app, keycode triggered launch", 0);
    hook_log(arg_payload);

    /* fork + execve luna-send */
    int pid = raw_fork();
    if (pid == 0) {
        /* child */
        char *argv[] = {
            "/usr/bin/luna-send",
            "-n", "1",
            "luna://com.webos.applicationManager/launch",
            arg_payload,
            (char *)0
        };
        char *envp[] = { (char *)0 };
        raw_execve("/usr/bin/luna-send", argv, envp);
        raw_exit(1); /* execve failed */
    }
    /* parent returns immediately — child runs in background */
}

static int reap_launcher(int launcher) {
    int status;
    for (;;) {
        register int r0 __asm__("r0") = launcher;
        register int *r1 __asm__("r1") = &status;
        register int r2 __asm__("r2") = 0;
        register int r3 __asm__("r3") = 0;
        register int r7 __asm__("r7") = __NR_wait4;
        register int ret __asm__("r0");
        __asm__ __volatile__("swi #0"
            : "=r"(ret) : "r"(r0),"r"(r1),"r"(r2),"r"(r3),"r"(r7) : "memory");
        if (ret != -4) return ret == launcher && WIFEXITED(status) && WEXITSTATUS(status) == 0;
    }
}

/* Called only for a physical press and a trusted, explicitly enabled binding.
 * Reap the short-lived launcher; the command never holds up the input loop. */
static void run_command(const char *command) {
    int launcher = raw_fork();
    if (launcher < 0) return;
    if (launcher == 0) {
        int runner = raw_fork();
        if (runner != 0) raw_exit(runner < 0 ? 1 : 0);
        int nullfd = open("/dev/null", O_RDWR);
        if (nullfd < 0) raw_exit(1);
        for (int fd = 0; fd < 3; ++fd)
            if (dup2(nullfd, fd) < 0) raw_exit(1);
        if (nullfd > 2) close(nullfd);
        if (g_log_fd > 2) close(g_log_fd);
        for (int i = 0; i < g_uinput_fd_count; ++i)
            if (g_uinput_fds[i] > 2) close(g_uinput_fds[i]);
        char *argv[] = { "sh", "-c", (char *)command, NULL };
        char *envp[] = { "HOME=/home/root", "PATH=/usr/sbin:/usr/bin:/sbin:/bin", NULL };
        raw_execve("/bin/sh", argv, envp);
        raw_exit(1);
    }
    (void)reap_launcher(launcher);
}
/* At most one outstanding command gesture per (uinput device, key).
 * A config reload and an input-service stop close the peer without firing. */
#define MAX_COMMAND_GESTURES 8
typedef struct { int used, input_fd, keycode, socket; } command_gesture_t;
static command_gesture_t g_gestures[MAX_COMMAND_GESTURES];

static void cancel_gestures(int await_release) {
    for (int i = 0; i < MAX_COMMAND_GESTURES; ++i) {
        if (!g_gestures[i].used) continue;
        if (g_gestures[i].socket >= 0) close(g_gestures[i].socket);
        g_gestures[i].socket = -1;
        if (!await_release) g_gestures[i].used = 0;
    }
}

/* A deferred replacement sends one complete tap, not a synthetic held key.
 * Keep the frames together on the actual device that produced the press. */
static void send_key_tap(int fd, uint16_t code) {
    input_event_t tap[4];
    command_key_tap_events(tap, code);
    (void)raw_write(fd, tap, sizeof(tap));
}

static int start_gesture(int input_fd, const keybind_t *binding, int commands) {
    int pair[2];
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, pair) < 0)
        return -1;
    int launcher = raw_fork();
    if (launcher == 0) {
        close(pair[0]);
        // Do not retain another gesture's writer in a timer worker.
        cancel_gestures(0);
        int runner = raw_fork();
        if (runner != 0) raw_exit(runner < 0 ? 1 : 0);
        for (int i = 0; i < g_uinput_fd_count; ++i) {
            int fd = g_uinput_fds[i];
            if (fd > 2 && fd != input_fd && fd != pair[1]) close(fd);
        }
        enum command_hold_choice result = command_hold_wait(pair[1], COMMAND_HOLD_MS);
        close(pair[1]);
        if (result != COMMAND_CANCEL) {
            int held = result == COMMAND_HOLD;
            const key_action_t *action = held ? &binding->hold : &binding->press;
            int kind = action_enabled(action, commands) ? action->action : ACTION_PASS;
            log_int(held ? "[hook] HOLD key=" : "[hook] TAP key=", binding->keycode);
            if (!held && kind == ACTION_PASS) send_key_tap(input_fd, (uint16_t)binding->keycode);
            if (kind == ACTION_REPLACE) send_key_tap(input_fd, (uint16_t)action->replace_code);
            if (input_fd > 2) close(input_fd);
            if (kind == ACTION_LAUNCH) launch_app(action->app_id);
            if (kind == ACTION_EXEC) run_command(action->command);
        } else if (input_fd > 2) close(input_fd);
        raw_exit(0);
    }
    close(pair[1]);
    if (launcher < 0 || !reap_launcher(launcher)) {
        close(pair[0]);
        return -1;
    }
    return pair[0];
}

static int finish_gesture(int fd, int code, int value) {
    for (int i = 0; i < MAX_COMMAND_GESTURES; ++i) {
        command_gesture_t *g = &g_gestures[i];
        if (!g->used || g->input_fd != fd || g->keycode != code) continue;
        if (value == 0) {
            if (g->socket >= 0) {
                command_hold_release(g->socket);
                close(g->socket);
            }
            g->used = 0;
        }
        return 1; // repeats and a second press never start another timer
    }
    return 0;
}

static int arm_gesture(int fd, const keybind_t *binding) {
    for (int i = 0; i < MAX_COMMAND_GESTURES; ++i) {
        if (g_gestures[i].used) continue;
        int endpoint = start_gesture(fd, binding, g_commands_enabled);
        if (endpoint >= 0) {
            g_gestures[i] = (command_gesture_t){1, fd, binding->keycode, endpoint};
            return 1;
        }
        break;
    }
    log_int("[hook] no hold timer for key; using Press: ", binding->keycode);
    return 0;
}

static int same_file(const struct statx *a, const struct statx *b) {
    return a->stx_ino == b->stx_ino && a->stx_dev_major == b->stx_dev_major &&
        a->stx_dev_minor == b->stx_dev_minor && a->stx_size == b->stx_size &&
        a->stx_mode == b->stx_mode && a->stx_uid == b->stx_uid &&
        a->stx_ctime.tv_sec == b->stx_ctime.tv_sec && a->stx_ctime.tv_nsec == b->stx_ctime.tv_nsec &&
        a->stx_mtime.tv_sec == b->stx_mtime.tv_sec && a->stx_mtime.tv_nsec == b->stx_mtime.tv_nsec;
}

static void clear_config(void) {
    // A canceled press was swallowed, so its physical release must not
    // reach the TV even if the new configuration no longer binds that key.
    cancel_gestures(1);
    g_keybind_count = g_disable_pointer = g_disable_scroll = g_commands_enabled = 0;
}

static void reload_config(void) {
    int fd = open(CONFIG_PATH, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) {
        g_meta_valid = 0;
        g_config_size = -1;
        clear_config();
        return;
    }
    struct statx meta = {0};
    const unsigned required = STATX_TYPE | STATX_MODE | STATX_UID | STATX_INO |
        STATX_SIZE | STATX_MTIME | STATX_CTIME;
    int known = config_stat(fd, &meta) == 0 && (meta.stx_mask & required) == required;
    long sz = known ? (meta.stx_size <= MAX_CONFIG ? (long)meta.stx_size : -1)
                    : (long)lseek(fd, 0, SEEK_END);
    int regular = known && (meta.stx_mode & 0170000) == 0100000;

    /* Older kernels still support existing non-command bindings, but cannot
       arm root shortcuts if the file's owner/type/permissions can't be verified. */
    if ((!known && !g_meta_valid && sz == g_config_size) ||
        (known && g_meta_valid && same_file(&meta, &g_config_meta))) {
        close(fd);
        return;
    }
    g_meta_valid = known;
    g_config_meta = meta;
    g_config_size = sz;
    clear_config();
    if (sz <= 0 || sz > MAX_CONFIG || (known && !regular) ||
        (!known && lseek(fd, 0, SEEK_SET) < 0)) {
        close(fd);
        return;
    }

    size_t got = 0;
    while (got < (size_t)sz) {
        ssize_t n = read(fd, g_config_buf + got, (size_t)sz - got);
        if (n <= 0) break;
        got += (size_t)n;
    }
    close(fd);
    if (got != (size_t)sz) {
        g_meta_valid = 0;
        g_config_size = -1;
        return;
    }
    int commands;
    int count = read_bindings(g_config_buf, got, g_keybinds, &g_disable_pointer,
                              &g_disable_scroll, &commands);
    if (count < 0) {
        clear_config();
        hook_log("[hook] invalid config; keybindings disabled");
        return;
    }
    g_keybind_count = count;
    g_commands_enabled = commands && regular && meta.stx_uid == 0 && !(meta.stx_mode & 0022);
    if (commands && !g_commands_enabled)
        hook_log("[hook] command shortcuts ignored: config ownership or permissions not verified");
    log_int("[hook] total keybinds=", g_keybind_count);
}

/* ------------------------------------------------------------------ */
/* uinput fd cache                                                       */
/* ------------------------------------------------------------------ */
static int is_uinput_fd(int fd) {
    for (int i = 0; i < g_uinput_fd_count; i++)
        if (g_uinput_fds[i] == fd) return 1;
    char path[40]; int n = 0;
    const char *pre = "/proc/self/fd/";
    while (*pre) path[n++] = *pre++;
    char tmp[12]; int ti = 0, v = fd;
    if (v == 0) tmp[ti++] = '0';
    else while (v > 0) { tmp[ti++] = '0' + v%10; v /= 10; }
    for (int i = ti-1; i >= 0; i--) path[n++] = tmp[i];
    path[n] = '\0';
    char target[64];
    ssize_t len = readlink(path, target, sizeof(target)-1);
    if (len > 0) {
        target[len] = '\0';
        if (strcmp(target, "/dev/uinput") == 0) {
            if (g_uinput_fd_count < MAX_FDS)
                g_uinput_fds[g_uinput_fd_count++] = fd;
            return 1;
        }
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* Keybind lookup                                                        */
/* ------------------------------------------------------------------ */
static keybind_t *find_keybind(int code) {
    for (int i = 0; i < g_keybind_count; i++)
        if (g_keybinds[i].keycode == code) return &g_keybinds[i];
    return (keybind_t *)0;
}

/* ------------------------------------------------------------------ */
/* write() hook                                                          */
/* ------------------------------------------------------------------ */
ssize_t write(int fd, const void *buf, size_t count) {
    if (!real_write) {
        /* get real write via RTLD_NEXT without dlsym/dlopen */
        real_write = (ssize_t (*)(int, const void *, size_t))raw_write;
    }

    if (count < sizeof(input_event_t) || !is_uinput_fd(fd))
        return raw_write(fd, buf, count);

    reload_config();

    const input_event_t *ev = (const input_event_t *)buf;

    if (ev->type == EV_REL) {
        if (g_disable_pointer && (ev->code == REL_X || ev->code == REL_Y))
            return (ssize_t)count;   /* swallow cursor motion */
        if (g_disable_scroll && (ev->code == REL_WHEEL || ev->code == REL_HWHEEL))
            return (ssize_t)count;   /* swallow scroll wheel */
    }

    /* When the pointer is disabled, also swallow the show/hide cursor events so
       the cursor never appears (not just stops moving). */
    if (ev->type == EV_KEY && g_disable_pointer &&
        (ev->code == KEY_CURSOR_SHOW || ev->code == KEY_CURSOR_HIDE))
        return (ssize_t)count;

    if (ev->type == EV_KEY) {
        if (ev->value == 1) log_int("[hook] KEY PRESS code=", (int)ev->code);
        else if (ev->value == 0) log_int("[hook] KEY RELEASE code=", (int)ev->code);
        else log_int("[hook] KEY OTHER code=", (int)ev->code);

        if (finish_gesture(fd, (int)ev->code, ev->value))
            return (ssize_t)count;
        keybind_t *kb = find_keybind((int)ev->code);
        if (kb) {
            if (ev->value == 1 && action_enabled(&kb->hold, g_commands_enabled) && arm_gesture(fd, kb))
                return (ssize_t)count;
            const key_action_t *press = &kb->press;
            if (!action_enabled(press, g_commands_enabled))
                return raw_write(fd, buf, count);
            switch (press->action) {
            case ACTION_DISABLE:
                return (ssize_t)count;
            case ACTION_REPLACE: {
                input_event_t mod = *ev;
                mod.code = (uint16_t)press->replace_code;
                if (count == sizeof(mod)) return raw_write(fd, &mod, count);
                ssize_t first = raw_write(fd, &mod, sizeof(mod));
                if (first != sizeof(mod)) return first;
                ssize_t rest = raw_write(fd, (const char *)buf + sizeof(mod), count - sizeof(mod));
                return rest < 0 ? first : first + rest;
            }
            case ACTION_LAUNCH:
                if (ev->value == 1) launch_app(press->app_id);
                return (ssize_t)count;
            case ACTION_EXEC:
                if (ev->value == 1) run_command(press->command);
                return (ssize_t)count;
            }
        }
    }

    return raw_write(fd, buf, count);
}

/* ------------------------------------------------------------------ */
/* Constructor                                                           */
/* ------------------------------------------------------------------ */
__attribute__((constructor))
static void hook_init(void) {
    g_log_fd = open(LOG_PATH, O_WRONLY | O_CREAT | O_APPEND, 0644);
    hook_log("[hook] lginput-hook loaded");
    hook_log("[hook] pointer/scroll suppression is config-driven (default off)");
    reload_config();
}
