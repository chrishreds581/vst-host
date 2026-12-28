# VST3 Host

Play guitar through a VST3 plugin without opening a DAW. VST3 Host loads the real plugin, shows its
own interface, and connects it to your audio interface. It was built with Line 6 Helix Stadium
Native in mind and works with other VST3 effects too.

Not affiliated with or endorsed by Line 6 or Steinberg. No plugins are included. VST is a trademark
of Steinberg Media Technologies GmbH.

**Install:** [docs/INSTALL.md](docs/INSTALL.md) &nbsp; **What has and has not been tested:** [docs/TESTING.md](docs/TESTING.md)

## What it does

- Finds installed VST3 plugins. Each one is examined in a separate process, so a plugin that crashes
  or hangs is listed with the reason and the app keeps running.
- Explains incompatible plugins: wrong processor, wrong system, macOS too old, missing library.
- ASIO and WASAPI on Windows, Core Audio on macOS. Sample rates and buffer sizes are the ones your
  interface offers.
- Choose which input your guitar uses, stereo or mono output, meters, master volume, mute and bypass.
- Save and load configurations (`.vsthost`) with the plugin, its full state, routing and interface.
  The last session comes back by itself.
- Standard `.vstpreset` files, and the plugin's programs when it publishes them.
- A list of all plugin parameters, each assignable to a MIDI knob or pedal.
- If your interface disappears, the output goes silent and resumes when the interface returns.
- Output that is not a valid number (NaN or infinity) is blocked before it reaches your speakers.

## Compatibility

| Build | Runs on |
| --- | --- |
| macOS-Intel-Legacy-10.13 | Intel, macOS 10.13 or newer |
| macOS-Intel | Intel, macOS 11 or newer |
| macOS-Apple-Silicon | M-series, macOS 11 or newer |
| macOS-Universal | Both, macOS 11 or newer |
| Windows-x64 | 64-bit Windows 10 version 1607 or newer, Windows 11 |

These are the app's own limits. A plugin can need more:
[Helix Stadium Native lists](https://manuals.line6.com/helix-stadium-native/v1.5/welcome-to-helix-stadium-native)
macOS 14 or Windows 11. Many Intel Macs from around 2015 cannot run macOS 14, so they can run this
app but not Helix Stadium.

## Build it yourself

Needs CMake 3.22+ and Xcode or Visual Studio 2022. JUCE 8.0.15, which contains the VST3 and ASIO
SDKs, is downloaded automatically.

```
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

macOS options: `-DCMAKE_OSX_ARCHITECTURES="arm64;x86_64"` and `-DCMAKE_OSX_DEPLOYMENT_TARGET=10.13`
(the automated builds use Xcode 16 for this). Use `Debug` in place of `Release` for a debug build.

GitHub Actions builds, tests and packages every version on each push. Downloads are under the run's
Artifacts. Pushing a tag such as `v1.0.0` also creates a release with the installers attached.

## How it is put together

| Path | Contents |
| --- | --- |
| `src/engine` | Real-time audio path, MIDI, interface recovery |
| `src/host` | Scanning, loading, state, configurations, compatibility test |
| `src/ui` | Windows |
| `tests` | Automated tests and three small VST3 plugins: one good, one that crashes, one that hangs |
| `packaging` | DMG script and Windows installer |

The engine's own audio code never allocates, waits or touches files. A plugin is always detached
from the audio thread before it is prepared, replaced or destroyed.

## Known limits

- One plugin at a time.
- The plugin runs inside the app, so if it crashes while you play, the app closes too. The next
  launch skips a plugin that crashed while loading.
- Unsaved changes to a sound are stored when the app closes normally, not continuously.
- MIDI SysEx is not forwarded. MIDI timing is accurate to one audio buffer.
- Bypass is not delayed to match plugins that add latency.
- Builds are unsigned until a Developer ID and a Windows certificate are added. See
  `packaging/macos/make-dmg.sh`.

## License

[GNU AGPL v3](LICENSE), as required by the open-source licenses of JUCE (AGPLv3) and the ASIO SDK
(GPLv3). A closed-source version would need commercial licenses for both.
