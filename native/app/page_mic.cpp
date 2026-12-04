#include <algorithm>
#include <cmath>
#include <cstdio>

#include "../core/curves.h"
#include "app.h"
#include "platform.h"
#include "theme.h"

using namespace theme;

namespace ps {

namespace {

struct Field { const char* block; const char* field; const char* title; float lo, hi; const char* fmt; };

const Field kComp[] = {{"comp", "threshold", "Threshold", -60, 0, "%.1f dB"}, {"comp", "ratio", "Ratio", 1.5f, 4.5f, "%.2f : 1"},
                       {"comp", "attack", "Attack", 0.1f, 10, "%.1f ms"}, {"comp", "release", "Release", 5, 200, "%.0f ms"},
                       {"comp", "gain", "Make-up gain", 0, 9, "%.1f dB"}};
const Field kGate[] = {{"gate", "threshold", "Threshold", -60, 0, "%.1f dB"}, {"gate", "range", "Range", -100, 0, "%.0f dB"},
                       {"gate", "attack", "Attack", 0.1f, 1000, "%.0f ms"}, {"gate", "hold", "Hold", 0.05f, 2, "%.2f s"},
                       {"gate", "release", "Release", 0.05f, 2, "%.2f s"}, {"gate", "hysteresis", "Hysteresis", 0, 100, "%.0f %%"}};
const Field kExc[] = {{"exciter", "harmonics", "Harmonics", 0, 100, "%.0f %%"}, {"exciter", "tune", "Tune", 600, 5000, "%.0f Hz"}};
const Field kBot[] = {{"bottom", "drive", "Drive", 0, 100, "%.0f %%"}, {"bottom", "tune", "Tune", 60, 312, "%.0f Hz"}};

// The colour each stage wears in the chain, the curves and the card headers.
constexpr unsigned kHpfColor = 0xa1a1aa, kGateColor = 0x4fd8eb, kCompColor = 0xffb454, kExcColor = 0xb48bff, kBotColor = 0xff7ad9;

// A stage in the chain: a dot (filled when on), the name (struck through when off). Returns true when clicked.
bool stage_button(const char* label, unsigned color, bool on) {
    color = accent(color);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 ts = ui::text_size(fonts.semibold, label);
    const float h = px(34), w = ts.x + px(46);
    ImVec2 p = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton(label, ImVec2(w, h));
    const bool hov = ImGui::IsItemHovered();
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), hex(hov ? kMuted : kRaised), px(9));
    dl->AddRect(p, ImVec2(p.x + w, p.y + h), hex(kLine2), px(9));
    const ImVec2 c(p.x + px(18), p.y + h / 2);
    if (on) dl->AddCircleFilled(c, px(4.5f), hex(color), 16); else dl->AddCircle(c, px(4.5f), hex(color), 16, px(1.5f));
    const ImU32 tc = on ? hex(kText) : hex(kFaint);
    const float ty = p.y + (h - ts.y) / 2;
    ui::text_at(dl, fonts.semibold, ImVec2(p.x + px(32), ty), tc, label);
    if (!on) dl->AddLine(ImVec2(p.x + px(32), p.y + h / 2), ImVec2(p.x + px(32) + ts.x, p.y + h / 2), hex(kFaint, 0.7f), 1.f);
    return pressed;
}

}  // namespace

