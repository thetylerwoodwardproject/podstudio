# Local transcription with Whisper

Status: planned. Nothing here is built yet. Priority is up to you, it sits under "Later" in the [roadmap](../ROADMAP.md) for now.

## What it does

PodStudio can write a transcript of an episode while it masters it. It runs on your computer, so the audio never leaves it. It is off by default. Nothing is downloaded and nothing runs until you turn it on.

When it's on, you get the transcript as `.txt`, `.srt` and `.vtt`, and you can fix mistakes in it inside PodStudio before you export.

## Engine

[whisper.cpp](https://github.com/ggml-org/whisper.cpp), the C++ port of OpenAI's [Whisper](https://github.com/openai/whisper). The original is Python, so this is the one that fits a native app. It is MIT licensed, like the Whisper models. It builds on Windows, macOS and Linux, so the macOS and Linux ports can use it too.

- Pulled in with CMake `FetchContent` at a pinned tag, like the other dependencies.
- CPU first. GPU speed-ups (Metal on the Mac) come along with the platform ports, and aren't needed for a first version.
- The engine wrapper lives in the app. Everything that doesn't need Whisper itself (transcript data, the text, SRT and VTT writers, the model list) lives in `native/core/` so it's tested on every platform, like `curves.h`.

## Models

The user picks one, from **small** up to **turbo**. That is small, medium, large and turbo (large-v3-turbo). Please confirm that's the range you mean.

- Shown with their download sizes before anything downloads, plus a plain note on speed and memory (small is quick on any recent computer, the bigger ones are slower and want more RAM).
- Downloaded on demand from the whisper.cpp model repository, to a `models` folder in the app's data directory. The download shows progress, is written as a `.part` file and renamed when it finishes, and is checked against a SHA-256 (`core/sha256.h` already exists) before it is used.
- Models can be deleted again from settings to get the space back.
- Language is auto-detected by default, with a picker to force one.

## When it runs

During mastering. After the master renders, a background job transcribes the voice track and shows progress in the Render card. It can be cancelled, and it never blocks the render, the MP3 export or the upload.

- It transcribes the cleaned mic track when noise reduction is on, otherwise the raw mic. The music and sound pads stay out of it, and the times still line up with the master because everything is on the same timeline.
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

## Steps

1. Core, with tests. Transcript data, the txt/srt/vtt writers, a reader for `transcript.json`, the model list and the checksum check. Tests cover timestamp formatting, round trips and escaping.
2. Settings. The on/off switch, the model picker, the download with progress, delete, language.
3. Engine. Link whisper.cpp, run it on a background thread, report progress, allow cancel.
4. Hook it into the render. Start the job after the master, show it in the Render card.
5. Editor in the Recordings page, then the export buttons.
6. Licenses. Add whisper.cpp and the Whisper model license to `NOTICE` and the installer's licenses folder.

CI runs the engine on a short clip with the tiny model, to keep the download small. The bigger models are tested by hand.

## Questions to settle

- The model range above (small, medium, large, turbo). Is large wanted, or only small, medium and turbo?
- Transcribe the voice track (the plan above) or the full master with music?
- Should the quantized models (smaller downloads, a little less accurate) be offered, or only the full ones?
- Is publishing the transcript to a podcast host in scope for this, or later?
