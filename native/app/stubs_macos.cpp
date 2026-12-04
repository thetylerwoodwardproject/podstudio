// Placeholders for the Mac pieces that arrive in later milestones (docs/plans/macos.md). Each one says plainly that it isn't there
// yet, and the pages that use them already handle "unavailable": the Mic page says the controls aren't found, and Export MP3
// explains itself.
#include <memory>

#include "../core/http.h"
#include "http_factory.h"
#include "micctl.h"
#include "mp3.h"

namespace ps {

std::unique_ptr<MicLink> connect_mic(std::string& error) {
    error = "USB control of the mic isn't built into the Mac version yet.";
    return nullptr;
}
bool mic_hid_present() { return false; }
bool gain_range(const InputInfo&, GainRange&) { return false; }
bool gain_get(const InputInfo&, float&) { return false; }
bool gain_set(const InputInfo&, float) { return false; }

}  // namespace ps

namespace mp3 {
bool available() { return false; }
std::string encode(const ps::Audio&, const std::string&, int) { return "MP3 export isn't built into the Mac version yet."; }
}  // namespace mp3
