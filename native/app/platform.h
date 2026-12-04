// The few platform-specific helpers (opening folders and links, starting the installer).
#pragma once
#include <string>
#include <vector>

namespace platform {

// Words that differ by system. The record shortcut is Ctrl+R on Windows and Cmd+R on a Mac (Dear ImGui reports Cmd as "Ctrl"
// there, so the key handling is the same on both and only the label changes).
#ifdef __APPLE__
inline const char* shortcut_key() { return "Cmd"; }
inline const char* app_kind() { return "Mac desktop app"; }
inline const char* credential_store_name() { return "the Mac Keychain"; }
inline const char* sound_settings_name() { return "the Mac's Sound settings"; }
inline const char* denoise_binary() { return "deep-filter"; }
#else
inline const char* shortcut_key() { return "Ctrl"; }
inline const char* app_kind() { return "Windows desktop app"; }
inline const char* credential_store_name() { return "Windows Credential Manager"; }
inline const char* sound_settings_name() { return "Windows' Sound settings"; }
inline const char* denoise_binary() { return "deep-filter.exe"; }
#endif

bool system_prefers_dark();                              // the OS is set to dark mode for apps (true if it can't tell)
std::string exe_dir();                                   // folder holding PodStudio.exe
// Native "Open" / "Save" dialogs. `patterns` like "*.wav;*.mp3". Return "" if cancelled or unavailable.
std::string open_file_dialog(const char* title, const char* description, const char* patterns);
std::string save_file_dialog(const char* title, const char* description, const char* patterns, const char* default_name);
void reveal(const std::string& path);                    // show a file or folder in the file manager
void open_url(const std::string& url);
// Runs a program to completion with no console window. Returns its exit code, or -1 if it couldn't start or timed out.
// Starts a program that outlives this one (the installer during an update). False if it couldn't start.
bool start_detached(const std::string& exe, const std::vector<std::string>& args);
bool installed_by_setup();                                // this copy has an uninstaller beside it, so it can update itself
int run_process(const std::vector<std::string>& args, std::string& output, int timeout_seconds);

}  // namespace platform
