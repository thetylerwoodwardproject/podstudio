// The PodMic request and reply logic over a fake transport, with no USB and no hardware. It pins down what Mic::xfer does today
// (drain before writing, skip replies with the wrong id, time out, fail cleanly), so a new transport (IOKit on the Mac) can be
// checked against the same behavior.
#include <chrono>
#include <cstdio>
#include <cstring>
#include <deque>
#include <functional>
#include <string>
#include <thread>
#include <vector>

#include "../core/podmic.h"

using namespace ps::podmic;
static int fails = 0, checks = 0;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; std::printf("FAIL line %d: %s  ", __LINE__, #c); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)
#define THROWS(expr) [&] { try { (void)(expr); } catch (const Error&) { return true; } return false; }()

using Bytes = std::vector<uint8_t>;

// What the mic answers to a request of report id `r` is a report with the id one lower (0x08 -> 0x07, and so on).
static uint8_t reply_id_for(uint8_t r) { return r == R_SVC ? 0x01 : r == R_DSP ? 0x03 : r == R_ACC ? 0x05 : 0x07; }
static Bytes reply(uint8_t request_id, char status, Bytes data = {}) {
    Bytes b = {reply_id_for(request_id), 0x00, uint8_t(status)};
    b.insert(b.end(), data.begin(), data.end());
    return b;
}

struct Fake : Transport {
    std::deque<Bytes> in;                                     // input reports waiting to be read
    std::vector<Bytes> written;                               // output reports sent, in order
    std::vector<std::string> log;                             // "drain" / "write", in order
    std::function<void(Fake&, const Bytes&)> on_write;        // called after each write, may queue replies
    bool fail_write = false, fail_read = false;

    void drain() override { log.push_back("drain"); in.clear(); }
    bool write(const uint8_t* d, size_t n) override {
        log.push_back("write");
        if (fail_write) return false;
        written.emplace_back(d, d + n);
        if (on_write) on_write(*this, written.back());
        return true;
    }
    int read(uint8_t* buf, size_t cap, int timeout_ms) override {
        if (fail_read) return -1;
        if (in.empty()) { std::this_thread::sleep_for(std::chrono::milliseconds(std::min(timeout_ms, 5))); return 0; }
        Bytes r = in.front(); in.pop_front();
        const size_t n = std::min(cap, r.size());
        std::memcpy(buf, r.data(), n);
        return int(n);
    }
};

int main() {
    // ---- report framing
    {
        const Bytes p = param_report(P_HPF, 0x01);
        CHECK(p.size() == 28 && p[0] == R_PARAM && p[1] == P_HPF && p[2] == 0x01, "param report is 28 bytes: id, param, op, zero padding");
        const Bytes d = dsp_report(COMP, 0x03, 0x00);
        CHECK(d.size() == 29 && d[0] == R_DSP && d[1] == COMP && d[2] == 0x03, "dsp report is 29 bytes");
    }

    // ---- a plain request and reply
    {
        Fake f;
        f.on_write = [](Fake& t, const Bytes& w) { t.in.push_back(reply(w[0], 'A', {0x01, 0x05})); };
        Mic m(&f);
        CHECK(m.hpf() == true, "answer data 1 reads as on");
        CHECK(f.written.size() == 1 && f.written[0] == param_report(P_HPF, 0x01), "the request goes out unchanged");
        CHECK(f.log.size() == 2 && f.log[0] == "drain" && f.log[1] == "write", "input is drained before the request is written");
    }

    // ---- a set writes the right bytes and wants an ack
    {
        Fake f;
        f.on_write = [](Fake& t, const Bytes& w) { t.in.push_back(reply(w[0], 'A')); };
        Mic m(&f);
        m.set_hpf(true);
        CHECK(f.written.size() == 1 && f.written[0].size() == 28 && f.written[0][0] == R_PARAM && f.written[0][1] == P_HPF
              && f.written[0][2] == 0x00 && f.written[0][3] == 1, "set_hpf(true) sends [0x08, HPF, set, 1, ...]");
        m.set_monitor_mix(250);
        CHECK(f.written.back()[3] == 100, "monitor mix is clamped to 0..100");
    }

    // ---- stale input from an earlier request is thrown away, not mistaken for the answer
    {
        Fake f;
        f.in.push_back(reply(R_PARAM, 'A', {0x01}));                                  // a leftover "on" with the right id
        f.on_write = [](Fake& t, const Bytes& w) { t.in.push_back(reply(w[0], 'A', {0x00})); };
        Mic m(&f);
        CHECK(m.hpf() == false, "the leftover was drained, the real answer (off) was used");
    }

    // ---- replies for something else are skipped until the right one arrives
    {
        Fake f;
        f.on_write = [](Fake& t, const Bytes& w) {
            t.in.push_back(reply(R_DSP, 'A', {0x01}));                                // wrong id, e.g. a late answer to a DSP request
            t.in.push_back(reply(w[0], 'A', {0x00}));
        };
        Mic m(&f);
        CHECK(m.hpf() == false, "the wrong-id report was skipped");
    }

    // ---- a short or empty reply
    {
        Fake f;
        f.on_write = [](Fake& t, const Bytes& w) { t.in.push_back(Bytes{reply_id_for(w[0]), 0x00, 'A'}); };   // 3 bytes: acked, no data
        Mic m(&f);
        CHECK(m.hpf() == false, "an ack with no data reads as 0");
        Fake g;
        g.on_write = [](Fake& t, const Bytes& w) { t.in.push_back(Bytes{reply_id_for(w[0])}); };                // 1 byte: no status at all
        Mic n(&g);
        CHECK(THROWS(n.hpf()), "a reply with no status byte is an error");
    }

    // ---- the device says no
    {
        Fake f;
        f.on_write = [](Fake& t, const Bytes& w) { t.in.push_back(reply(w[0], 'N')); };
        Mic m(&f);
        CHECK(THROWS(m.hpf()), "a status other than 'A' is an error");
        CHECK(THROWS(m.set_mute(true)), "a refused set is an error");
    }

    // ---- no answer at all
    {
        Fake f;                                                                       // never replies
        Mic m(&f);
        const auto t0 = std::chrono::steady_clock::now();
        CHECK(THROWS(m.xfer(param_report(P_HPF, 0x01), 60)), "a silent mic times out");
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
        CHECK(ms >= 50 && ms < 1000, "and it waited about the timeout, not forever (%lld ms)", static_cast<long long>(ms));
    }

    // ---- transport failures
    {
        Fake f; f.fail_write = true;
        Mic m(&f);
        CHECK(THROWS(m.hpf()), "a failed write is an error");
        Fake g; g.fail_read = true;
        Mic n(&g);
        CHECK(THROWS(n.hpf()), "a failed read is an error");
        Mic none(nullptr);
        CHECK(THROWS(none.hpf()), "a mic with no transport is an error, not a crash");
    }

    // ---- read_state is best effort: things the mic won't answer stay empty
    {
        Fake f;
        f.on_write = [](Fake& t, const Bytes& w) { t.in.push_back(reply(w[0], 'N')); };
        Mic m(&f);
        const Mic::State s = m.read_state();
        CHECK(!s.hpf && !s.mute && !s.monitoring && !s.processing && !s.advanced, "refused flags stay empty");
        CHECK(!s.monitor_mix && !s.depth && !s.sparkle && !s.punch && !s.comp_on && !s.bottom_on, "refused values stay empty");

        Fake g;
        g.on_write = [](Fake& t, const Bytes& w) { t.in.push_back(reply(w[0], 'A', {0x01, 0x32})); };
        Mic n(&g);
        const Mic::State a = n.read_state();
        CHECK(a.hpf && *a.hpf && a.comp_on && *a.comp_on, "answered flags are filled in");
    }

    std::printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
