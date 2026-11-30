# macOS port plan (Apple silicon)

Status: M0 is proven on a Mac runner. M1 is written and waiting on its first Mac build. The rest is planned. This is the plan agreed before the work started, and the sections below get ticked off as each milestone lands.

## Context

PodStudio runs on Windows only. The roadmap's next item is a Mac version for M-series chips. The redesign is on `main` (not in a release yet), so the Mac work builds on that interface.

The code is in better shape than it sounds. `native/core/` (loudness, limiter, ducking, project files, the PodMic protocol, the updater logic) has no OS code, and the four core tests plus the audio engine already compile anywhere. miniaudio picks CoreAudio on its own off Windows. What's missing is a Mac layer behind interfaces the app already has: a window and graphics backend, dialogs and process helpers, Keychain, an HTTP client, an MP3 encoder, and USB control of the mic.

One constraint shapes everything. Claude works in a Linux container that can't build or run macOS. So every Mac build and test runs on a GitHub Apple silicon runner (macos-latest), and you test the result on your own Mac. Each milestone ends in something CI can prove, and hardware-only items are marked for you.

## Decisions

- **Unsigned for now.** No Apple Developer account yet, so no Developer ID signing or notarization. Builds get an ad-hoc signature (Apple silicon won't run unsigned native code at all) and you approve them once on first launch. The signing steps are written so they switch on later when an account exists. See "Deferred".
- **Updates.** The app downloads the new `.dmg`, checks its SHA-256 (the existing check), opens it, and tells you to drag PodStudio to Applications.
- **MP3.** Bundle LAME (LGPL) as a dynamic library inside the app. Credit it and offer its source in `NOTICE`. It's the same encoder the Linux port will use.
- **Testing.** You download builds from CI, like on Windows.

Defaults I picked, easy to change. macOS 12 or later. Apple silicon only (no Intel or universal build). Cmd+R to record on Mac. Release assets named `PodStudio-<version>-<rev>-arm64.dmg`, and the release called "PodStudio vX" instead of "for Windows".

## Approach

| Area | Choice |
|---|---|
| Window and graphics | `native/app/main_macos.mm`. NSApplication, NSWindow and an MTKView, with Dear ImGui's own `imgui_impl_osx` and `imgui_impl_metal`. Keep the existing scale model by feeding `backingScaleFactor` into `theme::setup`. Add a main menu so Cmd+Q, C, V and A work. |
| Screenshots | An in-app `--screenshot out.png` mode that renders a few frames, reads back the Metal image, writes a PNG and quits. It takes the same `--page`, `--theme`, `--sidebar`, `--scroll`, `--mic` flags. No `screencapture`, which is flaky on CI. |
| Platform helpers | `platform_macos.mm` behind `platform.h`: open and save panels, reveal, open URL, the system dark-mode setting, a `posix_spawn` based `run_process`, `exe_dir`. |
| Token storage | `cred_macos.mm`, Keychain generic password (service "PodStudio", account "Buzzsprout API token"). |
| HTTP | `http_macos.mm` on NSURLSession, which adds no dependency. Must keep the contract in `core/http.h`: never follow redirects (it would leak the token), stream uploads from a file with progress, cap the response size, honor the timeouts. |
| MP3 | `mp3_lame.cpp`. LAME 3.100 built from its pinned tarball in CI as a dylib, bundled in `Contents/Frameworks`. `mp3::available()` is false if it's missing. |
| Mic over USB | `micctl_macos.cpp` on IOKit's HID manager, same `Transport` interface as Windows (details under the mic milestone). |
| Input gain | CoreAudio device volume properties, found by device UID. If the PodMic doesn't expose gain on a Mac, the UI already says "Not available". |
| Noise reduction | Bundle the `deep-filter` binary in `Contents/MacOS` (the existing lookup finds it there with no code change). |
| Bundle | `PodStudio.app/Contents/{Info.plist, MacOS/{PodStudio, deep-filter}, Resources/{PodStudio.icns, licenses/}, Frameworks/libmp3lame.dylib}`, ad-hoc signed. |
| CMake | Split the Windows-only app block into platform branches, enable Objective-C++, link the Apple frameworks, remove the leftover `if(TRUE)`, and move `engine_tests` out of the Windows block. |
| Release | Two build jobs upload artifacts, and one publish job waits for both. `/releases/latest` is shared by both platforms, so one release must carry both platforms' assets. |

## Milestones

Each one is its own PR into the `macos` branch, as the redesign went through `dev`. When you're happy with the Mac version, `macos` is merged into `main` in one go. Sizes are relative (S, M, L).

### M0. CMake and a cheap macOS CI job (S)
- Restructure `native/CMakeLists.txt`. Add a `native-macos` job to `.github/workflows/packages.yml` (macos-14, Ninja, a python venv for the reference data). The Windows job is untouched.
- Run `core_tests`, `buzz_tests`, `update_tests`, `curve_tests` and `engine_tests`. Add `-ffp-contract=off` if the arm64 numbers drift from the tolerances set on MSVC, and loosen a tolerance only with a written reason.
- Let `engine_tests` use miniaudio's null backend (`PODSTUDIO_NULL_AUDIO=1`), since a CI runner has no mic.
- Add a unit test of the PodMic request and reply logic against a fake transport, so the later USB code has a safety net.
- **CI proves:** those five tests pass on arm64 and Windows is unaffected. **You test:** nothing.

### M1. The app launches on a Mac, in demo mode (L)
- Write `main_macos.mm`: the same flags and environment variables as the Windows version (`PODSTUDIO_DEMO`, `PODSTUDIO_UI_SCALE`, and so on), a 1140x620 minimum window, light, dark or follow-the-system appearance, a retina scale change, pausing when the window is hidden, and quit.
- Add simple stubs for the platform, Keychain, HTTP, MP3 and mic pieces so everything links. Each says "unavailable" until its milestone.
- Add `--screenshot` and `native/tools/ci-screenshots.sh`, which takes the same set of shots as the Windows script. Upload them as an artifact.
- **CI proves:** the app starts, all the pages render, and the images exist and aren't blank. **You test:** look at the screenshots, then run the CI build on your Mac (approve it once, see below). Check retina sharpness, resizing, light and dark, and dragging the window.

### M2. Real platform layer, Keychain, HTTP and shared-code fixes (M)
- Finish `platform_macos.mm`, `cred_macos.mm` and `http_macos.mm`. Move `in_demo_mode()` out of the Windows credential file into shared code.
- Fix the Windows wording in shared code: the User-Agent strings (`app.cpp` twice, `page_publish.cpp`), "Windows' Sound settings" in `page_mic.cpp`, "Windows Credential Manager" in `page_publish.cpp`, and `deep-filter.exe` in `page_mix.cpp`.
- Record shortcut: Cmd+R on Mac, with the "Cmd" word on the key cap and tooltips. Make pad hotkeys ignore Cmd. Use one small helper so there is a single place to change it. Check how ImGui 1.91.9 treats Ctrl and Cmd on macOS before relying on `io.KeyCtrl`.
- Make the `app.cpp` unplug check ("PodMic" match) case-insensitive.
- Add `mac_tests.cpp`: Keychain round trip (a temporary keychain in CI), an HTTPS request with a fake token that should come back 401 or 403, redirect refusal, the response cap, `run_process` timeout and exit code, and "no mic" fails cleanly.
- **CI proves:** `mac_tests` passes. **You test:** file dialogs, Cmd+R, copy and paste in text fields, the token showing up in Keychain Access, and connecting to Buzzsprout with your real token.

### M3. Noise reduction and MP3 (M)
- **Noise reduction.** First verify whether DeepFilterNet 0.5.6 publishes a Mac arm64 `deep-filter` binary. My search couldn't confirm it (the Windows one is all the repo script proves). If it exists, pin its SHA-256 and teach `native/tools/fetch-deepfilter.sh` to fetch it (`shasum -a 256` on Mac). If not, build it from source with cargo in CI and cache it. Run it on a short clip in CI with a minimal `PATH`, since apps launched from Finder don't see Homebrew.
- **MP3.** `native/tools/build-lame.sh` builds LAME 3.100 from the pinned tarball as a shared library with an `@rpath` install name. Write `mp3_lame.cpp` for 48 kHz stereo at 128 kbps. Extend `mac_tests` with the MP3 round trip, keeping the Windows tolerances (decoded length 2.9 to 3.3 s) and checking that the encoder delay fits.
- **CI proves:** noise reduction runs on a fixture, and the MP3 round trip passes. **You test:** noise reduction on a real recording, and an exported MP3 you can play.

### M4. The mic: USB control, gain and permission (L, needs your PodMic)
- **USB.** `micctl_macos.cpp` finds the PodMic by vendor and product ID (0x19F7, 0x004A), looks only at vendor-defined interfaces (usage page 0xFF00 or higher), never seizes the device, and never opens keyboard-like interfaces, which could trigger macOS's Input Monitoring prompt. Writes use output reports. Replies come from the input-report callback on a small thread that feeds a queue, and `read()` waits on it with a timeout. It probes each candidate interface the way Windows does and the first one that answers wins.
- **The unknown.** How macOS reports the report-ID byte and the lengths (10, 29, 15, 28) can't be known without the device. The transport handles both forms so the first byte is always the reply ID, and `PODSTUDIO_MIC_DEBUG=1` prints the sizes it sees, so a log from your Mac settles it fast.
- **Gain.** `gain_range`, `gain_get` and `gain_set` through CoreAudio input volume, found from the device's UID. Returns false when the mic doesn't expose it.
- **Permission.** Ask for microphone access before opening the capture device. If it's denied, show a clear in-app message with a button to System Settings. A denied mic otherwise just gives silence with no error. This needs `NSMicrophoneUsageDescription` in `Info.plist`.
- Check what happens on a USB unplug, and that the 10 ms audio period is accepted.
- Add `native/tests/MAC_MANUAL.md`, a checklist for you.
- **CI proves:** it builds, the fake-transport test passes, and "no mic" is handled. **You test:** everything with the real PodMic, listed in the checklist.

### M5. Bundle, dmg, release and updater (L)
- A `native/tools/make-app-bundle.sh` (or a CMake install step) builds the `.app`: the `Info.plist` from a template with the version filled in, an `.icns` made with `iconutil` from `docs/images/icon.png`, the licenses, the bundled `deep-filter` and `libmp3lame.dylib`. Sign it ad hoc (`codesign -s -`). Build the dmg with `hdiutil`, plus a `.sha256` file.
- Entitlements for the audio input go in `native/macos/entitlements.plist` now, so signing later is a switch, not a rewrite.
- **Release job.** Split into `build-windows`, `build-macos` and one `publish` job that `needs` both and runs the release step once, on a version tag or the `[release]` marker. Rename the release, and rewrite `native/RELEASE_NOTES.md` for both platforms.
- **Updater** (`native/core/updates.cpp`): make the installer name per platform (`...-arm64.dmg` on Mac, the existing `x64-setup.exe` on Windows), fix the "-x64-" slicing and the "no installer for Windows" message, and keep the `.sha256` rule and the GitHub host allowlist. `update_tests.cpp` currently asserts the dmg name is rejected, so it changes.
- **Update flow** (`app.cpp`): download, verify, `open` the dmg, and show "Drag PodStudio to Applications, then relaunch". Move the update cache to `~/Library/Caches/PodStudio` (today it would land inside the app bundle).
- **CI proves:** an ad-hoc signed dmg is built, `codesign --verify` passes, `otool -L` shows only system libraries plus the bundled LAME, and `update_tests` cover both patterns. **You test:** download the dmg from CI, approve it, drag to Applications, and launch from Finder (so the minimal `PATH` is real), then run through the app.

### M6. Docs and licensing (S)
- Update `docs/ROADMAP.md`, the README (a Mac section that includes the one-time approval steps below), and `native/README.md`.
- `NOTICE`: the DeepFilterNet binary is re-signed on Mac (the current text says the Windows installer bundles it unmodified), LAME's LGPL text and a source offer, and the Cousine license, which is missing today. Copy the licenses into `Contents/Resources/licenses/`.
- Move macOS to Done only after you've signed off on M4 and M5.

## First launch on your Mac (unsigned build)

Because there's no Apple Developer ID, macOS will warn that it can't check the app. Open it once through System Settings, Privacy & Security, "Open Anyway" after the first blocked launch. On recent macOS versions the old right-click Open shortcut may no longer work. Another option is `xattr -dr com.apple.quarantine /Applications/PodStudio.app` in Terminal. I'll put whichever works in the README after you've tried it.

## Verification

- Every PR. The Windows job stays green, the macOS job runs the tests (`mac_tests` too from M2), and screenshots are uploaded as an artifact. The screenshot script fails on missing or flat images.
- Release candidate. `codesign --verify --deep --strict`, an `otool -L` check, and the manual checklist on your Mac, with and without the PodMic.
- I'll download and read the CI screenshots the way I did for the redesign, and I'll tell you what's actually in them.

## Risks

| Risk | What we do |
|---|---|
| USB report-ID and length behavior differs from Windows | Handle both forms in the transport, add the debug log, and iterate with your device. The fake-transport test covers the logic. |
| The PodMic doesn't expose input gain to CoreAudio | The UI says "Not available". It might simply not be there on Mac. |
| No Mac arm64 DeepFilterNet binary | Verify first (M3), else build from source in CI, or ship Mac without noise reduction at first and say so. |
| arm64 changes the numbers in the loudness tests | `-ffp-contract=off` first, then justified tolerance changes. |
| Input Monitoring prompt from opening the wrong USB interface | Open only vendor-defined interfaces. Check by hand. |
| LGPL compliance for LAME | Dynamic library, a source offer in `NOTICE`, a pinned source URL. |
| A shared release with one platform's assets missing breaks the updater for the other | One publish job that waits for both builds. |
| More Windows assumptions in shared code that nobody found yet | Search `native/` for `_WIN32`, `.exe`, `USERPROFILE` and "Windows" in M2. |
| Screenshot readback differs from the on-screen picture | Same render path. Compare one by hand. |

## Deferred

- **Developer ID signing and notarization.** Needs the Apple Developer Program. When you have it, the CI job gets steps for a temporary keychain from a secret, inside-out `codesign` with the hardened runtime and the entitlements file, `notarytool`, `stapler` and `spctl`, gated on the secrets being present so forks and PRs still build.
- Sparkle for in-app updates, an Intel or universal build, and `.m4a` import through AudioToolbox.

## Critical files

- `native/CMakeLists.txt`, `.github/workflows/packages.yml`
- New: `native/app/main_macos.mm`, `platform_macos.mm`, `cred_macos.mm`, `http_macos.mm`, `micctl_macos.cpp`, `mp3_lame.cpp`, `native/tests/mac_tests.cpp`, `native/tools/{ci-screenshots.sh,build-lame.sh,make-app-bundle.sh}`, `native/macos/{Info.plist.in,entitlements.plist}`
- Shared code to touch: `native/core/updates.cpp` and `tests/update_tests.cpp`, `native/app/app.cpp` (update flow, shortcut, User-Agent, unplug check), `page_mic.cpp`, `page_publish.cpp`, `page_mix.cpp`, `page_session.cpp`, `native/tools/fetch-deepfilter.sh`, `NOTICE`, `docs/ROADMAP.md`, `README.md`
- Interfaces the Mac files implement (unchanged): `app/platform.h`, `http_factory.h`, `mp3.h`, `micctl.h`, `core/http.h`
