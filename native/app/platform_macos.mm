// The Mac side of platform.h: where the program is, dark mode, the open and save panels, opening links and folders, and
// running other programs.
#import <Cocoa/Cocoa.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <mach-o/dyld.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstring>

#include "platform.h"

extern char** environ;

namespace platform {

namespace {
// "*.wav;*.mp3" -> the content types the panel should allow. "*.*" or an empty list means any file.
NSArray<UTType*>* types_for(const char* patterns) {
    NSMutableArray<UTType*>* out = [NSMutableArray array];
    if (!patterns) return nil;
    std::string p = patterns;
    size_t start = 0;
    while (start <= p.size()) {
        size_t end = p.find(';', start);
        if (end == std::string::npos) end = p.size();
        std::string one = p.substr(start, end - start);
        const size_t dot = one.find_last_of('.');
        if (dot != std::string::npos) {
            const std::string ext = one.substr(dot + 1);
            if (ext == "*") return nil;
            UTType* t = [UTType typeWithFilenameExtension:[NSString stringWithUTF8String:ext.c_str()]];
            if (t) [out addObject:t];
        }
        start = end + 1;
    }
    return out.count ? out : nil;
}

// The panels need the main thread. The app draws on it, so this is normally a direct call.
template <class F> std::string on_main(F f) {
    __block std::string result;
    if ([NSThread isMainThread]) result = f();
    else dispatch_sync(dispatch_get_main_queue(), ^{ result = f(); });
    return result;
}
}  // namespace

bool system_prefers_dark() {
    // The global "AppleInterfaceStyle" is "Dark" in dark mode and missing in light mode. It follows the automatic day/night
    // setting, and it is the system's choice even when this app overrides its own appearance.
    NSString* style = [[NSUserDefaults standardUserDefaults] stringForKey:@"AppleInterfaceStyle"];
    return style != nil && [style caseInsensitiveCompare:@"Dark"] == NSOrderedSame;
}

std::string exe_dir() {
    char buf[PATH_MAX];
    uint32_t size = sizeof buf;
    if (_NSGetExecutablePath(buf, &size) != 0) return ".";
    char real[PATH_MAX];
    const std::string path = realpath(buf, real) ? real : buf;      // follow symlinks, so a bundle's own folder is found
    const size_t slash = path.find_last_of('/');
    return slash == std::string::npos ? "." : path.substr(0, slash);
}

std::string open_file_dialog(const char* title, const char*, const char* patterns) {
    return on_main([&]() -> std::string {
        @autoreleasepool {
            NSOpenPanel* panel = [NSOpenPanel openPanel];
            panel.canChooseFiles = YES; panel.canChooseDirectories = NO; panel.allowsMultipleSelection = NO;
            if (title) panel.message = [NSString stringWithUTF8String:title];
            NSArray<UTType*>* t = types_for(patterns);
            if (t) panel.allowedContentTypes = t;
            if ([panel runModal] != NSModalResponseOK || panel.URL == nil) return "";
            return panel.URL.path.UTF8String ? panel.URL.path.UTF8String : "";
        }
    });
}

std::string save_file_dialog(const char* title, const char*, const char* patterns, const char* default_name) {
    return on_main([&]() -> std::string {
        @autoreleasepool {
            NSSavePanel* panel = [NSSavePanel savePanel];
            if (title) panel.message = [NSString stringWithUTF8String:title];
            if (default_name && *default_name) panel.nameFieldStringValue = [NSString stringWithUTF8String:default_name];
            NSArray<UTType*>* t = types_for(patterns);
            if (t) panel.allowedContentTypes = t;
            if ([panel runModal] != NSModalResponseOK || panel.URL == nil) return "";
            return panel.URL.path.UTF8String ? panel.URL.path.UTF8String : "";
        }
    });
}

void reveal(const std::string& path) {
    @autoreleasepool {
        NSString* p = [NSString stringWithUTF8String:path.c_str()];
        if (!p) return;
        BOOL is_dir = NO;
        const BOOL exists = [[NSFileManager defaultManager] fileExistsAtPath:p isDirectory:&is_dir];
        NSURL* url = [NSURL fileURLWithPath:p];
        if (exists && !is_dir) [[NSWorkspace sharedWorkspace] activateFileViewerSelectingURLs:@[ url ]];   // show the file in its folder
        else [[NSWorkspace sharedWorkspace] openURL:url];                                                  // open the folder
    }
}

void open_url(const std::string& url) {
    @autoreleasepool {
        NSString* s = [NSString stringWithUTF8String:url.c_str()];
        NSURL* u = s ? [NSURL URLWithString:s] : nil;
        if (u) [[NSWorkspace sharedWorkspace] openURL:u];
    }
}

bool start_detached(const std::string& exe, const std::vector<std::string>& args) {
    std::vector<char*> argv;
    std::vector<std::string> keep;
    keep.push_back(exe);
    for (auto& a : args) keep.push_back(a);
    for (auto& a : keep) argv.push_back(const_cast<char*>(a.c_str()));
    argv.push_back(nullptr);
    posix_spawnattr_t attr;
    posix_spawnattr_init(&attr);
    posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETSID);                  // its own session, so it outlives this program
    pid_t pid = 0;
    const int rc = posix_spawn(&pid, exe.c_str(), nullptr, &attr, argv.data(), environ);
    posix_spawnattr_destroy(&attr);
    return rc == 0;
}

