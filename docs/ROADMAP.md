# Roadmap

**Platforms:** Windows, macOS and Linux · **Language:** C++ · **Status:** Windows is released; the interface redesign is on `main`, waiting for a release; macOS is being built, then Linux

Screens for the redesign are in [mockup/](mockup/).

## Now

The interface redesign is built and on `main`, waiting on a release. The macOS port is the active work, in steps on its own branch (`macos`).

## Next

### macOS (Apple silicon)

Rebuild the app for Macs with an M-series chip.

- **Reuse:** the platform-neutral `native/core/` (loudness, limiter, ducking, project files, PodMic protocol) and the interface.
- **New for Mac:** graphics (Metal), audio (CoreAudio), USB control of the mic (IOKit HID), token storage (Keychain), MP3 export, a signed and notarized `.dmg`.
- **Testing:** on a real Mac with a PodMic USB.
- **Plan:** [plans/macos.md](plans/macos.md), in milestones. The Mac builds unsigned for now (no Apple Developer account yet), and updates by downloading the new `.dmg`.

### Then Linux (Debian and Ubuntu, `.deb` only)

Bring the native app to Debian and Ubuntu (and relatives such as Mint and Pop!_OS), shipped as a `.deb` on Releases. No Flatpak or AppImage.

- **Reuse:** `native/core/`, the interface and the audio engine (miniaudio runs on PipeWire, PulseAudio and ALSA).
- **New for Linux:** an OpenGL window, USB control of the mic through hidraw (the `.deb` installs the permission rule, so the Mic tab works with no extra step), libcurl for web requests, libsecret for the Buzzsprout token, LAME for MP3 export.
- **Updates:** the app tells you when a newer `.deb` is on Releases.

## Later

### Recording and publishing

- **Re-take tone:** add a 1 kHz tone to the recording as a marker for a re-take, so it's easy to find when editing.
- **More podcast hosts:** publish to rss.com and transistor.fm as well as Buzzsprout. Once transcription is in, each new host gets the same "this host already has a transcript" warning and the choice to replace it or keep it.

### Transcription

Local transcription with Whisper, off by default. Turn it on and pick a model that fits your computer, from tiny up to turbo (English-only or multilingual, full size or a smaller quantized download). PodStudio downloads it and transcribes the voice track while it masters each episode. The transcript comes out as txt, srt and vtt, you can edit it inside the app, and it can be sent to your podcast host with the episode. If the host already has a transcript (Buzzsprout makes its own), PodStudio warns you and lets you choose whether to replace it. It uses the C++ port, [whisper.cpp](https://github.com/ggml-org/whisper.cpp), so nothing leaves your computer except the model download. See the [plan](plans/transcription.md).

### Hotkey sets

Today a new session starts with eight empty pads. The only time pads carry over is "next take", which copies them when you record again in a session that already has a take. This makes that work on purpose.

- **Copy hotkeys from another session.** Pick a session and bring its pads and sounds in. Either replace everything, or fill only the empty pads.
- **A default set.** A stack of hotkeys that every new session starts with, like your intro music and applause. Save the current pads as your default from any session, and reset a session back to the default.
- **Each session keeps its own copy.** The sounds are copied into the session, not linked, so changing the default later never changes how an old episode re-masters.
- **To settle when it's built.** Whether some pads can be "pinned" so they're always there and can't be removed by accident, or whether the default is just a starting point you can change freely.

### Script and prompter

- **Hotkeys beside the script:** show the hotkey pads along the side of the script/prompter view.
- **Prompter that listens:** it follows the words you actually say, pauses during ad-libs, and resumes when you're back on the script.

## Done

- Old recordings: open an earlier session from the Recordings page or the sidebar, re-master it on the Mix tab and publish it on the Publish tab. A session can't be swapped while a render, MP3 export or upload is running. Replacing the master or MP3 of a session that's already on Buzzsprout asks first, and so does updating an episode that's already public. Updating a public episode keeps it public.
- Advanced mic screen: the five processing stages as a chain you click on and off, a tone curve from the high-pass, Big Bottom and Exciter settings, input/output curves for the compressor and gate, and a level meter. The curves are sketches from the settings, and there are no reduction meters because the mic doesn't report them.
- Sidebar and light theme: the six pages moved from header tabs into a collapsible left sidebar (Record button, recent sessions, mic status, About). The top bar has the breadcrumb, a recording badge and a light/dark toggle. The sidebar folds to icons on narrow windows, and the theme and sidebar choices are remembered.
- Windows app: record, hotkey sounds with ducking, noise reduction, a −16 LUFS master with MP3 export, chapters, Buzzsprout upload, and control of the mic's on-board processing. See [Releases](https://github.com/thetylerwoodwardproject/podstudio/releases).
- Clickable shadcn/ui mockup of the redesign, including the advanced mic screen: [mockup/](mockup/).
