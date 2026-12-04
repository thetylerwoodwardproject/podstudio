// The Mac platform layer: running programs, the Keychain, HTTP over NSURLSession, and "no mic" failing cleanly. The HTTP checks
// talk to github.com and api.buzzsprout.com, so they need a network, like the Windows tests of the same layer.
#include <chrono>
#include <cstdio>
#include <string>
#include <vector>

#include "../app/http_factory.h"
#include "../app/micctl.h"
#include "../app/mp3.h"
#include "../app/platform.h"

static int fails = 0, checks = 0;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; std::printf("FAIL line %d: %s  ", __LINE__, #c); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

using namespace ps;

static long long ms_since(std::chrono::steady_clock::time_point t0) {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
}

int main() {
    // ---- run_process
    {
        std::string out;
        CHECK(platform::run_process({"/bin/echo", "hello"}, out, 10) == 0 && out == "hello\n", "echo gave exit 0 and its text (%s)", out.c_str());
        out.clear();
        CHECK(platform::run_process({"/bin/sh", "-c", "exit 3"}, out, 10) == 3, "the exit code comes back");
        out.clear();
        CHECK(platform::run_process({"/bin/sh", "-c", "echo oops 1>&2"}, out, 10) == 0 && out == "oops\n", "errors are captured with the output (%s)", out.c_str());
        out.clear();
        CHECK(platform::run_process({"echo", "path"}, out, 10) == 0 && out == "path\n", "a bare program name is found on the PATH");
        out.clear();
        const auto t0 = std::chrono::steady_clock::now();
        CHECK(platform::run_process({"/bin/sh", "-c", "sleep 30"}, out, 1) == -1, "a program that outlives the timeout is stopped, result -1");
        const long long ms = ms_since(t0);
        CHECK(ms >= 900 && ms < 5000, "and it waited about the timeout (%lld ms)", ms);
        out.clear();
        CHECK(platform::run_process({"/no/such/program"}, out, 5) == -1, "a program that can't start gives -1");
        out.clear();
        CHECK(platform::run_process({"/bin/sh", "-c", "head -c 3000000 /dev/zero"}, out, 20) == 0 && out.size() == 3000000, "a large output doesn't stall the child (%zu bytes)", out.size());
        out.clear();
        CHECK(platform::run_process({"/bin/cat"}, out, 5) == 0 && out.empty(), "a program that reads its input gets none, not a hang");
        CHECK(platform::run_process({}, out, 5) == -1, "no program at all is -1");
    }

    // ---- the Keychain (CI makes a temporary keychain; on a developer's Mac the real item is put back afterwards)
    {
        const std::string before = credstore::load();
        CHECK(credstore::available(), "the Keychain is available");
        credstore::clear();
        CHECK(credstore::load().empty(), "cleared means empty");
        CHECK(credstore::store("tok-1234 \xc3\xbc"), "a token can be stored");
        CHECK(credstore::load() == "tok-1234 \xc3\xbc", "and it reads back unchanged, UTF-8 included");
        CHECK(credstore::store("second"), "storing again replaces it");
        CHECK(credstore::load() == "second", "the new value wins");
        credstore::clear();
        CHECK(credstore::load().empty(), "clear removes it");
        if (!before.empty()) credstore::store(before);
    }

    // ---- HTTP
    {
        auto http = make_http();
        {
            HttpRequest r; r.url = "https://api.buzzsprout.com/api/podcasts.json"; r.timeout_seconds = 30;
            r.headers = {{"Authorization", "Token token=not-a-real-token"}, {"User-Agent", "PodStudio-tests"}};
            HttpResponse a = http->send(r);
            CHECK(a.error.empty() && (a.status == 401 || a.status == 403), "a fake token is refused: status %d, error '%s'", a.status, a.error.c_str());
            CHECK(!a.headers.empty(), "headers come back");
            for (auto& kv : a.headers) { bool lower = true; for (char c : kv.first) if (c >= 'A' && c <= 'Z') lower = false; CHECK(lower, "header key '%s' is lower-case", kv.first.c_str()); }
        }
        {
            HttpRequest r; r.url = "https://github.com/thetylerwoodwardproject/podstudio/archive/refs/heads/main.zip"; r.timeout_seconds = 30;
            r.headers = {{"User-Agent", "PodStudio-tests"}, {"Authorization", "Token token=must-not-travel"}};
            HttpResponse a = http->send(r);
            CHECK(a.status == 301 || a.status == 302 || a.status == 307, "a redirect is returned, not followed (status %d, error '%s')", a.status, a.error.c_str());
            CHECK(a.headers.count("location") == 1, "with its Location header");
        }
        {
            HttpRequest r; r.url = "https://api.github.com/repos/thetylerwoodwardproject/podstudio"; r.timeout_seconds = 30; r.max_response_bytes = 100;
            r.headers = {{"User-Agent", "PodStudio-tests"}};
            HttpResponse a = http->send(r);
            CHECK(a.status == 0 && a.error.find("larger") != std::string::npos && a.body.empty(), "an over-size response is an error, not a partial body (status %d, '%s')", a.status, a.error.c_str());
        }
        {
            HttpRequest r; r.url = "https://api.github.com/repos/thetylerwoodwardproject/podstudio"; r.timeout_seconds = 30;
            r.headers = {{"User-Agent", "PodStudio-tests"}};
            uint64_t got = 0; r.on_receive = [&](uint64_t g, uint64_t) { got = g; };
            HttpResponse a = http->send(r);
            CHECK(a.status == 200 && !a.body.empty() && got == a.body.size(), "a plain GET works and reports its progress (status %d, %llu of %zu)", a.status, static_cast<unsigned long long>(got), a.body.size());
        }
        {
            HttpRequest r; r.url = "not a url"; HttpResponse a = http->send(r);
            CHECK(a.status == 0 && !a.error.empty(), "an invalid URL is an error");
            HttpRequest q; q.url = "https://no-such-host.invalid/"; q.timeout_seconds = 15; HttpResponse b = http->send(q);
            CHECK(b.status == 0 && !b.error.empty(), "an unreachable host is an error ('%s')", b.error.c_str());
            HttpRequest f; f.method = "POST"; f.url = "https://api.buzzsprout.com/"; f.body_file = "/no/such/file"; HttpResponse c = http->send(f);
            CHECK(c.status == 0 && c.error.find("couldn't read") != std::string::npos, "a missing upload file is an error ('%s')", c.error.c_str());
        }
    }

    // ---- no mic: the stubs (until the USB milestone) must fail with a message, never crash
    {
        std::string err;
        CHECK(connect_mic(err) == nullptr && !err.empty(), "no mic link, with a reason");
        InputInfo in; GainRange g; float db = 0;
        CHECK(!gain_range(in, g) && !gain_get(in, db) && !gain_set(in, 0.f), "no gain control without a mic");
    }

    std::printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
