// Placeholders for the Mac pieces that arrive in later milestones (docs/plans/macos.md). Each one says plainly that it isn't there
// yet, and the pages that use them already handle "unavailable": the Buzzsprout card says it can't connect, the Mic page says the
// controls aren't found, and Export MP3 explains itself.
#include <memory>

#include "../core/http.h"
#include "http_factory.h"
#include "micctl.h"
#include "mp3.h"

namespace ps {

namespace {
class UnavailableHttp : public Http {
public:
    HttpResponse send(const HttpRequest&) override {
        HttpResponse r;
        r.error = "Web access isn't built into the Mac version yet.";
        return r;
    }
};
}  // namespace

std::unique_ptr<Http> make_http() { return std::make_unique<UnavailableHttp>(); }

namespace credstore {
bool available() { return false; }
std::string load() { return ""; }
bool store(const std::string&) { return false; }
void clear() {}
}  // namespace credstore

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
