# What has been tested

A row says "Yes" only if it was actually run. Last updated 27 December 2026, version 1.0.0.

**Not tested yet: Helix Stadium Native, a real guitar, or a physical audio interface.** The plugin needs
a Line 6 installer and license, and the build machines have no audio hardware. See "Test it with Helix" below.

| Requirement | Linux, with third-party plugins | Windows (GitHub build machine) | macOS 26, Intel (GitHub build machine) |
| --- | --- | --- | --- |
| VST3 discovery, including plugins that crash or hang | Yes | Yes | Yes |
| Plugin loads and processes audio, 44.1 to 192 kHz, 32 to 1024 samples | Yes | Yes, own test plugin | Yes, own test plugin |
| Original plugin interface opens and resizes | Yes | Yes, own test plugin | Yes, own test plugin |
| State, configuration and .vstpreset restore | Yes | Yes, own test plugin | Yes, own test plugin |
| Unload, reload, swap while audio runs | Yes | Yes, own test plugin | Yes, own test plugin |
| Interface lost, returned, switched | Yes, simulated interface | Yes, simulated interface | Yes, simulated interface |
| Real-time audio through a driver | Yes, JACK with a virtual device | No | No |
| ASIO, WASAPI, Core Audio with hardware | Not applicable | No | No |
| Installer | Not applicable | Installs, runs, uninstalls | DMG verified, app runs from it |
| Clean shutdown and session restore | Yes | No | No |
| **Helix Stadium Native** | Not applicable | **No** | **No** |
| **Guitar in, sound out** | No | **No** | **No** |

The macOS results cover the Intel, Legacy and Universal builds. The Legacy build is compiled for macOS 10.13
and checked to declare that minimum, but it has only been run on macOS 26, not on an old Mac. The Apple Silicon
code compiles in the Universal build, but it has not been run on an M-series Mac yet.

Linux is used only for testing. There is no Linux release.

Third-party plugins that passed every check on Linux: ZamTube, ZamDelay, ZamGateX2, Dragonfly Hall Reverb.
ZamEQ2 loaded but produced invalid samples (NaN) with its default settings. The app blocked them, so it was silent.

Also checked on Linux: the engine makes no memory allocations on the audio thread, and the whole suite
runs without memory errors or leaks under AddressSanitizer.

## Test it with Helix

1. Install and activate Helix Stadium Native. Line 6 lists macOS 14 or Windows 11 as the minimum.
2. Start VST3 Host and wait for the scan. Select Helix in the list.
3. Choose **Library > Test selected plugin**. Its window opens for a moment and a report appears. The
   report is also saved in the log folder (Library > Open log folder).
4. Then try what the test cannot cover, and note each result:
   - your interface with ASIO or Core Audio, at 128 and 64 samples
   - guitar in, sound out, for at least ten minutes; watch "dropouts" at the bottom of the window
   - change a preset, quit, reopen: the same sound should come back
   - unplug the interface and plug it back in: silence, then sound again
   - unload Helix, load it again, quit the app
