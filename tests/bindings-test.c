#include <assert.h>
#include <stdio.h>
#include "../lginput-native-hook/bindings.h"

static keybind_t keys[MAX_KEYBINDS];
static int pointer, scroll, commands;

static int load(const char *s) {
    return read_bindings(s, strlen(s), keys, &pointer, &scroll, &commands);
}

int main(void) {
    assert(load("{\"reload\":\"36\",\"139\":{\"action\":\"exec\",\"command\":\"printf '%s\\\\n' "
                "\\\"# {\\\\\\\"hello\\\\\\\"}\\\";\\nprintf '\\u1ec7 \\ud83d\\udc4b'\"},"
                "\"773\":{\"action\":\"exec\",\"command\":\"sh /var/lib/homehook/home.sh\"},"
                "\"33\":{\"action\":\"launch\",\"id\":\"org.example.app\"},"
                "\"7\":{\"action\":\"replace\",\"keycode\":5},\"22\":{\"action\":\"disable\"},"
                "\"disable_pointer\":true,\"disable_scroll\":1,\"enable_commands\":true}") == 5);
    assert(pointer && scroll && commands);
    assert(keys[0].keycode == 139 && keys[0].press.action == ACTION_EXEC);
    assert(!strcmp(keys[0].press.command, "printf '%s\\n' \"# {\\\"hello\\\"}\";\nprintf 'ệ 👋'"));
    assert(keys[1].keycode == 773 && !strcmp(keys[1].press.command, "sh /var/lib/homehook/home.sh"));
    assert(keys[2].press.action == ACTION_LAUNCH && !strcmp(keys[2].press.app_id, "org.example.app"));
    assert(keys[3].press.action == ACTION_REPLACE && keys[3].press.replace_code == 5);
    assert(keys[4].press.action == ACTION_DISABLE);
    assert(keys[0].hold.command[0] == 0);
    assert(load("{\"139\":{\"action\":\"exec\",\"command\":\"echo press\",\"hold_command\":\"echo hold\"}}") == 1);
    assert(!strcmp(keys[0].hold.command, "echo hold"));
    assert(load("{\"139\":{\"action\":\"exec\",\"command\":\"echo press\",\"hold_command\":\"bad\\u0000tail\"}}") == 1);
    assert(keys[0].hold.command[0] == 0);
    assert(load("{\"139\":{\"action\":\"launch\",\"id\":\"org.example.app\",\"hold_command\":\"echo hold\"}}") == 1);
    assert(keys[0].hold.command[0] == 0);

    assert(load("{\"139\":{\"action\":\"exec\",\"command\":\"printf ok\",},"
                " # comment\n \"disable_pointer\":false,}") == 1);
    assert(!commands && !pointer && !scroll);
    assert(!action_enabled(&keys[0].press, commands));
    assert(action_enabled(&keys[0].press, 1));
    assert(load("{\"139\":{\"action\":\"exec\",\"command\":\"  \\n\\t\"},"
                "\"144\":{\"action\":\"exec\",\"command\":\"bad\\u0000tail\"},"
                "\"145\":{\"action\":\"exec\",\"command\":false},"
                "\"146\":{\"action\":\"execute\",\"command\":\"bad\"},"
                "\"p\":{\"139\":{\"action\":\"exec\",\"command\":\"bad\"}}}") == 0);
    assert(load("{\"139\":{\"action\":\"exec\",\"command\":\"echo hi\"},\"139\":false}") == 0);
    assert(load("{\"139\":{\"action\":\"exec\",\"command\":\"ok\"} \"enable_commands\":true}") == -1);
    assert(load("{\"139\":{\"action\":\"exec\",\"command\":\"\\ud800\"}}") == -1);
    assert(load("{\"139\":{\"action\":\"exec\",\"command\":\"echo ok\"}, \"enable_commands\":\"false\"}") == 1);
    assert(!commands);

    assert(load("{\"hold_bindings\":{"
                "\"139\":{\"action\":\"launch\",\"id\":\"com.palm.app.settings\"},"
                "\"398\":{\"action\":\"exec\",\"command\":\"echo hold\"},"
                "\"773\":{\"action\":\"replace\",\"keycode\":102},"
                "\"28\":{\"action\":\"disable\"}},"
                "\"139\":{\"action\":\"exec\",\"command\":\"sh /var/lib/homehook/gear.sh\",\"hold_command\":\"echo legacy\"},"
                "\"773\":{\"action\":\"launch\",\"id\":\"org.example.home\"}}") == 4);
    assert(keys[0].keycode == 139 && keys[0].press.action == ACTION_EXEC);
    assert(!strcmp(keys[0].press.command, "sh /var/lib/homehook/gear.sh"));
    assert(keys[0].hold.action == ACTION_LAUNCH && !strcmp(keys[0].hold.app_id, "com.palm.app.settings"));
    assert(!action_enabled(&keys[0].press, 0) && action_enabled(&keys[0].hold, 0));
    assert(keys[1].keycode == 773 && keys[1].press.action == ACTION_LAUNCH);
    assert(keys[1].hold.action == ACTION_REPLACE && keys[1].hold.replace_code == 102);
    assert(keys[2].keycode == 398 && keys[2].press.action == ACTION_PASS);
    assert(!action_enabled(&keys[2].hold, 0) && action_enabled(&keys[2].hold, 1));
    assert(keys[3].keycode == 28 && keys[3].hold.action == ACTION_DISABLE);
    assert(load("{\"hold_bindings\":{\"28\":{\"action\":\"replace\",\"keycode\":65536}}}") == 0);

    char large[MAX_COMMAND + 256];
    char chars[MAX_COMMAND + 1];
    memset(chars, 'x', sizeof chars - 1);
    chars[MAX_COMMAND] = 0;
    snprintf(large, sizeof large, "{\"20\":{\"action\":\"exec\",\"command\":\"%s\"}}", chars);
    assert(load(large) == 0);
    chars[MAX_COMMAND - 1] = 0;
    snprintf(large, sizeof large, "{\"20\":{\"action\":\"exec\",\"command\":\"%s\"}}", chars);
    assert(load(large) == 1 && strlen(keys[0].press.command) == MAX_COMMAND - 1);
    puts("native command parser: legacy mappings, exact shell text, flags, bounds, invalid JSON and press/release passed");
}
