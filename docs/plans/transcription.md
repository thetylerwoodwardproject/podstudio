# Local transcription with Whisper

Status: planned. Nothing here is built yet. It sits under "Later" in the [roadmap](../ROADMAP.md), so move it up when you want it started.

## What it does

PodStudio can write a transcript of an episode while it masters it. It runs on your computer, so the audio never leaves it. It is off by default. Nothing is downloaded and nothing runs until you turn it on.

When it's on, you get the transcript as `.txt`, `.srt` and `.vtt`, you can fix mistakes in it inside PodStudio, and you can send it to your podcast host with the episode.

## Engine

[whisper.cpp](https://github.com/ggml-org/whisper.cpp), the C++ port of OpenAI's [Whisper](https://github.com/openai/whisper). The original is Python, so this is the one that fits a native app. It is MIT licensed, like the Whisper models. It builds on Windows, macOS and Linux, so the macOS and Linux ports can use it too.

- Pulled in with CMake `FetchContent` at a pinned tag, like the other dependencies.
- CPU first. GPU speed-ups (Metal on the Mac) come along with the platform ports, and aren't needed for a first version.
- The engine wrapper lives in the app. Everything that doesn't need Whisper itself (transcript data, the text, SRT and VTT writers, the model list, the recommendation) lives in `native/core/` so it's tested on every platform, like `curves.h`.

## Models

The user picks the model, with help from what their computer has. All six sizes are offered.

| Size | Parameters | English-only | Multilingual | Required VRAM | Relative speed |
| --- | --- | --- | --- | --- | --- |
| tiny | 39 M | tiny.en | tiny | ~1 GB | ~10x |
| base | 74 M | base.en | base | ~1 GB | ~7x |
| small | 244 M | small.en | small | ~2 GB | ~4x |
| medium | 769 M | medium.en | medium | ~5 GB | ~2x |
| large | 1550 M | n/a | large | ~10 GB | 1x |
| turbo | 809 M | n/a | turbo | ~6 GB | ~8x |

(VRAM and speed are the figures from OpenAI's Whisper README.)

- **Picking by system.** The picker reads the computer's memory (and the graphics card's, once GPU support exists) and marks which sizes it can run comfortably, which are a stretch, and which to avoid, with one marked as recommended. It never hides a size, so the user can still choose a heavy one. The first version runs on the CPU, so the real limit there is system RAM and patience. whisper.cpp publishes its own memory figures per model, and the recommendation should use those, so they get filled in from its docs before this is built.
- **English-only or multilingual.** Where an English-only model exists (tiny, base, small, medium) the user can choose it. It is a little more accurate for English at the same size. Large and turbo are multilingual only, so they are greyed out when English-only is chosen.
- **Smaller downloads.** Each model is also offered in whisper.cpp's quantized form, which is a smaller download and uses less memory for a small loss in accuracy. The picker shows both sizes and says which is which.
- Sizes are shown before anything downloads. The download shows progress, is written as a `.part` file and renamed when it finishes, and is checked against a SHA-256 (`core/sha256.h` already exists) before it is used. Models are stored in a `models` folder in the app's data directory and can be deleted from settings.
- Language is auto-detected by default, with a picker to force one.

## When it runs

During mastering. After the master renders, a background job transcribes the **voice track only** and shows progress in the Render card. It can be cancelled, and it never blocks the render, the MP3 export or the upload.

- The voice track is the cleaned mic when noise reduction is on, otherwise the raw mic. Hotkey sounds and music are left out, so they can't confuse the transcript. The times still line up with the master because everything is on the same timeline.
- Old recordings can be transcribed too, from the Recordings page (open the session, then transcribe), using the same code path.

## Transcript data

Stored in the session next to the other files as `transcript.json`, a list of segments with a start time, an end time and the text. The three export formats are written from that, so an edit shows up in all of them.

- `.txt` is the plain text, one paragraph per segment.
- `.srt` and `.vtt` carry the timings.
- Exports go in the session's folder, and "Show files" opens it.

## Editing

A transcript editor inside the app, in the Recordings page's player so it can use the audio that is already there.

- A list of segments. Each row has its timestamp and an editable text box. Clicking the timestamp jumps the player to that spot, so you can listen while you fix a word.
- Edit text, adjust a segment's start and end, split a segment, merge it with the next one, or delete it.
- Find and replace across the whole transcript, for names the model keeps getting wrong.
- Edits are saved as you go. Transcribing again asks first, because it replaces the edits.

## Publishing the transcript

In scope. The Publish page can send the transcript along with the episode. Before it replaces anything on the host, it warns you and lets you choose.

**What Buzzsprout does** (from the transcript tools in Buzzsprout's integration, to be checked against their REST API docs before this is built, since PodStudio calls the REST API directly)

- Buzzsprout makes its own automatic transcript for an episode.
- You can upload your own as SRT or HTML, up to 2 MiB. VTT is not accepted, so PodStudio sends SRT.
- Your upload takes precedence over their automatic one, and theirs is kept underneath.
- A replacement has to quote the transcript's current version, read first (even when there isn't one yet), so it can't overwrite a change made in the meantime.
- Custom transcripts need a paid plan.

**The warning and the choice**

- Before sending, PodStudio asks the host whether the episode already has a transcript, the automatic one or one uploaded earlier.
- If it does, a dialog says so, in plain words. For example "Buzzsprout already has a transcript for this episode, made automatically. Sending yours replaces the one listeners see." For Buzzsprout it can add that theirs is kept in your account underneath.
- You pick **Replace with PodStudio's transcript** or **Keep Buzzsprout's**. Keep is the default, so a hurried click never overwrites anything. Either way the transcript stays saved with the session and can be exported as txt, srt or vtt.
- A "Remember my choice for this podcast" box skips the question next time. It can be undone in settings.
- If the host has no transcript yet, or the one there is the same one PodStudio sent last time, nothing is asked and the upload goes ahead. PodStudio remembers the version it last sent, so if the host's copy has changed since (someone edited it on Buzzsprout), the warning comes back.
- If the host won't take a custom transcript at all, for example on a plan that doesn't allow it, there is no warning. PodStudio says why and leaves the transcript saved with the session.
- Updating an episode that is already public sends the edited transcript too, and goes through the same "update the public episode?" confirmation as the audio, plus this choice.

**Other hosts**

rss.com and transistor.fm get the same behavior when they are added. Each host reports what it can do (takes transcripts or not, which formats, whether it can say an episode already has one, and how to replace it), and the warning and the choice are built on that, so a new host gets them without new screens. What each of them accepts gets checked from their own docs at that point.

## Steps

1. Core, with tests. Transcript data, the txt/srt/vtt writers, a reader for `transcript.json`, the model list with the recommendation rules and the checksum check. Tests cover timestamp formatting, round trips, escaping, which model is recommended for a given amount of memory, and the Replace or Keep decision (existing transcript, same as last sent, changed since, no transcript, host won't take one).
2. Settings. The on/off switch, the model picker (size, English-only, smaller download), the download with progress, delete, language.
3. Engine. Link whisper.cpp, run it on a background thread, report progress, allow cancel.
4. Hook it into the render. Start the job after the master, show it in the Render card.
5. Editor in the Recordings page, then the export buttons.
6. Publishing. A small host capability interface, the Buzzsprout implementation (check for an existing transcript, read its version, send SRT), the warning dialog with the Replace or Keep choice, and remembering the choice per podcast.
7. Licenses. Add whisper.cpp and the Whisper model license to `NOTICE` and the installer's licenses folder.

CI runs the engine on a short clip with the tiny model, to keep the download small. The bigger models are tested by hand.

## Still open

- Whether turbo should be the recommended default on machines that can run it, since it is about as fast as base here but much closer to large in accuracy.
- Whether the app should offer to transcribe automatically for every episode once it's on, or ask each time.