void App::page_mic(ImVec2 avail) {
    const bool ok = mic_state_ == 2 && mic_link_;
    const float gap = px(16);
    ImGui::BeginChild("##micscroll", avail, ImGuiChildFlags_None);
    const float W = avail.x - px(14);                     // leave room for the scrollbar
    const float colw = (W - gap) / 2;
    ImDrawList* dl = ImGui::GetWindowDrawList();

    // ---- banner
    if (!ok) {
        ImVec2 p = ImGui::GetCursorScreenPos();
        std::string msg;
        if (mic_state_ == 1) msg = "Connecting to the PodMic's controls...";
        else if (mic_state_ == 3) { std::lock_guard<std::mutex> l(mic_mu_); msg = mic_error_.empty() ? "The mic's controls didn't answer." : mic_error_; }
        else msg = "PodMic USB not detected. Plug it in to control its on-board processing.";
        const float h = px(44);
        dl->AddRectFilled(p, ImVec2(p.x + W, p.y + h), hex(kWarnBg), px(10));
        dl->AddRect(p, ImVec2(p.x + W, p.y + h), hex(kWarnLine), px(10));
        ui::text_at(dl, fonts.body, ImVec2(p.x + px(16), p.y + (h - ui::text_size(fonts.body, msg.c_str()).y) / 2), hex(kWarnText), msg.c_str());
        ImGui::Dummy(ImVec2(W, h + px(12)));
    }
    auto get_flag = [&](const char* k) { auto it = mic_flags_.find(k); return it != mic_flags_.end() && it->second; };
    auto get_val = [&](const char* block, const char* field) -> float {
        auto it = mic_vals_.find(std::string(block) + "." + field);
        return it != mic_vals_.end() ? it->second : float(podmic::default_value(block, field));
    };

    // a bordered row with a label, a dimmer line and a switch that writes to the mic
    auto toggle_row = [&](const char* label, const char* sub, const char* key, float width, const std::function<void(podmic::Mic&, bool)>& apply) {
        bool v = get_flag(key);
        if (ui::setting_toggle(key, label, sub, &v, width, ok)) { mic_flags_[key] = v; mic_write("toggle", [&](podmic::Mic& m) { apply(m, v); }); }
    };
    // switch a processing stage on or off in the mic
    auto set_stage = [&](const char* block, bool v) {
        mic_flags_[std::string(block) + "_on"] = v;
        const std::string blk = block;
        mic_write("enable", [blk, v](podmic::Mic& m) { m.set_enabled(blk, v); });
    };
    // one slider of a block, written to the mic through the debounced queue
    auto field_row = [&](const Field& f, float w, bool enabled) {
        const std::string key = std::string(f.block) + "." + f.field;
        float v = get_val(f.block, f.field);
        if (!ok || !enabled) ImGui::BeginDisabled();
        if (ui::slider_row(f.title, &v, f.lo, f.hi, f.fmt, w)) {
            mic_vals_[key] = v;
            const std::string blk = f.block, fld = f.field; const double dv = v;
            mic_queue(key, [blk, fld, dv](podmic::Mic& m) { m.set_field(blk, fld, dv); });
        }
        if (!ok || !enabled) ImGui::EndDisabled();
    };
    // a coloured dot, a name and a switch on one line (inside a card)
    auto block_header = [&](const char* title, unsigned color, const char* block, float w) {
        ImVec2 p = ImGui::GetCursorScreenPos();
        ImDrawList* d = ImGui::GetWindowDrawList();
        d->AddCircleFilled(ImVec2(p.x + px(5), p.y + px(11)), px(4), hex(accent(color)), 16);
        ui::text_at(d, fonts.semibold, ImVec2(p.x + px(18), p.y + (px(22) - ui::text_size(fonts.semibold, title).y) / 2), hex(kText), title);
        const std::string key = std::string(block) + "_on";
        bool on = get_flag(key.c_str());
        ImGui::SetCursorScreenPos(ImVec2(p.x + w - px(38), p.y));
        if (!ok) ImGui::BeginDisabled();
        if (ui::toggle(key.c_str(), &on)) set_stage(block, on);
        if (!ok) ImGui::EndDisabled();
        ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + px(34)));
    };

    // ---- on-board processing: the chain, the mode switch and the mic level
    const bool adv = get_flag("advanced");
    if (ui::card_begin("##proc", ImVec2(W, px(160)), "On-board processing", "Runs inside the mic, so every app hears it. Settings stay in the mic.")) {
        const ImVec2 wp = ImGui::GetWindowPos(), top = ImGui::GetCursorScreenPos();
        // switch, mode chips: top right of the card
        ImGui::SetCursorScreenPos(ImVec2(wp.x + ImGui::GetWindowWidth() - px(18) - px(290), wp.y + px(12)));
        bool on = get_flag("processing");
        ImGui::AlignTextToFramePadding(); ui::label_dim("On");
        ImGui::SameLine(0, px(8));
        if (!ok) ImGui::BeginDisabled();
        if (ui::toggle("##proc", &on)) { mic_flags_["processing"] = on; mic_write("processing", [&](podmic::Mic& m) { m.set_processing(on); }); }
        ImGui::SameLine(0, px(18));
        if (ui::chip("Basic", !adv, px(78))) { if (adv) { mic_flags_["advanced"] = false; mic_write("mode", [](podmic::Mic& m) { m.set_advanced(false); }); } }
        ImGui::SameLine(0, px(6));
        if (ui::chip("Advanced", adv, px(98))) { if (!adv) { mic_flags_["advanced"] = true; mic_write("mode", [](podmic::Mic& m) { m.set_advanced(true); }); } }
        if (!ok) ImGui::EndDisabled();

        // the signal chain: click a stage to switch it on or off
        ImGui::SetCursorScreenPos(ImVec2(top.x, top.y + px(8)));
        if (!ok) ImGui::BeginDisabled();
        const bool hpf = get_flag("hpf");
        if (stage_button("High-pass", kHpfColor, hpf)) { mic_flags_["hpf"] = !hpf; const bool v = !hpf; mic_write("toggle", [v](podmic::Mic& m) { m.set_hpf(v); }); }
        struct Stage { const char* name; const char* block; unsigned color; };
        static const Stage chain[] = {{"Noise gate", "gate", kGateColor}, {"Compressor", "comp", kCompColor}, {"Aural Exciter", "exciter", kExcColor}, {"Big Bottom", "bottom", kBotColor}};
        for (const Stage& s : chain) {
            ImGui::SameLine(0, px(8));
            const bool st_on = get_flag((std::string(s.block) + "_on").c_str());
            if (stage_button(s.name, s.color, st_on)) set_stage(s.block, !st_on);
        }
        if (!ok) ImGui::EndDisabled();
        {                                                       // the hint only shows when it fits beside the chain
            const char* hint = "Click a stage to turn it on or off.";
            const float room = ImGui::GetWindowPos().x + ImGui::GetWindowWidth() - px(18) - ImGui::GetItemRectMax().x - px(14);
            if (room >= ui::text_size(fonts.body, hint).x) { ImGui::SameLine(0, px(14)); ImGui::AlignTextToFramePadding(); ui::label_dim(hint); }
        }

        {                                                         // "Mic level" and the bar, on one line
            const float ly = top.y + px(58);
            ui::text_at(ImGui::GetWindowDrawList(), fonts.body, ImVec2(top.x, ly), hex(kDim), "Mic level");
            ImGui::SetCursorScreenPos(ImVec2(top.x + px(92), ly + px(5)));
            ui::level_meter(mic_m_, wp.x + ImGui::GetWindowWidth() - px(18) - (top.x + px(92)), false);
        }
    }
    ui::card_end();
    ImGui::Dummy(ImVec2(0, px(2)));

    if (!adv) {
        // ---- basic: Depth, Sparkle, Punch
        const float w3 = (W - gap * 2) / 3;
        struct B { const char* key; const char* title; const char* sub; unsigned color; };
        static const B basics[] = {{"depth", "Depth", "Low-end weight (Big Bottom)", kBotColor}, {"sparkle", "Sparkle", "Air and presence (Aural Exciter)", kExcColor},
                                   {"punch", "Punch", "Dynamics (compressor and gate)", kCompColor}};
        bool any = false;
        for (int i = 0; i < 3; i++) {
            if (i) ImGui::SameLine(0, gap);
            const B& b = basics[i];
            if (ui::card_begin(b.key, ImVec2(w3, px(190)), b.title, b.sub)) {
                float v = mic_vals_.count(b.key) ? mic_vals_[b.key] : 50.f;
                char big[16]; std::snprintf(big, sizeof big, "%.0f", double(v));
                ImGui::PushFont(fonts.mono_big); ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(hex(accent(b.color))));
                ImGui::TextUnformatted(big);
                ImGui::PopStyleColor(); ImGui::PopFont();
                if (!ok) ImGui::BeginDisabled();
                if (ui::slider_row("Amount", &v, 0.f, 100.f, "%.0f", w3 - px(36))) { mic_vals_[b.key] = std::round(v); any = true; }
                if (!ok) ImGui::EndDisabled();
            }
            ui::card_end();
        }
        if (any) {
            const float d = mic_vals_["depth"], s = mic_vals_["sparkle"], p = mic_vals_["punch"];
            mic_queue("basic", [d, s, p](podmic::Mic& m) { m.apply_basic(d, s, p); });
        }
    } else {
        // ---- advanced, tone: the combined shape of the high-pass filter, Big Bottom and the Aural Exciter
        const bool bot_on = get_flag("bottom_on"), exc_on = get_flag("exciter_on"), hpf = get_flag("hpf");
        if (ui::card_begin("##tone", ImVec2(W, px(500)), "Tone", "The combined shape of the high-pass filter, Big Bottom and Aural Exciter.")) {
            const ImVec2 top = ImGui::GetCursorScreenPos();
            const float inner = W - px(36), rw = std::min(px(340), inner * 0.46f), lw = inner - rw - px(22);
            std::vector<float> gains(161);
            for (size_t i = 0; i < gains.size(); i++) {
                const double hz = 20.0 * std::pow(1000.0, double(i) / 160.0);
                gains[i] = float(curves::tone_gain_db(hz, hpf, bot_on, get_val("bottom", "drive"), get_val("bottom", "tune"),
                                                     exc_on, get_val("exciter", "harmonics"), get_val("exciter", "tune")));
            }
            ImGui::SetCursorScreenPos(ImVec2(top.x, top.y + px(6)));
            ui::tone_curve(ImVec2(lw, px(300)), gains, bot_on ? get_val("bottom", "tune") : 0.f, exc_on ? get_val("exciter", "tune") : 0.f);
            ImGui::TextWrapped("A sketch drawn from your settings. It shows the shape, not a measurement.");

            const float rx = top.x + inner - rw;
            ImGui::SetCursorScreenPos(ImVec2(rx, top.y + px(4)));
            toggle_row("High-pass filter", "Cuts rumble below 75 Hz", "hpf", rw, [](podmic::Mic& m, bool v) { m.set_hpf(v); });
            ImGui::SetCursorScreenPos(ImVec2(rx, ImGui::GetCursorScreenPos().y));
            block_header("Big Bottom", kBotColor, "bottom", rw);
            for (const Field& f : kBot) { ImGui::SetCursorScreenPos(ImVec2(rx, ImGui::GetCursorScreenPos().y)); field_row(f, rw, bot_on); ImGui::Dummy(ImVec2(0, px(4))); }
            const float sy = ImGui::GetCursorScreenPos().y + px(6);
            ImGui::GetWindowDrawList()->AddLine(ImVec2(rx, sy), ImVec2(rx + rw, sy), hex(kLine));
            ImGui::SetCursorScreenPos(ImVec2(rx, sy + px(14)));
            block_header("Aural Exciter", kExcColor, "exciter", rw);
            for (const Field& f : kExc) { ImGui::SetCursorScreenPos(ImVec2(rx, ImGui::GetCursorScreenPos().y)); field_row(f, rw, exc_on); ImGui::Dummy(ImVec2(0, px(4))); }
        }
        ui::card_end();
        ImGui::Dummy(ImVec2(0, px(2)));

        // ---- advanced, compressor and noise gate: an input/output graph beside the sliders
        struct Stage { const char* title; const char* desc; const char* block; const Field* f; size_t n; unsigned color; };
        const Stage stages[] = {{"Compressor", "Evens out loud and quiet speech.", "comp", kComp, 5, kCompColor},
                                {"Noise gate", "Quietens the room between phrases.", "gate", kGate, 6, kGateColor}};
        // Two sliders side by side only fit in a wide window (about 150 px each); otherwise they stack, and the cards grow to match.
        const float s_inner = colw - px(36), s_cw = std::min(px(200), s_inner * 0.44f), s_sw = s_inner - s_cw - px(16);
        const bool two_col = (s_sw - px(14)) / 2 >= px(150);
        const float card_h = px(118) + px(62) * float(two_col ? 4 : 6);
        for (int i = 0; i < 2; i++) {
            const Stage& s = stages[i];
            if (i) ImGui::SameLine(0, gap);
            if (ui::card_begin(s.title, ImVec2(colw, card_h), nullptr, nullptr)) {
                const ImVec2 wp = ImGui::GetWindowPos(), hd = ImGui::GetCursorScreenPos();
                ImDrawList* dl2 = ImGui::GetWindowDrawList();
                dl2->AddCircleFilled(ImVec2(hd.x + px(5), hd.y + px(10)), px(4), hex(accent(s.color)), 16);
                ui::text_at(dl2, fonts.semibold, ImVec2(hd.x + px(18), hd.y + px(1)), hex(kText), s.title);
                ui::text_at(dl2, fonts.sm, ImVec2(hd.x, hd.y + px(26)), hex(kDim), s.desc);
                const std::string ek = std::string(s.block) + "_on";
                bool on = get_flag(ek.c_str());
                ImGui::SetCursorScreenPos(ImVec2(wp.x + ImGui::GetWindowWidth() - px(18) - px(38), wp.y + px(14)));
                if (!ok) ImGui::BeginDisabled();
                if (ui::toggle(ek.c_str(), &on)) set_stage(s.block, on);
                if (!ok) ImGui::EndDisabled();

                const float inner = colw - px(36), cw = std::min(px(200), inner * 0.44f), sx = hd.x + cw + px(16), sw = inner - cw - px(16);
                std::vector<float> out(61);
                const bool is_comp = i == 0;
                for (size_t k = 0; k < out.size(); k++) {
                    const double in = -60.0 + double(k);
                    out[k] = float(is_comp ? curves::comp_out_db(in, get_val("comp", "threshold"), get_val("comp", "ratio"), get_val("comp", "gain"))
                                           : curves::gate_out_db(in, get_val("gate", "threshold"), get_val("gate", "range")));
                }
                ImGui::SetCursorScreenPos(ImVec2(hd.x, hd.y + px(56)));
                ui::transfer_curve(ImVec2(cw, px(190)), accent(s.color), out, get_val(s.block, "threshold"));
                // sliders to the right of the graph: full width, or two side by side (the mockup's grid)
                const float half = (sw - px(14)) / 2;
                float y = hd.y + px(56);
                auto full = [&](size_t k) { ImGui::SetCursorScreenPos(ImVec2(sx, y)); field_row(s.f[k], sw, on); y = ImGui::GetCursorScreenPos().y; };
                auto pair = [&](size_t k1, size_t k2) {
                    ImGui::SetCursorScreenPos(ImVec2(sx, y)); field_row(s.f[k1], half, on);
                    const float y1 = ImGui::GetCursorScreenPos().y;
                    ImGui::SetCursorScreenPos(ImVec2(sx + half + px(14), y)); field_row(s.f[k2], half, on);
                    y = y1;
                };
                if (!two_col) { for (size_t k = 0; k < s.n; k++) full(k); }
                else if (is_comp) { full(0); full(1); pair(2, 3); full(4); }     // threshold, ratio, attack | release, make-up
                else { pair(0, 1); pair(2, 3); pair(4, 5); }                      // threshold | range, attack | hold, release | hysteresis
            }
            ui::card_end();
        }
    }
    ImGui::Dummy(ImVec2(0, px(2)));

    // ---- input + headphones
    const float row1 = px(268);
    if (ui::card_begin("##input", ImVec2(colw, row1), "Input", (std::string("Gain is the mic's own preamp, the same control as ") + platform::sound_settings_name() + ".").c_str())) {
        const float cw = colw - px(36);
        ImGui::Dummy(ImVec2(0, px(4)));
        if (gain_ok_ && have_cur_input_) {
            float g = gain_db_;
            if (ui::slider_row("Input gain", &g, gain_range_.lo, gain_range_.hi, "%.1f dB", cw, "Set it so your loudest speech peaks around -12 dB on the meter.")) {
                gain_db_ = g;
                mic_queue("gain", [this, g](podmic::Mic&) { if (have_cur_input_) gain_set(cur_input_, g); });
                gain_next_ = now_ + 3.0;
            }
        } else {
            ImGui::TextUnformatted("Input gain");
            ImGui::PushStyleColor(ImGuiCol_Text, hexv(kDim)); ImGui::PushTextWrapPos(0);
            ImGui::TextUnformatted((std::string("Not available: the mic isn't connected, or ") + (platform::app_kind()[0] == 'M' ? "macOS" : "Windows") + " doesn't expose a gain control for it.").c_str());
            ImGui::PopTextWrapPos(); ImGui::PopStyleColor();
            ImGui::Dummy(ImVec2(0, px(10)));
        }
        ImGui::Dummy(ImVec2(0, px(8)));
        toggle_row("Mute", "Silences the mic itself", "mute", cw, [](podmic::Mic& m, bool v) { m.set_mute(v); });
    }
    ui::card_end();
    ImGui::SameLine(0, gap);

    if (ui::card_begin("##phones", ImVec2(colw, row1), "Headphones", "Direct monitoring plays your mic in the headphone jack with no delay. It is independent of mute.")) {
        const float cw = colw - px(36);
        ImGui::Dummy(ImVec2(0, px(4)));
        float mix = mic_vals_.count("monitor_mix") ? mic_vals_["monitor_mix"] : 91.f;
        float shown = mix * 66.f / 100.f - 60.f;
        float tmp = mix;
        if (!ok) ImGui::BeginDisabled();
        if (ui::slider_row("Monitor mix (mic level)", &tmp, 0.f, 100.f, "%.0f", cw)) {
            mic_vals_["monitor_mix"] = std::round(tmp);
            const int v = int(std::round(tmp));
            mic_queue("monitor_mix", [v](podmic::Mic& m) { m.set_monitor_mix(v); });
        }
        if (!ok) ImGui::EndDisabled();
        char sb[40]; std::snprintf(sb, sizeof sb, "%+.0f dB in the headphones", double(shown));
        ui::label_dim(sb);
        ImGui::Dummy(ImVec2(0, px(14)));
        toggle_row("Direct monitoring", nullptr, "monitoring", cw, [](podmic::Mic& m, bool v) { m.set_monitoring(v); });
    }
    ui::card_end();

    ImGui::Dummy(ImVec2(0, px(10)));
    if (ok) ui::label_dim("Settings are stored in the mic itself, so they stay when you unplug it.");
    if (debug_scroll_end_) ImGui::SetScrollHereY(1.0f);                // screenshots: show the bottom of the page
    ImGui::EndChild();
}

}  // namespace ps
