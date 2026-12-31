#  ![icon](/webos-app/icon.png)Mahta

*Wield your remote.*

A webOS app for [lginput-native-hook](lginput-native-hook/README.md) that lets you install the
hook and remap Magic Remote buttons directly on the TV, with the remote.


## Features
For detailed usage instructions, see the [**Using the App**](#using-the-app) section below.

- [**Status & Install**](#status--install) shows whether the hook library, LD_PRELOAD activation,
  boot persistence, and `lginput2` are healthy.
- [**Remote**](#remote) shows an interactive, on-screen representation of a Magic Remote.
- [**Button List**](#button-list) shows every key based on [this list](https://gist.githubusercontent.com/Simon34545/fc5c91e0456789dd7a56a947c1148939/raw/) and my limited testing.
- [**Apps**](#apps) shows all apps installed on the TV.

## Requirements

- LG webOS 9.x TV, webOS 24(tested, working), rooted, with the
  [Homebrew Channel](https://github.com/webosbrew/webos-homebrew-channel)
  installed. The app executes privileged operations through the Homebrew
  Channel's root service (`org.webosbrew.hbchannel.service/exec`), so the
  Homebrew Channel must be present and the TV must be rooted.

## Building the IPK

Requires the webOS CLI tools (`npm install -g @webos-tools/cli`):

Clone the repo, then:
```bash
cd Mahta
ares-package webos-app -o dist
```

This produces `dist/org.kevinlworthington.lginputhook_<version>_all.ipk`.

> The hook's `install.sh` / `uninstall.sh` are bundled in `webos-app/assets/`.
> If you rebuild the hook with `build.sh`, copy the regenerated scripts there
> before packaging.

## Installing on the TV

Using the Homebrew Channel:

- Launch the Homebrew Channel on your TV
- Select the gear icon in the top right
- Select "Add repository"
- Enter https://raw.githubusercontent.com/KevinLWorthington/Mahta/main/repo.json and click "ADD REPOSITORY"
- Navigate back to the main screen of the Homebrew Channel, find and select Mahta and click "INSTALL"

Manual Install:

Download the latest version from [Releases](https://github.com/KevinLWorthington/Mahta/releases/latest)
or build with instructions above.

With root SSH access (Homebrew Channel):

```bash
scp dist/org.kevinlworthington.lginputhook_<version>_all.ipk root@<TV_IP>:/tmp/
ssh root@<TV_IP> "luna-send -i 'luna://com.webos.appInstallService/dev/install' \
  '{\"id\":\"org.kevinlworthington.lginputhook\",\"ipkUrl\":\"/tmp/org.kevinlworthington.lginputhook_<version>_all.ipk\",\"subscribe\":true}'"
```

(Press Ctrl-C once it reports `installed`.)

Or, with WebOS Dev Manager:

- Select "Apps" at the top left, click "Install" at the top right, navigate to and select the .ipk.

The app then appears in the TV's launcher bar as **Mahta**.

## Using the app
### Status & Install
- Install, reinstall, uninstall the hook and restart `lginput2` with one click.
  The install/uninstall scripts for the hook are bundled inside the app.
![Not installed](/screenshots/001.png)
![Installed](/screenshots/002.png)
### Remote
- Navigate to a button. Select it to remap it.
- If a button's default behavior has been changed, it will get a color coded dot.
![Remote hidden buttons](/screenshots/003.png)
- Show the hidden nav/power buttons. You'll be warned if you try to remap one of these buttons.
![Remote unhidden buttons](/screenshots/004.png)
![Remap a button](/screenshots/005.png)
### Button List
- Show the entire list of known buttons. Click "Identify a button..." to check what a button on your remote does.
- Select a button to remap it.
![Button list](/screenshots/006.png)
![ID a button](/screenshots/007.png)
### Apps
- Shows a list of all apps installed on the TV. Select one to launch it.
![App list](/screenshots/008.png)
![Selected app](/screenshots/009.png)



## Additional Notes and Safety Concerns

- As long as you have SSH access to your TV, the app should be safe.
  Still, use the app at your own risk. I've only tested this to work on my TV/remote (OLED65C3, WebOS 24 v9.x, MR23 Magic Remote).
- Remapping OK / arrows / Back / Home can make the TV (and this app) hard or impossible to
  drive with the remote. These buttons are hidden in the app by default and can be shown by selecting the
  "Show navigation and power buttons" checkbox. A warning will appear when attempting to remap
  any of these buttons. If you do lock yourself out, i.e remap the OK/Select button, SSH in and
  edit/delete the keybinds file (/home/root/.config/lginputhook/keybinds.json).

## Press and Hold
Pick a button from **Remote** or **Buttons & Codes**, then use its **Press**
or **Hold** tab. Both tabs can launch an app, send a different key, disable the
gesture, or run a command. **Hold → Not assigned** leaves the normal press
immediate. Otherwise release early for Press, or hold for 550 ms to run Hold
once; the release never runs Press afterward. A deferred stock or replacement
key is sent as one tap, not a held or repeating key. Mappings saved previously as
**Hold command** appear under **Hold → Run command**, with no re-entry needed.
Hold mappings are stored independently of Press so Lumen can refresh gear and
Home presses without removing the matching Holds.

## Command shortcuts (fork test build)

Choose **Run command** in the tab for that gesture to edit its one command.
Mahta reads the LG Input Hook mapping format `{"action":"exec","command":"..."}`.
Under **Remote → Command shortcuts**, explicitly enable command shortcuts once
you have reviewed the saved commands. They are off by default. Pausing commands
keeps their saved text and does not disable non-command mappings.

- Up to 1,023 bytes per command. Quoted strings, JSON escaping, shell
  pipelines, and multiline commands are supported.
- A root-owned regular keybind file not writable by other users is required.
  The UI writes it atomically. Systems that cannot verify file ownership do
  not enable root shortcuts; existing app, remap, and disable actions still work.
- Updating the Mahta app does not itself replace the running hook. The
  **Status & Install** screen has the hook update action. It restarts the input
  daemon, not the TV. Keep the old Mahta IPK available for rollback and leave
  command shortcuts off until after the hook update, then test a spare button
  before remapping Home, Settings, or navigation keys.
