# Installing VST3 Host

VST3 Host does not include any plugins. Install and activate your plugin first, using its maker's
own installer. For Helix Stadium Native, that is Line 6's installer and your Line 6 account.

## Which download do I need?

Downloads are on the [Actions page](https://github.com/chrishreds581/vst-host/actions): sign in to GitHub, open the
newest run named Build and scroll down to Artifacts. Published versions appear under Releases.

| Computer | Download |
| --- | --- |
| Mac with an M-series chip | macOS-Apple-Silicon or macOS-Universal |
| Intel Mac on macOS 11 or newer | macOS-Intel |
| Intel Mac on macOS 10.13, 10.14 or 10.15 | macOS-Intel-Legacy-10.13 |
| Not sure, on macOS 11 or newer | macOS-Universal |
| Windows 10 (1607 or newer) or Windows 11, 64-bit | Windows-x64-Setup |

**Helix Stadium Native needs a newer system than this app does.** Line 6 lists macOS 14 or
Windows 11 as its minimum. On an older system this app still runs, and still hosts other VST3
plugins that support that system, but it cannot make Helix Stadium run there.

## macOS

1. Open the DMG and drag **VST3 Host** onto **Applications**.
2. Open it. These builds are not signed with a paid Apple Developer ID, so macOS blocks the first launch:
   - macOS 15 or newer: go to System Settings > Privacy & Security, scroll down and click **Open Anyway**.
   - macOS 14 or older: right-click the app, choose **Open**, then **Open** again.
3. Allow microphone access when asked. macOS uses this permission for every audio input, including
   your interface. If you refused it, turn it on in Privacy & Security > Microphone.

## Windows

1. Run the Setup file. If SmartScreen appears, choose **More info**, then **Run anyway**. The
   installer is not signed with a paid certificate.
2. Install your interface maker's ASIO driver if there is one. It gives the lowest latency.

## First sound

1. Plug your guitar into the interface and start VST3 Host. The output starts muted, to avoid feedback.
2. Open **Audio Settings**. On Windows choose **ASIO** as the device type. Pick your interface,
   48000 Hz and a buffer of 128 samples.
3. Under **Guitar input**, choose the socket your guitar is plugged into, marked "(mono)".
4. Select your plugin in the list and press **LOAD VST3**. Its own window opens.
5. Turn your monitors down, switch **Mute** off, then bring the volume up.

If you hear crackles, raise the buffer to 256. If playing feels late, lower it to 64 or 32.

## If something goes wrong

- **The plugin is not in the list:** Library > Plugin folders shows where the app looks and lets you
  add a folder. Library > Load plugin from file opens one directly.
- **The plugin is shown in red:** the reason is beside it. Hover to see all of it.
- **It loads but misbehaves:** select it and choose Library > Test selected plugin.
- **The interface was unplugged:** the output stays silent until it comes back.
- **The app closed unexpectedly:** Library > Open log folder. Attach the newest log and
  `last-crash.txt`, if present, to a GitHub issue.
