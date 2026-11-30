<div align="center">

<img src="docs/images/icon.svg" width="96" height="96" alt="PodStudio icon">

# PodStudio

**A recording console for the RØDE PodMic USB.**<br>
Record, add hotkey sounds, clean up the noise, export a podcast master, and send it to Buzzsprout.

![Status](https://img.shields.io/badge/status-windows%20released%20%C2%B7%20redesign%20on%20dev-f59e0b?style=flat-square)
![Platforms](https://img.shields.io/badge/platforms-Windows%20%C2%B7%20macOS%20%C2%B7%20Linux-3b82f6?style=flat-square)
![C++17](https://img.shields.io/badge/C%2B%2B-17-a1a1aa?style=flat-square)
[![Build (dev)](https://img.shields.io/github/actions/workflow/status/thetylerwoodwardproject/podstudio/packages.yml?branch=dev&style=flat-square&label=build%20%28dev%29)](https://github.com/thetylerwoodwardproject/podstudio/actions/workflows/packages.yml?query=branch%3Adev)
[![Licence: MIT](https://img.shields.io/badge/licence-MIT-22c55e?style=flat-square)](LICENSE)

[Download](#download) ·
[Try the dev build](#try-the-dev-build) ·
[Features](#features) ·
[Roadmap](#roadmap) ·
[Docs](#documentation)

<img src="docs/mockup/screenshots/session-dark.png" width="820" alt="The Session screen, from the design mockup">

</div>

> [!NOTE]
> **Unofficial.** Not affiliated with or endorsed by RØDE Microphones. Works with the PodMic USB only.
> The large images on this page are the design [mockup](docs/mockup). The new interface on `dev` is built to match them.

> [!IMPORTANT]
> **The redesign lives on the `dev` branch.** The released app still has the older interface. The new one (sidebar, light and dark themes, a rebuilt Session and Mic screen, re-mastering old recordings) is being tested on Windows before it goes to `main`. See [Try the dev build](#try-the-dev-build).

## Download

**[Get PodStudio from Releases](https://github.com/thetylerwoodwardproject/podstudio/releases)**

Windows today. Download the `setup.exe` and run it, or take the portable zip if you'd rather not install anything. If Windows warns that it's unsigned, choose *More info*, then *Run anyway*. macOS and Linux come after the redesign (see the [roadmap](#roadmap)).

<img src="docs/images/screenshot.png" width="640" alt="The released Windows app"><br><sub>The released app, with the older interface.</sub>

## Try the dev build

Every push to `dev` builds a Windows installer and a portable zip.

1. Open the [latest `dev` build](https://github.com/thetylerwoodwardproject/podstudio/actions/workflows/packages.yml?query=branch%3Adev) and pick the newest run with a green tick.
2. Download the **`native-windows`** artifact at the bottom of the page. You need to be signed in to GitHub. It also holds screenshots of each screen.
3. Unzip it and run the setup, or use the portable zip. Windows will warn that it's unsigned, same as above.

<details>
<summary><b>What to check</b></summary>

<br>

- **Record.** Start and stop from the sidebar, from the collapsed sidebar, and with <kbd>Ctrl</kbd>+<kbd>R</kbd>.
- **Mic screen.** Plug in a PodMic, then flip each stage and move each slider in Basic and Advanced. The mic itself should change. The curves are a sketch from the settings, not a measurement.
- **Themes.** System follows Windows, and light and dark both read well, title bar included.
- **Window sizes.** The sidebar folds to icons by itself on a narrow window, and the pages scroll when it's short.
- **Old recordings.** Open an earlier session from the Recordings page or the sidebar, re-master it, and update its Buzzsprout draft. You can't switch sessions while a render, export or upload is running. Replacing the master of a session that's already on Buzzsprout asks first.
- **Recordings, Script and Publish.** These only picked up the shared theme, so they may still differ from the mockup.

</details>

## Features

| | |
|---|---|
| 🎙️ **Record the PodMic** | 48 kHz, 24-bit, with live meters and a loudness (LUFS) meter. |
| 🎹 **Hotkey sounds** | Eight pads for sound effects, on their own track, with ducking under your voice. |
| ✨ **Clean master** | Renders a −16 LUFS master with optional noise reduction, and exports an MP3. |
| 📤 **Publish** | Plays back with chapters, and uploads a private draft to Buzzsprout. |
| 🎛️ **Mic control** | Controls the mic's on-board processing. |

**New on `dev`**

- A left sidebar with your recent sessions, and a top bar with the mic status. It folds to icons on narrow windows.
- Light, dark, or follow Windows.
- A rebuilt Session screen with a horizontal level meter and fader for each channel, and a loudness meter for the master.
- An Advanced mic screen. The five processing stages sit in a chain you click on and off, with a tone curve and input and output curves for the compressor and gate.
- Open an earlier recording, re-master it, and update its episode. Replacing a master that's already on Buzzsprout, or changing a public episode, asks first.

<table>
  <tr>
    <td width="33%"><img src="docs/mockup/screenshots/mic-dark.png" alt="Advanced mic screen with tone and dynamics curves"></td>
    <td width="33%"><img src="docs/mockup/screenshots/mix-dark.png" alt="Mix screen"></td>
    <td width="33%"><img src="docs/mockup/screenshots/session-light.png" alt="Session screen, light theme"></td>
  </tr>
  <tr>
    <td align="center"><sub><b>Mic</b></sub></td>
    <td align="center"><sub><b>Mix</b></sub></td>
    <td align="center"><sub><b>Session (light)</b></sub></td>
  </tr>
</table>

## Roadmap

| | |
|---|---|
| **Now** | Testing the redesign on `dev`. Once it checks out on Windows it goes to `main` and out in a release. |
| **Next** | **macOS** (Apple silicon): Metal, CoreAudio, IOKit, Keychain, a signed and notarized `.dmg`. Then **Linux** as a `.deb` for Debian and Ubuntu (and Mint, Pop!_OS). |
| **Later** | **Local transcription with Whisper**, off by default, with txt, srt and vtt export, an in-app editor, and a warning before it replaces a transcript your podcast host already has. Also a re-take tone marker, more podcast hosts (rss.com, transistor.fm), hotkeys beside the script, and a prompter that follows what you say. |

Full roadmap: [`docs/ROADMAP.md`](docs/ROADMAP.md).

## Documentation

- [Roadmap](docs/ROADMAP.md)
- [Transcription plan](docs/plans/transcription.md), how local Whisper transcription will work
- [Mockup](docs/mockup), a clickable shadcn/ui design reference
- [Building from source](native/README.md)

## Credits

Third-party notices are in [NOTICE](NOTICE).

## Licence

[MIT](LICENSE).