bool installed_by_setup() { return false; }

int run_process(const std::vector<std::string>& args, std::string& output, int timeout_seconds) {
    if (args.empty()) return -1;
    int fds[2];
    if (pipe(fds) != 0) return -1;
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, fds[1], 1);                     // output and errors share one pipe, like the Windows version
    posix_spawn_file_actions_adddup2(&fa, fds[1], 2);
    posix_spawn_file_actions_addclose(&fa, fds[0]);
    posix_spawn_file_actions_addclose(&fa, fds[1]);
    posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
    std::vector<char*> argv;
    for (auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
    argv.push_back(nullptr);
    pid_t pid = 0;
    const bool has_slash = args[0].find('/') != std::string::npos;
    const int rc = has_slash ? posix_spawn(&pid, args[0].c_str(), &fa, nullptr, argv.data(), environ)
                             : posix_spawnp(&pid, args[0].c_str(), &fa, nullptr, argv.data(), environ);
    posix_spawn_file_actions_destroy(&fa);
    close(fds[1]);
    if (rc != 0) { close(fds[0]); return -1; }
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(timeout_seconds);
    char buf[4096];
    bool timed_out = false;
    for (;;) {                                                            // keep reading so the child never blocks on a full pipe
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()).count();
        if (left <= 0) { timed_out = true; break; }
        pollfd p{fds[0], POLLIN, 0};
        const int r = poll(&p, 1, int(std::min<long long>(left, 100)));
        if (r < 0 && errno == EINTR) continue;
        if (r < 0) break;
        if (r > 0) {
            const ssize_t n = read(fds[0], buf, sizeof buf);
            if (n > 0) output.append(buf, size_t(n));
            else if (n == 0) break;                                       // the child closed its end: it is finishing
        }
    }
    close(fds[0]);
    int status = 0;
    while (!timed_out) {                                                  // the output has ended, but the program may still be running
        const pid_t w = waitpid(pid, &status, WNOHANG);
        if (w == pid) break;
        if (w < 0 && errno != EINTR) return -1;
        if (std::chrono::steady_clock::now() > deadline) timed_out = true;
        else usleep(10000);
    }
    if (timed_out) { kill(pid, SIGKILL); waitpid(pid, nullptr, 0); return -1; }
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    if (WIFSIGNALED(status)) return 128 + WTERMSIG(status);
    return -1;
}

}  // namespace platform
