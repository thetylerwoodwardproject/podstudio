// The Mac side of platform.h. A few small things are real already (where the program is, whether the system is in dark mode,
// opening links and folders). The dialogs and running other programs come in the next milestone.
#import <Cocoa/Cocoa.h>

#include <limits.h>
#include <mach-o/dyld.h>
#include <stdlib.h>

#include "platform.h"

namespace platform {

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

std::string open_file_dialog(const char*, const char*, const char*) { return ""; }                    // next milestone
std::string save_file_dialog(const char*, const char*, const char*, const char*) { return ""; }       // next milestone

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

bool start_detached(const std::string&, const std::vector<std::string>&) { return false; }            // next milestone
bool installed_by_setup() { return false; }
int run_process(const std::vector<std::string>&, std::string& output, int) {                          // next milestone
    output = "Running other programs isn't built into the Mac version yet.";
    return -1;
}

}  // namespace platform
