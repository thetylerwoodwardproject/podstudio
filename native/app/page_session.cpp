#include <algorithm>
#include <cmath>
#include <cstdio>

#include "app.h"
#include "platform.h"
#include "theme.h"

using namespace theme;

namespace ps {

namespace {

const char* mode_short(const std::string& m) {
    return m == "momentary" ? "Hold" : m == "toggle" ? "Toggle" : m == "loop" ? "Loop" : "One-shot";
}

}  // namespace

void App::connect_overlay(ImVec2 pos, ImVec2 size) {
    // Its own window, not the page's draw list: the cards are child windows, which draw on top of anything the page paints itself.
    ImGui::SetNextWindowPos(pos);
    ImGui::SetNextWindowSize(size);
    ImGui::SetNextWindowFocus();
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
    const bool shown = ImGui::Begin("##connect", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                                         ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoNav);
    ImGui::PopStyleVar(2);
    if (!shown) { ImGui::End(); return; }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(pos, ImVec2(pos.x + size.x, pos.y + size.y), hex(kBg, 1.0f), px(14));
    const float cw = px(520), ch = show_other_inputs_ ? px(420) : px(300);
    ImVec2 c(pos.x + (size.x - cw) / 2, pos.y + std::max(px(10), (size.y - ch) / 2 - px(20)));
    dl->AddRectFilled(c, ImVec2(c.x + cw, c.y + ch), hex(kInset), px(16));
    dl->AddRect(c, ImVec2(c.x + cw, c.y + ch), hex(kLine), px(16));
    // microphone glyph
    ImVec2 m(c.x + cw / 2, c.y + px(66));
    dl->AddRectFilled(ImVec2(m.x - px(13), m.y - px(34)), ImVec2(m.x + px(13), m.y + px(10)), hex(kDim), px(13));
    dl->AddRect(ImVec2(m.x - px(23), m.y - px(10)), ImVec2(m.x + px(23), m.y + px(24)), hex(kDim), px(23), ImDrawFlags_RoundCornersBottom, px(3));
    dl->AddLine(ImVec2(m.x, m.y + px(24)), ImVec2(m.x, m.y + px(38)), hex(kDim), px(3));
    dl->AddLine(ImVec2(m.x - px(14), m.y + px(38)), ImVec2(m.x + px(14), m.y + px(38)), hex(kDim), px(3));
    const char* t1 = "Connect your PodMic USB";
    ImVec2 ts = ui::text_size(fonts.title, t1);
    ui::text_at(dl, fonts.title, ImVec2(c.x + (cw - ts.x) / 2, c.y + px(124)), hex(kText), t1);
    const char* t2 = "PodStudio works with the RODE PodMic USB. Plug it in and this screen clears by itself.";
    ImGui::SetCursorScreenPos(ImVec2(c.x + px(48), c.y + px(162)));
    ImGui::PushTextWrapPos(c.x + cw - px(48) - ImGui::GetWindowPos().x + ImGui::GetScrollX());
    ImGui::PushFont(fonts.body); ImGui::PushStyleColor(ImGuiCol_Text, hexv(kDim));
    ImGui::TextUnformatted(t2);
    ImGui::PopStyleColor(); ImGui::PopFont(); ImGui::PopTextWrapPos();
    if (!audio_error_.empty()) {
        ImGui::SetCursorScreenPos(ImVec2(c.x + px(48), c.y + px(206)));
        ui::label_dim(audio_error_.c_str());
    }
    ImGui::SetCursorScreenPos(ImVec2(c.x + (cw - px(210)) / 2, c.y + px(238)));
    if (ImGui::Button("Use another microphone", ImVec2(px(210), px(34)))) show_other_inputs_ = !show_other_inputs_;
    if (show_other_inputs_) {
        ImGui::SetCursorScreenPos(ImVec2(c.x + px(40), c.y + px(284)));
        ImGui::BeginChild("##others", ImVec2(cw - px(80), px(120)), ImGuiChildFlags_None);
        for (size_t i = 0; i < inputs_.size(); i++) {
            if (ImGui::Selectable(inputs_[i].name.c_str(), false, 0, ImVec2(0, px(28)))) {
                std::string e;
                if (engine_.open_input(inputs_[i], e)) { source_name_ = inputs_[i].name; cur_input_ = inputs_[i]; have_cur_input_ = true; show_other_inputs_ = false; }
                else audio_error_ = e;
            }
        }
        if (inputs_.empty()) ui::label_dim("No audio inputs found.");
        ImGui::EndChild();
    }
    ImGui::End();
}

void App::page_session(ImVec2 avail) {
    if (!have_proj_) return;
    const float gap = px(16);
    // The page scrolls when the window is short: the console and recorder keep their size and the pads sit below.
    ImGui::BeginChild("##sessscroll", avail, ImGuiChildFlags_None);
    const ImVec2 view_pos = ImGui::GetWindowPos();
    const float W = avail.x - px(14);                                  // leave room for the scrollbar
    const float right_w = std::max(px(290), std::min(px(360), W * 0.34f)), left_w = W - right_w - gap;
    const float top_h = px(446);
    const bool rec = engine_.recording();
    const bool busy = rendering_.load();

    // ---- console: a meter, a fader and Mute per channel, then the master's loudness.
    // Positions are worked out from `start` (just under the card header) rather than from ImGui's flow, which adds 10 px after
    // every item and would push the master past the bottom of the card.
    if (ui::card_begin("##console", ImVec2(left_w, top_h), "Console", "Levels in dBFS: green below -12, amber to -3, red above. Double-click a fader to reset it to unity.")) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float cw = left_w - px(36);
        const ImVec2 start = ImGui::GetCursorScreenPos();
        float mic = float(proj_.mic_db), hk = float(proj_.hotkeys_db);

        // one channel at `y` below `start`. Height: title 26, meter 12 + (scale 26 or 10), fader row 30.
        auto channel = [&](float y, const char* name, unsigned color, const ui::MeterState& m, float* fader, bool muted, bool mute_enabled, bool scale) -> bool {
            const ImVec2 p(start.x, start.y + px(y));
            dl->AddCircleFilled(ImVec2(p.x + px(5), p.y + px(11)), px(4), hex(color), 16);
            ui::text_at(dl, fonts.semibold, ImVec2(p.x + px(18), p.y + px(2)), hex(kText), name);
            ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + px(26)));
            ui::level_meter(m, cw, scale, true, -1000.f, muted);
            const ImVec2 r(p.x, p.y + px(26) + px(12) + (scale ? px(26) : px(10)));
            const float lab_w = px(52), val_w = px(76), btn_w = px(84), g = px(8), row_h = px(30);
            const ImVec2 ls = ui::text_size(fonts.body, "Fader");
            ui::text_at(dl, fonts.body, ImVec2(r.x, r.y + (row_h - ls.y) / 2), hex(kDim), "Fader");
            ImGui::SetCursorScreenPos(ImVec2(r.x + lab_w, r.y + (row_h - px(22)) / 2));
            char id[32]; std::snprintf(id, sizeof id, "##fader_%s", name);
            ui::hfader(id, fader, cw - lab_w - val_w - btn_w - g * 2);                  // edits *fader in place; the caller compares it
            char v[24]; std::snprintf(v, sizeof v, "%s%.1f dB", *fader > 0.05f ? "+" : "", double(*fader));
            const ImVec2 vs = ui::text_size(fonts.mono, v);
            ui::text_at(dl, fonts.mono, ImVec2(r.x + cw - btn_w - g - vs.x, r.y + (row_h - vs.y) / 2), hex(kDim), v);
            // Mute: an outlined button that turns red while the channel is muted
            ImGui::SetCursorScreenPos(ImVec2(r.x + cw - btn_w, r.y));
            if (!mute_enabled) ImGui::BeginDisabled();
            const bool hit = ImGui::InvisibleButton((std::string("##mute_") + name).c_str(), ImVec2(btn_w, row_h));
            const bool hov = ImGui::IsItemHovered();
            if (!mute_enabled) ImGui::EndDisabled();
            const ImVec2 b0(r.x + cw - btn_w, r.y), b1(b0.x + btn_w, b0.y + row_h);
            if (muted) dl->AddRectFilled(b0, b1, hex(0xdc2626, hov ? 1.f : 0.9f), px(8));
            else { if (hov) dl->AddRectFilled(b0, b1, hex(kMuted, 0.6f), px(8)); dl->AddRect(b0, b1, hex(kLine2), px(8)); }
            const char* bl = muted ? "Muted" : "Mute";
            const ImVec2 bs = ui::text_size(fonts.semibold, bl);
            ui::text_at(dl, fonts.semibold, ImVec2(b0.x + (btn_w - bs.x) / 2, b0.y + (row_h - bs.y) / 2),
                        muted ? hex(0xffffff) : mute_enabled ? hex(kText) : hex(kFaint), bl);
            return hit;
        };

        const auto mit = mic_flags_.find("mute");
        const bool mic_muted = mit != mic_flags_.end() && mit->second;
        if (channel(0, "Mic", accent(0x4fd8eb), mic_m_, &mic, mic_muted, mic_state_.load() == 2, true)) {              // 94 tall
            const bool v = !mic_muted; mic_flags_["mute"] = v;
            mic_write("toggle", [v](podmic::Mic& m) { m.set_mute(v); });
        }
        if (channel(112, "Hotkeys", accent(0xb48bff), hk_m_, &hk, proj_.hotkeys_muted, true, false)) {                // 78 tall
            proj_.hotkeys_muted = !proj_.hotkeys_muted; engine_.set_hotkeys_muted(proj_.hotkeys_muted); settings_dirty_ = true;
        }
        if (mic != float(proj_.mic_db)) { proj_.mic_db = mic; engine_.set_mic_fader_db(mic); settings_dirty_ = true; }
        if (hk != float(proj_.hotkeys_db)) { proj_.hotkeys_db = hk; engine_.set_hotkeys_fader_db(hk); settings_dirty_ = true; }

        // master: a real loudness meter. LUFS is momentary and K-weighted, dBFS is the peak.
        dl->AddLine(ImVec2(start.x, start.y + px(200)), ImVec2(start.x + cw, start.y + px(200)), hex(kLine));
        const bool lufs = master_mode_ == 0;
        const ui::MeterState& mm = lufs ? lufs_m_ : master_m_;
        const ImVec2 mp(start.x, start.y + px(214));
        dl->AddCircleFilled(ImVec2(mp.x + px(5), mp.y + px(11)), px(4), hex(kText), 16);
        ui::text_at(dl, fonts.semibold, ImVec2(mp.x + px(18), mp.y + px(2)), hex(kText), "Master");
        const char* unit = lufs ? "LUFS" : "dBFS";
        ui::text_at(dl, fonts.mono, ImVec2(mp.x + cw - ui::text_size(fonts.mono, unit).x, mp.y + px(3)), hex(kDim), unit);
        ImGui::SetCursorScreenPos(ImVec2(mp.x, mp.y + px(26)));
        ui::level_meter(mm, cw, false, true, lufs ? float(proj_.target_lufs) : -1000.f, mm.level <= (lufs ? -70.f : -89.f));
        char cap[96];
        if (lufs) std::snprintf(cap, sizeof cap, "Momentary loudness. The blue mark is the %.0f LUFS target.", proj_.target_lufs);
        else std::snprintf(cap, sizeof cap, "Peak level of the master.");
        ui::text_at(dl, fonts.sm, ImVec2(mp.x, mp.y + px(26) + px(12) + px(10)), hex(kDim), ui::fit_text(fonts.sm, cap, cw).c_str());

        // LUFS | dBFS, right-aligned under the master
        const float seg_w = px(64), seg_h = px(32);
        ImGui::SetCursorScreenPos(ImVec2(start.x + cw - seg_w * 2, start.y + px(292)));
        int mode = master_mode_;
        if (ui::segmented("##mastermode", 2, &mode, seg_w, seg_h, [](ImDrawList* d, int i, ImVec2 c, ImVec2, ImU32 col) {
                const char* t = i == 0 ? "LUFS" : "dBFS";
                const ImVec2 ts = ui::text_size(fonts.semibold, t);
                ui::text_at(d, fonts.semibold, ImVec2(c.x - ts.x / 2, c.y - ts.y / 2), col, t);
            })) master_mode_ = mode;
        ImGui::SetCursorScreenPos(ImVec2(start.x, start.y + px(326)));
        ImGui::Dummy(ImVec2(1, 1));                                    // closes the card's extent after the absolute layout
    }
    ui::card_end();
    ImGui::SameLine(0, gap);

    // ---- recorder
    {
        const char* state = rec ? "Recording" : busy ? "Rendering" : engine_.input_open() ? "Ready" : "No mic";
        const unsigned sc = rec ? kAccent : busy ? kWarn : engine_.input_open() ? kOk : kFaint;
        std::string sub = "48 kHz, 24-bit, mono";
        if (busy) { std::string pr; { std::lock_guard<std::mutex> l(render_mu_); pr = render_progress_; } if (pr.find(':') != std::string::npos) pr = "Finishing"; sub = pr + "..."; }
        if (ui::card_begin("##display", ImVec2(right_w, top_h), "Recorder", sub.c_str())) {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const ImVec2 wp = ImGui::GetWindowPos(), p = ImGui::GetCursorScreenPos();
            const unsigned bg = rec ? kAccent : busy ? kWarnBg : engine_.input_open() ? kOkBg : kMuted;
            ui::badge(ImVec2(wp.x + ImGui::GetWindowWidth() - px(18), wp.y + px(14)), state, hex(sc), hex(rec ? kAccent : busy ? kWarnText : engine_.input_open() ? kOkText : kDim),
                      rec ? hex(kAccent, 0.12f) : hex(bg), rec ? hex(kAccent, 0.5f) : hex(busy ? kWarnLine : engine_.input_open() ? kOkLine : kLine2), true);
            const float foot_h = px(52), foot_y = wp.y + top_h - foot_h;
            const float area = foot_y - p.y - px(4);
            const float stack = px(50) + px(22) + px(96) + px(14) + px(22);          // timer, gap, button, gap, hint
            const float y0 = p.y + std::max(0.f, (area - stack) / 2);
            const float cx = wp.x + right_w / 2;
            const double secs = rec ? engine_.rec_seconds() : (proj_.mic_duration > 0 ? proj_.mic_duration : 0.0);
            const std::string t = ui::fmt_time(secs, true);
            const ImVec2 ts = ui::text_size(fonts.mono_big, t.c_str());
            ui::text_at(dl, fonts.mono_big, ImVec2(cx - ts.x / 2, y0), hex(rec ? kText : kDim), t.c_str());
            const float bs = px(96);
            ImGui::SetCursorScreenPos(ImVec2(cx - bs / 2, y0 + px(72)));
            if (ui::record_button(rec, bs, engine_.input_open() && !busy)) { rec ? stop_record() : start_record(); }
            // "Record  Ctrl R" (Cmd R on a Mac)
            const char* lbl = rec ? "Stop" : "Record";
            const ImVec2 ls = ui::text_size(fonts.body, lbl);
            const float kw1 = ui::text_size(fonts.sm, platform::shortcut_key()).x + px(14), kw2 = ui::text_size(fonts.sm, "R").x + px(14);
            const float rw = ls.x + px(8) + kw1 + px(4) + kw2, rx = cx - rw / 2, ry = y0 + px(72) + bs + px(14);
            ui::text_at(dl, fonts.body, ImVec2(rx, ry + px(11) - ls.y / 2), hex(kDim), lbl);
            ui::kbd(ImVec2(rx + ls.x + px(8), ry), platform::shortcut_key());
            ui::kbd(ImVec2(rx + ls.x + px(8) + kw1 + px(4), ry), "R");
            if (rec && engine_.rec_overflowed()) {
                const char* w = "Disk is too slow: some audio was dropped.";
                ui::text_at(dl, fonts.sm, ImVec2(cx - ui::text_size(fonts.sm, w).x / 2, ry + px(30)), hex(kWarnText), w);
            }
            // footer: the live ducking amount
            dl->AddLine(ImVec2(wp.x + px(1), foot_y), ImVec2(wp.x + right_w - px(1), foot_y), hex(kLine));
            const float d = engine_.input_open() ? std::min(0.f, engine_.duck_db()) : 0.f;
            char dv[24]; std::snprintf(dv, sizeof dv, "%.0f dB", double(d));
            const ImVec2 fs = ui::text_size(fonts.sm, "Ducking"), vs = ui::text_size(fonts.mono, dv);
            ui::text_at(dl, fonts.sm, ImVec2(wp.x + px(18), foot_y + (foot_h - fs.y) / 2), hex(kDim), "Ducking");
            ui::text_at(dl, fonts.mono, ImVec2(wp.x + right_w - px(18) - vs.x, foot_y + (foot_h - vs.y) / 2), hex(kText), dv);
        }
        ui::card_end();
    }

    // ---- hotkeys
    ImGui::Dummy(ImVec2(0, px(2)));
    const float pad_h = px(84), pads_card_h = px(100) + pad_h * 2 + px(12) + px(20);
    if (ui::card_begin("##pads", ImVec2(W, pads_card_h), "Hotkeys", "Press a pad's key or click it. Right-click a pad to edit it.")) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 wp = ImGui::GetWindowPos();
        const int n = int(std::min<size_t>(proj_.pads.size(), 8));
        // Stop sounds, top right of the card
        {
            const float bw = px(132), bh = px(32);
            const ImVec2 b0(wp.x + ImGui::GetWindowWidth() - px(18) - bw, wp.y + px(14)), keep = ImGui::GetCursorScreenPos();
            ImGui::SetCursorScreenPos(b0);
            const bool hit = ImGui::InvisibleButton("##stopsounds", ImVec2(bw, bh));
            const bool hov = ImGui::IsItemHovered();
            if (hov) dl->AddRectFilled(b0, ImVec2(b0.x + bw, b0.y + bh), hex(kMuted, 0.6f), px(8));
            dl->AddRect(b0, ImVec2(b0.x + bw, b0.y + bh), hex(kLine2), px(8));
            dl->AddRect(ImVec2(b0.x + px(14), b0.y + bh / 2 - px(5)), ImVec2(b0.x + px(24), b0.y + bh / 2 + px(5)), hex(kText), px(1.5f), 0, px(1.5f));
            const ImVec2 ts = ui::text_size(fonts.semibold, "Stop sounds");
            ui::text_at(dl, fonts.semibold, ImVec2(b0.x + px(34), b0.y + (bh - ts.y) / 2), hex(kText), "Stop sounds");
            if (hit) for (int i = 0; i < n; i++) stop_pad(i);
            ImGui::SetCursorScreenPos(keep);
        }
        const int cols = 4, rows = (n + cols - 1) / cols;
        const float pgap = px(12);
        const ImVec2 inner = ImGui::GetContentRegionAvail();
        const float pw = (inner.x - pgap * (cols - 1)) / cols;
        const ImVec2 base = ImGui::GetCursorScreenPos();
        for (int i = 0; i < n; i++) {
            Pad& pad = proj_.pads[size_t(i)];
            ImGui::SetCursorScreenPos(ImVec2(base.x + float(i % cols) * (pw + pgap), base.y + float(i / cols) * (pad_h + pgap)));
            char id[24]; std::snprintf(id, sizeof id, "##pad%d", i);
            std::string label = pad.label.empty() ? pad.clip : pad.label;
            std::string keyup = pad.key;
            for (char& c : keyup) c = char(std::toupper((unsigned char)c));
            const bool active = engine_.handle_active(i);
            ui::pad_button(id, ImVec2(pw, pad_h), keyup.c_str(), label.c_str(), mode_short(pad.mode),
                           parse_color(pad.color.c_str(), hex(0x6ea8ff)), flash_[i], active, pad.clip.empty(), pad.duck);
            if (ImGui::IsItemActivated()) pad_press(i);
            if (ImGui::IsItemDeactivated()) pad_release(i);
            if (ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) { edit_pad_ = i; open_edit_popup_ = true; }
        }
        (void)rows;
    }
    ui::card_end();
    if (debug_scroll_end_) ImGui::SetScrollHereY(1.0f);                // screenshots: show the pads

    if (!engine_.input_open() && !rec) connect_overlay(view_pos, ImVec2(avail.x, avail.y));
    ImGui::EndChild();
}

}  // namespace ps
