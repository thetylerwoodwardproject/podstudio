# Roadmap

**Platforms:** Windows, macOS and Linux · **Language:** C++ · **Status:** Windows is released; the sidebar and light theme are in, the advanced mic screen and old recordings are next, then macOS and Linux

Screens for the redesign are in [mockup/](mockup/).

## Now

### Sidebar redesign

Rebuild the interface to match the approved shadcn/ui mockup ([mockup](mockup/)). This comes first, so macOS and Linux are built on the new interface. It's shipping in three pull requests, in this order. The sidebar and light theme are done (see Done below). Still to come:

- **Advanced mic screen:** every setting the PodMic has, laid out as stages that switch on and off (high-pass, noise gate, compressor, Aural Exciter, Big Bottom). A tone curve drawn from the high-pass, Big Bottom and Exciter settings, and input/output curves for the compressor and gate. The mic doesn't report how much it is compressing or gating, so there are no reduction meters.
- **Old recordings:** open an earlier session, re-master it, and publish it to Buzzsprout.

## Next

### macOS (Apple silicon)

Rebuild the app for Macs with an M-series chip.

- **Reuse:** the platform-neutral `native/core/` (loudness, limiter, ducking, project files, PodMic protocol) and the interface.
- **New for Mac:** graphics (Metal), audio (CoreAudio), USB control of the mic (IOKit HID), token storage (Keychain), MP3 export, a signed and notarized `.dmg`.
- **Testing:** on a real Mac with a PodMic USB.

### Then Linux (Debian and Ubuntu, `.deb` only)

Bring the native app to Debian and Ubuntu (and relatives such as Mint and Pop!_OS), shipped as a `.deb` on Releases. No Flatpak or AppImage.

- **Reuse:** `native/core/`, the interface and the audio engine (miniaudio runs on PipeWire, PulseAudio and ALSA).
- **New for Linux:** an OpenGL window, USB control of the mic through hidraw (the `.deb` installs the permission rule, so the Mic tab works with no extra step), libcurl for web requests, libsecret for the Buzzsprout token, LAME for MP3 export.
- **Updates:** the app tells you when a newer `.deb` is on Releases.

## Later

### Recording and publishing

- **Re-take tone:** add a 1 kHz tone to the recording as a marker for a re-take, so it's easy to find when editing.
- **More podcast hosts:** publish to rss.com and transistor.fm as well as Buzzsprout.

### Script and prompter

- **Hotkeys beside the script:** show the hotkey pads along the side of the script/prompter view.
- **Prompter that listens:** it follows the words you actually say, pauses during ad-libs, and resumes when you're back on the script.

## Done

- Sidebar and light theme: the six pages moved from header tabs into a collapsible left sidebar (Record button, recent sessions, mic status, About). The top bar has the breadcrumb, a recording badge and a light/dark toggle. The sidebar folds to icons on narrow windows, and the theme and sidebar choices are remembered.
- Windows app: record, hotkey sounds with ducking, noise reduction, a −16 LUFS master with MP3 export, chapters, Buzzsprout upload, and control of the mic's on-board processing. See [Releases](https://github.com/thetylerwoodwardproject/podstudio/releases).
- Clickable shadcn/ui mockup of the redesign, including the advanced mic screen: [mockup/](mockup/).
