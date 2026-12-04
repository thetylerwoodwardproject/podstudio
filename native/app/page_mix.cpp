#include <algorithm>
#include <cmath>
#include <cstdio>

#include "app.h"
#include "denoise.h"
#include "platform.h"
#include "theme.h"

using namespace theme;

namespace ps {

void App::page_mix(ImVec2 avail) {
    if (!have_proj_) return;
    static double last_check = -10; static bool have_dfn = false;
    if (ImGui::GetTime() - last_check > 2.0) { have_dfn = denoise::available(); last_check = ImGui::GetTime(); }

    const float gap = px(16);
    const float colw = (avail.x - gap) / 2;
    const float row1 = px(318);
    bool changed = false;

    // ---- loudness + noise reduction
    if (ui::card_begin("##loud", ImVec2(colw, row1), "Master", "The master is stereo, normalized to the loudness target with a true-peak limit.")) {
        float t = float(proj_.target_lufs);
        if (ui::slider_row("Loudness target", &t, -24.f, -10.f, "%.0f LUFS", colw - px(36), "Podcasts are usually -16 LUFS. Louder than -14 may be turned down by players.")) {
            proj_.target_lufs = std::round(t); changed = true;
        }
        ImGui::Dummy(ImVec2(0, px(6)));
        if (ui::setting_toggle("##hkmute", "Mute hotkeys in the master", "Sounds stay live, but are left out of the render.", &proj_.hotkeys_muted, colw - px(36))) {
            changed = true; engine_.set_hotkeys_muted(proj_.hotkeys_muted);
        }
        {
            const ImVec2 p = ImGui::GetCursorScreenPos();
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const char* v = "-1.0 dBTP, 4x oversampled";
            const ImVec2 vs = ui::text_size(fonts.mono, v), ls = ui::text_size(fonts.body, "True-peak ceiling");
            ui::text_at(dl, fonts.body, ImVec2(p.x, p.y + px(2)), hex(kDim), "True-peak ceiling");
            ui::text_at(dl, fonts.mono, ImVec2(p.x + colw - px(36) - vs.x, p.y + px(2) + (ls.y - vs.y) / 2), hex(kText), v);
            ImGui::Dummy(ImVec2(0, px(24)));
        }
    }
    ui::card_end();
    ImGui::SameLine(0, gap);

    if (ui::card_begin("##noise", ImVec2(colw, row1), "Noise reduction", "DeepFilterNet cleans the mic when the master is rendered. Your raw mic is never changed.")) {
        if (ui::setting_toggle("##dfn", "Reduce background noise", nullptr, &proj_.denoise, colw - px(36), have_dfn)) changed = true;
        float a = float(proj_.denoise_atten_db);
        if (ui::slider_row("Strength", &a, 6.f, 40.f, "%.0f dB", colw - px(36), "Maximum noise attenuation. Higher removes more, and can sound processed.")) {
            proj_.denoise_atten_db = a; changed = true;
        }
        ImGui::Dummy(ImVec2(0, px(10)));
        if (have_dfn) ui::label_dim("DeepFilterNet found. About 10x faster than real time.");
        else { ImGui::PushStyleColor(ImGuiCol_Text, hexv(kWarn)); ui::label_dim((std::string(platform::denoise_binary()) + " not found next to PodStudio, so noise reduction is off.").c_str()); ImGui::PopStyleColor(); }
    }
    ui::card_end();

    ImGui::Dummy(ImVec2(0, gap - px(10)));
    const float row2 = px(300);
    if (ui::card_begin("##duck", ImVec2(colw, row2), "Ducking", "Pads set to duck dip under your voice, live and in the master.")) {
        float amt = float(proj_.duck_amount_db), thr = float(proj_.duck_threshold_db), rel = float(proj_.duck_release_ms);
        const float w = colw - px(36);
        bool d = false;
        d |= ui::slider_row("Dip", &amt, 3.f, 30.f, "%.0f dB", w);
        d |= ui::slider_row("Voice threshold", &thr, -60.f, -20.f, "%.0f dB", w);
        d |= ui::slider_row("Release", &rel, 100.f, 1500.f, "%.0f ms", w);
        if (d) { proj_.duck_amount_db = amt; proj_.duck_threshold_db = thr; proj_.duck_release_ms = rel; changed = true;
                 engine_.set_ducking(amt, thr, rel); }
    }
    ui::card_end();
    ImGui::SameLine(0, gap);

    // ---- render + result
    if (ui::card_begin("##render", ImVec2(colw, row2), "Render master", "Mix, clean up, normalize and export.")) {
        const bool busy = rendering_.load();
        const bool have_take = file_exists(proj_.mic_path());
        if (busy) ImGui::BeginDisabled();
        if (!have_take) ImGui::BeginDisabled();
        if (ui::primary_button(busy ? "Rendering..." : "Render master", px(170), px(40))) {
            if (file_exists(proj_.master_path()) && uploaded_to_buzzsprout()) { confirm_replace_ = 1; open_replace_popup_ = true; }
            else render_async();
        }
        if (!have_take) ImGui::EndDisabled();
        if (busy) ImGui::EndDisabled();
        ImGui::SameLine();
        const bool have_master = file_exists(proj_.master_path());
        if (have_master) {
            if (mp3_busy_) ImGui::BeginDisabled();
            if (ImGui::Button(mp3_busy_ ? "Encoding MP3..." : "Export MP3", ImVec2(0, px(40)))) {
                if (file_exists(proj_.mp3_path()) && uploaded_to_buzzsprout()) { confirm_replace_ = 2; open_replace_popup_ = true; }
                else export_mp3_async();
            }
            if (mp3_busy_) ImGui::EndDisabled();
            ImGui::SameLine();
            if (ImGui::Button("Show files", ImVec2(0, px(40)))) platform::reveal(proj_.audio_dir());
        }
        ImGui::Dummy(ImVec2(0, px(6)));
        if (busy) {
            std::string pr; { std::lock_guard<std::mutex> l(render_mu_); pr = render_progress_; }
            ui::label_dim((pr + "...").c_str());
            ImVec2 p = ImGui::GetCursorScreenPos();
            const float w = colw - px(36), t = float(ImGui::GetTime());
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->AddRectFilled(ImVec2(p.x, p.y + px(6)), ImVec2(p.x + w, p.y + px(10)), hex(kMuted), px(2));
            float x = std::fmod(t * 0.7f, 1.4f) - 0.2f;
            dl->AddRectFilled(ImVec2(p.x + w * std::max(0.f, x), p.y + px(6)), ImVec2(p.x + w * std::min(1.f, x + 0.25f), p.y + px(10)), hex(kText), px(2));
            ImGui::Dummy(ImVec2(0, px(14)));
        } else if (!have_take) {
            ui::label_dim("Record a take first. The master is rendered automatically when you stop.");
        } else if (have_render_result_ && render_result_.ok) {
            const MasterResult& r = render_result_;
            const bool lufs_ok = r.final_lufs && std::fabs(*r.final_lufs - proj_.target_lufs) <= 0.6;
            const bool tp_ok = r.true_peak_db <= -0.95;
            {
                const ImVec2 p = ImGui::GetCursorScreenPos();
                ImDrawList* dl = ImGui::GetWindowDrawList();
                const float bw = colw - px(36), bh = px(62);
                dl->AddRect(p, ImVec2(p.x + bw, p.y + bh), hex(kLine), px(10));
                ui::text_at(dl, fonts.body, ImVec2(p.x + px(14), p.y + px(10)), hex(kText), "Master ready");
                const long secs = long(proj_.mic_duration + 0.5);
                char line[96];
                std::snprintf(line, sizeof line, "%.1f LUFS, %.1f dBTP, %ld min %ld s", r.final_lufs ? *r.final_lufs : 0.0, r.true_peak_db, secs / 60, secs % 60);
                ui::text_at(dl, fonts.mono, ImVec2(p.x + px(14), p.y + px(34)), hex((lufs_ok && tp_ok) ? kText : kWarnText), line);
                ImGui::Dummy(ImVec2(bw, bh + px(8)));
            }
            std::string flags;
            { char g[40]; std::snprintf(g, sizeof g, "Gain %+.1f dB  -  ", r.gain_db); flags += g; }
            if (r.denoised) flags += "Noise reduced  -  ";
            if (r.ducked) flags += "Ducked  -  ";
            if (r.limited) flags += "Limited  -  ";
            flags += (lufs_ok && tp_ok) ? "Meets the podcast standard" : "Outside the podcast standard";
            ImGui::PushStyleColor(ImGuiCol_Text, hexv((lufs_ok && tp_ok) ? kOkText : kWarnText));
            ui::label_dim(flags.c_str());
            ImGui::PopStyleColor();
            for (auto& n : r.notes) ui::label_dim(n.c_str());
            if (mp3_done_shown_ && file_exists(proj_.mp3_path())) {
                char mb[96]; { std::lock_guard<std::mutex> l(mp3_mu_); std::snprintf(mb, sizeof mb, "MP3: %.1f LUFS, %.1f dBTP%s", mp3_lufs_, mp3_tp_, mp3_retried_ ? " (re-limited)" : ""); }
                ui::label_dim(mb);
            }
        } else if (file_exists(proj_.master_path())) {
            ui::label_dim("A master already exists for this take. Render again after changing any setting.");
        }
    }
    ui::card_end();

    // A session that is already on Buzzsprout keeps its episode there; re-mastering only changes the files here. Ask first, so a
    // re-master of an old recording is never a surprise.
    if (open_replace_popup_) { ImGui::OpenPopup("Replace the files?"); open_replace_popup_ = false; }
    ImGui::SetNextWindowSize(ImVec2(px(480), 0));
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.4f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(24), px(22)));
    if (ImGui::BeginPopupModal("Replace the files?", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::PushFont(fonts.title); ImGui::TextUnformatted(confirm_replace_ == 2 ? "Replace the MP3?" : "Replace the master?"); ImGui::PopFont();
        ImGui::Dummy(ImVec2(0, px(4)));
        ImGui::PushTextWrapPos(px(430));
        ImGui::TextWrapped("This session is already on Buzzsprout. %s Your original recording is never changed, and nothing on Buzzsprout changes until you upload again on the Publish tab.",
                           confirm_replace_ == 2 ? "This replaces episode.mp3 on this computer." : "This replaces master.wav on this computer, so the MP3 will be out of date until you export it again.");
        ImGui::PopTextWrapPos();
        ImGui::Dummy(ImVec2(0, px(10)));
        if (ui::primary_button("Replace", px(120), px(38))) {
            if (confirm_replace_ == 2) export_mp3_async(); else render_async();
            confirm_replace_ = 0; ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(px(100), px(38)))) { confirm_replace_ = 0; ImGui::CloseCurrentPopup(); }
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();

    if (changed) settings_dirty_ = true;
}

}  // namespace ps
