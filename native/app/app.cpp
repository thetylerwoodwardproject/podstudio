#include "app.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "denoise.h"
#include "mp3.h"
#include "platform.h"
#include "theme.h"

#ifndef PS_VERSION
#define PS_VERSION "dev"
#endif
#ifndef PS_REVISION
#define PS_REVISION "1"
#endif

namespace fs = std::filesystem;
using namespace theme;

namespace ps {

namespace {

std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
const std::string kUserAgent = std::string("PodStudio/") + PS_VERSION + " (" + platform::app_kind() + ")";

ImGuiKey key_for(const std::string& k) {
    if (k.size() != 1) return ImGuiKey_None;
    char c = char(std::tolower((unsigned char)k[0]));
    if (c >= '0' && c <= '9') return ImGuiKey(ImGuiKey_0 + (c - '0'));
    if (c >= 'a' && c <= 'z') return ImGuiKey(ImGuiKey_A + (c - 'a'));
    return ImGuiKey_None;
}

const char* mode_name(const std::string& m) {
    return m == "momentary" ? "Hold" : m == "toggle" ? "Toggle" : m == "loop" ? "Loop" : "One-shot";
}

// "2026-11-14 18:30:05" -> "Today", "Yesterday" or "Nov 14", then ", 41:08" when the session has a recording.
std::string friendly_when(const std::string& created, double duration) {
    int y = 0, mo = 0, d = 0;
    std::string day = created.substr(0, std::min<size_t>(created.size(), 10));
    if (std::sscanf(created.c_str(), "%d-%d-%d", &y, &mo, &d) == 3 && mo >= 1 && mo <= 12) {
        static const char* const months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
        const std::time_t now = std::time(nullptr);
        std::tm today = *std::localtime(&now);
        std::tm then = {}; then.tm_year = y - 1900; then.tm_mon = mo - 1; then.tm_mday = d; then.tm_hour = 12; then.tm_isdst = -1;
        const int days = int(std::difftime(std::mktime(&today), std::mktime(&then)) / 86400.0 + (today.tm_hour >= 12 ? 0.0 : 0.5));
        char b[16];
        if (y == today.tm_year + 1900 && mo - 1 == today.tm_mon && d == today.tm_mday) day = "Today";
        else if (days == 1) day = "Yesterday";
        else { std::snprintf(b, sizeof b, "%s %d", months[mo - 1], d); day = b; }
    }
    return duration > 0 ? day + ", " + ui::fmt_time(duration) : day;
}

std::string stamp() {
    std::time_t t = std::time(nullptr);
    char b[48];
    std::strftime(b, sizeof b, "%b %d, %H:%M", std::localtime(&t));
    return b;
}

}  // namespace

App::App() = default;

App::~App() {
    if (engine_.recording()) {                           // never lose a take because the window was closed
        size_t frames = engine_.stop_recording();
        if (have_proj_) { proj_.mic_duration = double(frames) / kRate; proj_.recording = false; std::string e; proj_.save(e); }
    }
    if (mic_thread_.joinable()) mic_thread_.join();
    if (buzz_thread_.joinable()) buzz_thread_.join();
    if (update_thread_.joinable()) update_thread_.join();
    if (render_thread_.joinable()) render_thread_.join();
    if (mp3_thread_.joinable()) mp3_thread_.join();
    if (peaks_thread_.joinable()) peaks_thread_.join();
    if (have_proj_) { script_save(); }
}

void App::init() {
    http_ = make_http();
    buzz_token_ = credstore::load();
    engine_ok_ = engine_.init(audio_error_);
    demo_ = std::getenv("PODSTUDIO_DEMO") != nullptr;
    root_ = default_root();
    make_dirs(root_);
    load_settings();
    refresh_sessions();
    for (auto& si : sessions_) if (si.needs_recovery && recover_path_.empty()) { recover_path_ = si.path; recover_name_ = si.name; open_recover_popup_ = true; }
    if (!sessions_.empty()) open_session(sessions_.front().path);
    else new_session("Session " + stamp());
    if (std::getenv("PODSTUDIO_DEMO_UPDATE")) {                                         // previews: pretend a newer release exists
        updates::UpdateInfo u; u.version = "2026.12.01-1"; u.notes = "Faster rendering and a live loudness meter."; u.page = "https://github.com/thetylerwoodwardproject/podstudio/releases";
        update_info_ = u;
    }
    if (std::getenv("PODSTUDIO_DEMO_ABOUT")) open_about_popup_ = true;
    if (std::getenv("PODSTUDIO_DEMO_RENDER") && have_proj_) render_async();      // previews: show a finished render
    if (demo_ && engine_ok_ && !std::getenv("PODSTUDIO_DEMO_NOMIC")) { std::string e; engine_.open_demo(e); source_name_ = "Demo signal"; have_cur_input_ = true; }
}

void App::toast(const std::string& m) { toast_msg_ = m; toast_until_ = now_ + 3.2; }

// ------------------------------------------------------------------------------------------------ sessions
void App::save() {
    if (!have_proj_) return;
    std::string e;
    if (!proj_.save(e)) toast("Couldn't save the session: " + e);
}

void App::refresh_sessions() {
    sessions_.clear();
    for (auto& path : list_sessions(root_)) {
        Project p; std::string e;
        if (!Project::load(path, p, e)) continue;
        SessionInfo s;
        s.path = path; s.name = p.name; s.created = p.created; s.duration = p.mic_duration;
        s.has_master = file_exists(p.master_path()); s.has_mic = file_exists(p.mic_path()); s.needs_recovery = p.recording;
        sessions_.push_back(s);
    }
}

// Render, MP3 and upload jobs finish by writing into the open session, so it can't be swapped while one is running.
std::string App::switch_blocker() const {
    if (engine_.recording()) return "Finish your recording first.";
    if (rendering_) return "Wait for the render to finish.";
    if (mp3_busy_) return "Wait for the MP3 to finish encoding.";
    if (buzz_busy_) return "Wait for the Buzzsprout upload to finish.";
    return "";
}

void App::open_and_go(const std::string& path, Page then) {
    open_session(path);
    if (have_proj_ && fs::path(proj_.root) == fs::path(path)) page_ = then;
}

void App::open_session(const std::string& path) {
    if (const std::string why = switch_blocker(); !why.empty()) { toast(why); return; }
    Project p; std::string e;
    if (!Project::load(path, p, e)) { toast(e); return; }
    if (have_proj_) script_save();
    proj_ = p; have_proj_ = true;
    engine_.stop_all(); open_events_.clear();
    engine_.set_mic_fader_db(float(proj_.mic_db)); engine_.set_hotkeys_fader_db(float(proj_.hotkeys_db));
    engine_.set_hotkeys_muted(proj_.hotkeys_muted);
    engine_.set_ducking(proj_.duck_amount_db, proj_.duck_threshold_db, proj_.duck_release_ms);
    have_render_result_ = false;
    script_load();
}

void App::new_session(const std::string& name) {
    if (const std::string why = switch_blocker(); !why.empty()) { toast(why); return; }
    if (have_proj_) script_save();
    proj_ = Project::create(name, root_); have_proj_ = true;
    engine_.stop_all(); open_events_.clear();
    engine_.set_mic_fader_db(0); engine_.set_hotkeys_fader_db(0); engine_.set_hotkeys_muted(false);
    engine_.set_ducking(proj_.duck_amount_db, proj_.duck_threshold_db, proj_.duck_release_ms);
    have_render_result_ = false; script_.clear(); script_dirty_ = false;
    refresh_sessions();
}

void App::next_take() {
    Project old = proj_;
    script_save();
    std::string script = script_;
    std::string base = old.name;
    for (const std::string suffix = " (next take)"; base.size() > suffix.size() && base.compare(base.size() - suffix.size(), suffix.size(), suffix) == 0;)
        base.erase(base.size() - suffix.size());                  // "X (next take) (next take)" -> "X (next take)"
    Project np = Project::create(base + " (next take)", root_);
    np.pads = old.pads;
    np.mic_db = old.mic_db; np.hotkeys_db = old.hotkeys_db; np.hotkeys_muted = old.hotkeys_muted; np.target_lufs = old.target_lufs;
    np.denoise = old.denoise; np.denoise_atten_db = old.denoise_atten_db;
    np.duck_amount_db = old.duck_amount_db; np.duck_threshold_db = old.duck_threshold_db; np.duck_release_ms = old.duck_release_ms;
    std::error_code ec;
    for (auto& f : fs::directory_iterator(old.clips_dir(), ec)) fs::copy_file(f.path(), fs::path(np.clips_dir()) / f.path().filename(), fs::copy_options::skip_existing, ec);
    proj_ = np; have_proj_ = true;
    script_ = script; script_dirty_ = true;
    open_events_.clear();
    save(); script_save(); refresh_sessions();
}

// ------------------------------------------------------------------------------------------------ input
void App::poll_inputs() {
    if (now_ < next_poll_) return;
    next_poll_ = now_ + 2.0;
    if (!engine_ok_ || demo_) return;
    inputs_ = engine_.list_inputs();
    int idx = -1;
    for (size_t i = 0; i < inputs_.size(); i++) if (inputs_[i].podmic) { idx = int(i); break; }
    podmic_idx_ = idx;
    if (idx >= 0 && !engine_.input_open()) {
        std::string e;
        if (engine_.open_input(inputs_[size_t(idx)], e)) { source_name_ = inputs_[size_t(idx)].name; cur_input_ = inputs_[size_t(idx)]; have_cur_input_ = true; }
        else audio_error_ = e;
    } else if (idx < 0 && engine_.input_open() && !engine_.recording() && lower(source_name_).find("podmic") != std::string::npos) {
        engine_.close_input(); source_name_.clear();
    }
}

// ------------------------------------------------------------------------------------------------ PodMic controls
void App::mic_write(const char* what, const std::function<void(podmic::Mic&)>& fn) {
    if (mic_state_ != 2 || !mic_link_) return;
    try { fn(mic_link_->mic()); }
    catch (const podmic::Error& e) {
        toast(std::string("Mic control: ") + e.what());
        (void)what;
        mic_link_.reset(); mic_state_ = 3; mic_next_try_ = now_ + 3.0;
    }
}

void App::mic_queue(const std::string& key, std::function<void(podmic::Mic&)> fn) {
    mic_pending_[key] = {now_ + 0.15, std::move(fn)};         // slider drags send one write after they settle
}

void App::mic_sync() {
    if (mic_state_ != 2 || !mic_link_) return;
    mic_write("read", [&](podmic::Mic& m) {
        auto st = m.read_state();
        auto flag = [&](const char* k, const std::optional<bool>& v) { if (v) mic_flags_[k] = *v; };
        flag("hpf", st.hpf); flag("mute", st.mute); flag("monitoring", st.monitoring); flag("processing", st.processing);
        flag("advanced", st.advanced); flag("comp_on", st.comp_on); flag("gate_on", st.gate_on);
        flag("exciter_on", st.exciter_on); flag("bottom_on", st.bottom_on);
        if (st.monitor_mix) mic_vals_["monitor_mix"] = float(*st.monitor_mix);
        if (st.depth) mic_vals_["depth"] = float(*st.depth);
        if (st.sparkle) mic_vals_["sparkle"] = float(*st.sparkle);
        if (st.punch) mic_vals_["punch"] = float(*st.punch);
        static const char* fields[][2] = {{"comp", "threshold"}, {"comp", "ratio"}, {"comp", "attack"}, {"comp", "release"}, {"comp", "gain"},
            {"gate", "threshold"}, {"gate", "range"}, {"gate", "attack"}, {"gate", "hold"}, {"gate", "release"}, {"gate", "hysteresis"},
            {"exciter", "harmonics"}, {"exciter", "tune"}, {"bottom", "drive"}, {"bottom", "tune"}};
        for (auto& f : fields) {
            auto v = m.read_field(f[0], f[1]);
            mic_vals_[std::string(f[0]) + "." + f[1]] = v ? float(*v) : float(podmic::default_value(f[0], f[1]));
        }
    });
}

void App::mic_poll() {
    // a connection attempt finished?
    if (mic_state_ == 1 && !mic_thread_.joinable()) mic_state_ = 0;
    if (mic_thread_.joinable() && mic_state_ != 1) {
        mic_thread_.join();
    }
    {
        std::lock_guard<std::mutex> l(mic_mu_);
        if (mic_new_link_) { mic_link_ = std::move(mic_new_link_); mic_state_ = 2; mic_sync(); }
    }
    const bool audio_present = engine_.input_open() && have_cur_input_ ? true : (engine_.input_open() && demo_);
    const bool want = audio_present || mic_hid_present();
    if (!want && mic_state_ != 1) { if (mic_link_) { mic_link_.reset(); } mic_state_ = 0; }
    if (want && (mic_state_ == 0 || mic_state_ == 3) && !mic_link_ && now_ >= mic_next_try_ && !mic_thread_.joinable()) {
        mic_state_ = 1;
        mic_next_try_ = now_ + 3.0;
        mic_thread_ = std::thread([this] {
            std::string err;
            auto link = connect_mic(err);
            std::lock_guard<std::mutex> l(mic_mu_);
            if (link) { mic_new_link_ = std::move(link); mic_error_.clear(); }
            else { mic_error_ = err; mic_state_ = 3; }
        });
    }
    // debounced writes
    for (auto it = mic_pending_.begin(); it != mic_pending_.end();) {
        if (now_ >= it->second.first) { auto fn = std::move(it->second.second); it = mic_pending_.erase(it); mic_write("write", fn); }
        else ++it;
    }
    // input gain follows the system mixer
    if (have_cur_input_ && engine_.input_open() && now_ >= gain_next_ && mic_pending_.find("gain") == mic_pending_.end()) {
        gain_next_ = now_ + 2.0;
        GainRange r; float db;
        gain_ok_ = gain_range(cur_input_, r) && gain_get(cur_input_, db);
        if (gain_ok_) { gain_range_ = r; gain_db_ = db; }
    }
}

// ------------------------------------------------------------------------------------------------ clips and pads
const Clip* App::get_clip(const std::string& file) {
    const std::string path = proj_.clips_dir() + "/" + file;
    auto it = clips_.find(path);
    if (it != clips_.end()) return it->second.get();
    Audio a; std::string e;
    if (!decode_file(path, a, e)) { toast(e); return nullptr; }
    auto c = std::make_unique<Clip>();
    c->path = path; c->data = std::move(a.data);
    Clip* raw = c.get();
    clips_[path] = std::move(c);
    return raw;
}

double App::pad_gain(Pad& p) {
    if (!p.norm_db) {
        const Clip* c = get_clip(p.clip);
        if (c) { Audio a; a.channels = 2; a.data = c->data; p.norm_db = clip_gain_db(a); }
        else p.norm_db = 0.0;
        save();
    }
    return *p.norm_db + p.gain_db;
}

void App::assign_sound(int i, const std::string& src) {
    Audio a; std::string e;
    if (!decode_file(src, a, e)) { toast(e); return; }
    fs::path stem = fs::path(src).stem();
    std::string base;
    for (char c : stem.string()) base += (std::isalnum((unsigned char)c) || c == '-' || c == '_' || c == '.') ? c : '-';
    if (base.empty()) base = "sound";
    fs::path dst = fs::path(proj_.clips_dir()) / (base + ".wav");
    for (int n = 2; fs::exists(dst); n++) dst = fs::path(proj_.clips_dir()) / (base + "-" + std::to_string(n) + ".wav");
    make_dirs(proj_.clips_dir());
    if (!write_wav24(dst.string(), a, e)) { toast(e); return; }
    Pad& p = proj_.pads[size_t(i)];
    p.clip = dst.filename().string();
    if (p.label.empty()) p.label = stem.string().substr(0, 40);
    p.norm_db = clip_gain_db(a);                         // level-match so it sits with the voice
    clips_.erase(dst.string());
    save();
}

void App::pad_press(int i) {
    if (i < 0 || size_t(i) >= proj_.pads.size()) return;
    Pad& pad = proj_.pads[size_t(i)];
    flash_[i] = 1.f;
    if (pad.clip.empty()) { edit_pad_ = i; open_edit_popup_ = true; return; }
    if (!file_exists(proj_.clips_dir() + "/" + pad.clip)) { toast("Missing sound: " + pad.clip); return; }
    if ((pad.mode == "toggle" || pad.mode == "loop") && engine_.handle_active(i)) { stop_pad(i); return; }
    const double gain = pad_gain(pad);
    if (!proj_.hotkeys_muted) engine_.play(get_clip(pad.clip), gain, pad.mode == "loop", pad.duck, i);
    if (engine_.recording()) {
        Event ev;
        ev.t = engine_.rec_seconds(); ev.pad = i; ev.clip = pad.clip; ev.gain_db = gain; ev.duck = pad.duck; ev.loop = pad.mode == "loop";
        proj_.events.push_back(ev);
        journal_.hit(proj_.events.size() - 1, ev);
        if (pad.mode != "once") open_events_[i] = proj_.events.size() - 1;      // its length is known when it ends
    }
}

void App::pad_release(int i) {
    if (i < 0 || size_t(i) >= proj_.pads.size()) return;
    if (proj_.pads[size_t(i)].mode == "momentary" && engine_.handle_active(i)) stop_pad(i);
}

void App::stop_pad(int i) {
    engine_.stop_handle(i);
    auto it = open_events_.find(i);
    if (it != open_events_.end()) {
        if (engine_.recording() && it->second < proj_.events.size()) {
            Event& ev = proj_.events[it->second];
            ev.dur = std::max(0.0, engine_.rec_seconds() - ev.t);
            journal_.end(it->second, *ev.dur);
        }
        open_events_.erase(it);
    }
}

void App::handle_keys() {
    ImGuiIO& io = ImGui::GetIO();
    if (io.WantTextInput || !have_proj_ || page_ != kSession) return;
    if (ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) return;
    for (size_t i = 0; i < proj_.pads.size() && i < 16; i++) {
        ImGuiKey k = key_for(proj_.pads[i].key);
        if (k == ImGuiKey_None || io.KeyCtrl || io.KeyAlt) continue;
        if (ImGui::IsKeyPressed(k, false)) pad_press(int(i));
        if (ImGui::IsKeyReleased(k)) pad_release(int(i));
    }
}

// ------------------------------------------------------------------------------------------------ recording
void App::start_record() {
    if (!engine_.input_open()) { toast("Connect your PodMic USB first."); return; }
    if (rendering_) { toast("Wait for the master to finish rendering."); return; }
    if (file_exists(proj_.mic_path())) next_take();               // never record over an existing take
    proj_.events.clear(); open_events_.clear();
    proj_.recording = true;
    save();
    std::string e;
    if (!engine_.start_recording(proj_.mic_path(), e)) { proj_.recording = false; toast(e); return; }
    rec_start_wall_ = now_;
    journal_.start(proj_.journal_path());
    if (prompter_with_rec_) { prompter_ = true; prompter_run_ = true; prompter_scroll_ = 0; }
}

void App::stop_record() {
    const size_t frames = engine_.stop_recording();
    const double t_end = double(frames) / kRate;
    engine_.stop_all();
    for (auto& kv : open_events_)
        if (kv.second < proj_.events.size()) proj_.events[kv.second].dur = std::max(0.0, t_end - proj_.events[kv.second].t);
    open_events_.clear();
    proj_.mic_duration = t_end; proj_.recording = false;
    save();
    journal_.discard();                                  // the take finished normally: its hits are in project.json
    prompter_run_ = false;
    refresh_sessions();
    if (t_end < 0.5) { toast("That take was too short to keep."); return; }
    render_async();
}

// ------------------------------------------------------------------------------------------------ render
void App::render_async() {
    if (rendering_) return;
    if (render_thread_.joinable()) render_thread_.join();
    if (!file_exists(proj_.mic_path())) { toast("Record something first."); return; }
    rendering_ = true; have_render_result_ = false;
    engine_.preview_close();                             // the Recordings player may hold the old master open; Windows can't replace an open file
    Project snap = proj_;
    { std::lock_guard<std::mutex> l(render_mu_); render_progress_ = "Starting"; }
    render_thread_ = std::thread([this, snap]() mutable {
        MasterResult r;
        auto progress = [this](const std::string& m) { std::lock_guard<std::mutex> l(render_mu_); render_progress_ = m; };
        DenoiseFn dfn;
        if (snap.denoise && denoise::available()) {
            dfn = [&](const std::string& src, const std::string& dst, double atten) -> std::string {
                char key[96];
                std::error_code ec;
                auto mt = fs::last_write_time(src, ec).time_since_epoch().count();
                std::snprintf(key, sizeof key, "%lld:%.1f", (long long)mt, atten);
                if (snap.clean_key == key && file_exists(dst)) return "";           // same take and strength: reuse the cleaned copy
                std::string e = denoise::run(src, dst, atten);
                if (e.empty()) snap.clean_key = key;
                return e;
            };
        }
        r = mix_master(snap, dfn, progress);
        { std::lock_guard<std::mutex> l(render_mu_); render_result_ = r; render_progress_ = snap.clean_key; }
        rendering_ = false;
    });
}

void App::export_mp3_async() {
    if (mp3_busy_ || rendering_) return;
    if (mp3_thread_.joinable()) mp3_thread_.join();
    if (!file_exists(proj_.master_path())) { toast("Render the master first."); return; }
    if (!mp3::available()) { toast("MP3 export isn't available in this build."); return; }
    mp3_busy_ = true; mp3_done_ = false;
    const Project snap = proj_;
    mp3_thread_ = std::thread([this, snap] {
        std::string err;
        Audio master;
        double lufs = 0, tp = 0; bool retried = false;
        if (read_stereo(snap.master_path(), master, err)) {
            // Lossy encoding can push true peaks up a little: check the decoded file and, if it lands above the ceiling,
            // re-limit the master with extra headroom and encode once more.
            for (int attempt = 0; attempt < 2 && err.empty(); attempt++) {
                const std::string part = snap.mp3_path() + ".part";
                err = mp3::encode(master, part, 128);
                if (!err.empty()) break;
                std::error_code ec; fs::remove(snap.mp3_path(), ec); fs::rename(part, snap.mp3_path(), ec);
                Audio dec;
                if (!decode_file(snap.mp3_path(), dec, err)) break;
                tp = true_peak_db(dec);
                auto l = integrated_loudness(dec);
                lufs = l ? *l : 0.0;
                if (tp <= kTrueCeilingDb + 0.05 || attempt == 1) break;
                retried = true;
                limit(master, kTrueCeilingDb - (tp - kTrueCeilingDb) - 0.2);
            }
        }
        { std::lock_guard<std::mutex> l(mp3_mu_); mp3_error_ = err; mp3_lufs_ = lufs; mp3_tp_ = tp; mp3_retried_ = retried; }
        mp3_busy_ = false; mp3_done_ = true;
    });
}

// ------------------------------------------------------------------------------------------------ frame


void App::draw_toast(ImVec2 d) {
    if (now_ > toast_until_ || toast_msg_.empty()) return;
    ImDrawList* dl = ImGui::GetForegroundDrawList();
    ImVec2 ts = ui::text_size(fonts.body, toast_msg_.c_str());
    const float w = ts.x + px(36), h = px(44);
    ImVec2 p((d.x - w) / 2, d.y - h - px(28));
    const float fade = float(std::min(1.0, (toast_until_ - now_) * 3.0));
    dl->AddRectFilled(ImVec2(p.x + 0, p.y + px(3)), ImVec2(p.x + w, p.y + h + px(3)), hex(0, 0.35f * fade), px(12));
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), hex(kRaised, fade), px(12));
    dl->AddRect(p, ImVec2(p.x + w, p.y + h), hex(kLine2, fade), px(12));
    ui::text_at(dl, fonts.body, ImVec2(p.x + px(18), p.y + (h - ts.y) / 2), hex(kText, fade), toast_msg_.c_str());
}

void App::frame(float dt, ImVec2 display) {
    now_ = ImGui::GetTime();
    poll_inputs();
    if (engine_.input_open() && engine_.device_lost() && !demo_) {           // unplugged mid-session
        if (engine_.recording()) { stop_record(); toast("The mic was disconnected. Your take so far was kept."); }
        else { engine_.close_input(); source_name_.clear(); have_cur_input_ = false; }
        next_poll_ = 0;                                                      // look for it again straight away
    }

    // finished render?
    if (!rendering_ && render_thread_.joinable()) {
        render_thread_.join();
        std::lock_guard<std::mutex> l(render_mu_);
        render_result_.error.empty() ? void() : toast("Render failed: " + render_result_.error);
        if (render_result_.ok) {
            have_render_result_ = true;
            if (!render_progress_.empty() && render_progress_.find(':') != std::string::npos) proj_.clean_key = render_progress_;
            save(); refresh_sessions();
            char b[96]; std::snprintf(b, sizeof b, "Master ready: %.1f LUFS, %.1f dBTP", *render_result_.final_lufs, render_result_.true_peak_db);
            toast(b);
            peaks_for_.clear();
        }
        if (sel_session_ >= 0 && size_t(sel_session_) < sessions_.size()) select_session(sel_session_);   // reopen the player on the new master
    }
    if (!mp3_busy_ && mp3_done_) {
        mp3_done_ = false;
        if (mp3_thread_.joinable()) mp3_thread_.join();
        std::lock_guard<std::mutex> l(mp3_mu_);
        if (!mp3_error_.empty()) toast("MP3 export failed: " + mp3_error_);
        else { char b[96]; std::snprintf(b, sizeof b, "MP3 ready: %.1f LUFS, %.1f dBTP", mp3_lufs_, mp3_tp_); toast(b); }
        mp3_done_shown_ = true;
    }
    // meters
    if (engine_.input_open()) {
        mic_m_.update(engine_.mic_peak_db(), dt);
    } else mic_m_.update(-90.f, dt);
    hk_m_.update(engine_.hotkeys_peak_db(), dt);
    {
        float a = std::pow(10.f, std::max(engine_.mic_peak_db(), -90.f) / 20.f) + std::pow(10.f, engine_.hotkeys_peak_db() / 20.f);
        master_m_.update(20.f * std::log10(a + 1e-9f), dt);
    }
    lufs_m_.update(engine_.input_open() || engine_.hotkeys_peak_db() > -89.f ? engine_.master_lufs() : -90.f, dt);
    for (float& f : flash_) f = std::max(0.f, f - dt * 3.5f);

    if (theme_pref_ == 0 && now_ > theme_poll_) {                          // "System": follow the OS setting
        theme_poll_ = now_ + 2.0;
        const bool d = platform::system_prefers_dark();
        if (d != theme::dark) theme::apply(d);
    }

    // global shortcuts
    ImGuiIO& io = ImGui::GetIO();
    if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_R, false)) { engine_.recording() ? stop_record() : start_record(); }
    handle_keys();
    mic_poll();
    if (now_ > update_next_check_ && now_ > 8.0 && !demo_ && !update_busy_) { update_next_check_ = now_ + 6 * 3600.0; update_check_async(); }
    if (update_done_.exchange(false)) {
        if (update_thread_.joinable()) update_thread_.join();
        if (update_after_) { auto f = std::move(update_after_); update_after_ = nullptr; f(); }
    }
    if (buzz_done_.exchange(false)) {
        if (buzz_thread_.joinable()) buzz_thread_.join();
        if (buzz_after_) { auto f = std::move(buzz_after_); buzz_after_ = nullptr; f(); }
    }

    // script autosave
    if (script_dirty_ && now_ > script_save_at_) script_save();

    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(display);
    ImGui::Begin("##main", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                    ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    const bool compact = sidebar_collapsed_ || display.x < px(1000);          // narrow windows fold the sidebar to icons
    const float sbw = compact ? px(64) : px(256), tbh = px(56);
    sidebar(sbw, display.y, compact);
    topbar(sbw, display.x - sbw, tbh);
    float top = tbh;
    if (update_info_ && !update_banner_dismissed_) {                      // impossible to miss: a bar across the top of the page
        const float bh = px(42);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(ImVec2(sbw, top), ImVec2(display.x, top + bh), hex(kInfoBg));
        dl->AddLine(ImVec2(sbw, top + bh), ImVec2(display.x, top + bh), hex(kInfoLine));
        const std::string msg = "PodStudio v" + update_info_->version + " is available.";
        ui::text_at(dl, fonts.semibold, ImVec2(sbw + px(24), top + (bh - ui::text_size(fonts.semibold, msg.c_str()).y) / 2), hex(kInfoText), msg.c_str());
        ImGui::SetCursorPos(ImVec2(display.x - px(24) - px(32) - px(8) - px(120), top + px(6)));
        if (ImGui::Button("See what's new", ImVec2(px(120), px(30)))) open_update_popup_ = true;
        ImGui::SetCursorPos(ImVec2(display.x - px(24) - px(32), top + px(6)));
        if (ImGui::Button("X", ImVec2(px(32), px(30)))) update_banner_dismissed_ = true;
        top += bh;
    }
    ImGui::SetCursorPos(ImVec2(sbw, top));
    ImVec2 avail(display.x - sbw, display.y - top);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(24), px(20)));
    ImGui::BeginChild("##page", avail, ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_None);
    ImVec2 inner(avail.x - px(48), avail.y - px(40));
    switch (page_) {
        case kSession: page_session(inner); break;
        case kMic: page_mic(inner); break;
        case kMix: page_mix(inner); break;
        case kRecordings: page_recordings(inner); break;
        case kScript: page_script(inner); break;
        case kPublish: page_publish(inner); break;
        default: break;
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::End();

    if (settings_dirty_ && !ImGui::IsMouseDown(0)) { settings_dirty_ = false; save(); }
    pad_editor();
    session_popup();
    about_popup();
    recovery_popup();
    update_popup();
    draw_toast(display);
}

// ------------------------------------------------------------------------------------------------ settings
// A tiny key=value file next to the sessions. It holds the choices that belong to the app, not to a session.
void App::load_settings() {
    std::ifstream in(fs::path(root_) / "settings.txt");
    std::string line;
    while (std::getline(in, line)) {
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = line.substr(0, eq), v = line.substr(eq + 1);
        if (k == "theme") { theme_pref_ = v == "system" ? 0 : v == "light" ? 1 : 2; theme::apply(theme_pref_ == 0 ? platform::system_prefers_dark() : theme_pref_ == 2); }
        else if (k == "sidebar") sidebar_collapsed_ = (v == "collapsed");
    }
}

void App::save_settings() {
    std::ofstream out(fs::path(root_) / "settings.txt", std::ios::trunc);
    if (!out) return;                                    // a failed settings write must never get in the way
    out << "theme=" << (theme_pref_ == 0 ? "system" : theme_pref_ == 1 ? "light" : "dark") << "\n";
    out << "sidebar=" << (sidebar_collapsed_ ? "collapsed" : "open") << "\n";
}

void App::debug_set_theme(bool use_dark) { theme_pref_ = use_dark ? 2 : 1; theme::apply(use_dark); }

// ------------------------------------------------------------------------------------------------ sidebar and top bar
static const char* const kPageNames[] = {"Session", "Mic", "Mix", "Recordings", "Script", "Publish"};

// The Record button, always reachable so you can see it armed or recording from any page. `compact` is the icon-only form.
void App::record_control(ImVec2 pos, float w, float h, bool compact) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const bool rec = engine_.recording();
    const bool ready = engine_.input_open() && !rendering_.load();
    ImGui::SetCursorPos(pos);
    ImVec2 rp = ImGui::GetCursorScreenPos();
    if (ImGui::InvisibleButton("##sbrec", ImVec2(w, h)) && (ready || rec)) { rec ? stop_record() : start_record(); }
    const bool hov = ImGui::IsItemHovered() && (ready || rec);
    if (ImGui::IsItemHovered()) {
        if (ready || rec) ImGui::SetTooltip("%s recording (%s+R)", rec ? "Stop" : "Start", platform::shortcut_key());
        else ImGui::SetTooltip("Connect your PodMic to record");
    }
    const float pulse = rec ? 0.5f + 0.5f * std::sin(float(ImGui::GetTime()) * 5.f) : 0.f;
    const ImVec2 rq(rp.x + w, rp.y + h);
    const float cy = rp.y + h / 2;
    if (rec) {
        dl->AddRectFilled(rp, rq, hex(hov ? 0xef4444 : 0xdc2626), px(10));
        if (compact) {
            dl->AddCircleFilled(ImVec2(rp.x + w / 2, cy), px(5.5f), hex(0xffffff, 0.45f + 0.55f * pulse), 20);
        } else {
            dl->AddCircleFilled(ImVec2(rp.x + px(20), cy), px(5.5f), hex(0xffffff, 0.45f + 0.55f * pulse), 20);
            const std::string t = ui::fmt_time(engine_.rec_seconds());
            ui::text_at(dl, fonts.mono, ImVec2(rp.x + px(36), rp.y + (h - ui::text_size(fonts.mono, t.c_str()).y) / 2), hex(0xffffff), t.c_str());
            const char* st = "Stop";
            ui::text_at(dl, fonts.sm, ImVec2(rq.x - px(12) - ui::text_size(fonts.sm, st).x, rp.y + (h - ui::text_size(fonts.sm, st).y) / 2), hex(0xffffff, 0.85f), st);
        }
    } else {
        const ImU32 edge = ready ? hex(kAccent, hov ? 1.f : 0.8f) : hex(kLine);
        dl->AddRectFilled(rp, rq, ready ? hex(kAccent, hov ? 0.18f : 0.10f) : hex(kRaised), px(10));
        dl->AddRect(rp, rq, edge, px(10), 0, 1.5f);
        dl->AddCircleFilled(ImVec2(rp.x + (compact ? w / 2 : px(20)), cy), px(5.5f), ready ? hex(kAccent) : hex(kFaint), 20);
        if (!compact) {
            const char* t = "Record";
            ui::text_at(dl, fonts.semibold, ImVec2(rp.x + px(36), rp.y + (h - ui::text_size(fonts.semibold, t).y) / 2), ready ? hex(kText) : hex(kFaint), t);
        }
    }
}

void App::sidebar(float w, float h, bool compact) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(ImVec2(0, 0), ImVec2(w, h), hex(kSidebar));
    dl->AddLine(ImVec2(w - 0.5f, 0), ImVec2(w - 0.5f, h), hex(kLine));
    const float pad = px(14), iw = w - pad * 2;

    // brand tile and the current session; click to switch or start a session
    {
        ImGui::SetCursorPos(ImVec2(pad, px(14)));
        ImVec2 bp = ImGui::GetCursorScreenPos();
        const float bh = px(40);
        if (ImGui::InvisibleButton("##brand", ImVec2(iw, bh))) { open_session_popup_ = true; refresh_sessions(); }
        const bool hov = ImGui::IsItemHovered();
        if (hov && !compact) dl->AddRectFilled(ImVec2(bp.x - px(6), bp.y - px(2)), ImVec2(bp.x + iw + px(6), bp.y + bh + px(2)), hex(kSidebarActive, 0.6f), px(8));
        if (hov && compact) ImGui::SetTooltip("%s", have_proj_ ? proj_.name.c_str() : "No session");
        ImVec2 lp(bp.x, bp.y + (bh - px(36)) / 2);
        ui::brand_mark(lp, px(36));
        if (!compact) {
            ui::text_at(dl, fonts.semibold, ImVec2(lp.x + px(48), bp.y + px(2)), hex(kText), "PodStudio");
            const std::string sname = ui::fit_text(fonts.sm, have_proj_ ? proj_.name : "No session", iw - px(48) - px(22));
            ui::text_at(dl, fonts.sm, ImVec2(lp.x + px(48), bp.y + px(21)), hex(kDim), sname.c_str());
            const float cx = bp.x + iw - px(8), cy = bp.y + bh / 2;
            dl->AddTriangleFilled(ImVec2(cx - px(4), cy - px(1)), ImVec2(cx + px(4), cy - px(1)), ImVec2(cx, cy + px(4)), hex(kDim));
        }
    }

    record_control(ImVec2(pad, px(68)), iw, px(38), compact);

    // pages
    float y = px(122);
    if (!compact) { ui::text_at(dl, fonts.sm, ImVec2(pad + px(8), y + px(2)), hex(kFaint), "Studio"); y += px(24); }
    for (int i = 0; i < kPageCount; i++) {
        ImGui::SetCursorPos(ImVec2(pad, y));
        char id[24]; std::snprintf(id, sizeof id, "##nav%d", i);
        char badge[8] = "";
        if (i == kRecordings && !sessions_.empty()) std::snprintf(badge, sizeof badge, "%s", sessions_.size() > 99 ? "99+" : std::to_string(sessions_.size()).c_str());
        if (ui::nav_item(id, i, kPageNames[i], page_ == i, compact, iw, badge)) page_ = Page(i);
        y += px(40);
    }

    // footer: mic status and About
    const float foot = h - px(92);
    dl->AddLine(ImVec2(pad, foot - px(6)), ImVec2(w - pad, foot - px(6)), hex(kLine));
    {
        const bool ok = engine_.input_open();
        const char* mic_text = ok ? (demo_ ? "Demo signal" : "PodMic USB connected") : "PodMic USB not connected";
        ImGui::SetCursorPos(ImVec2(pad, foot));
        ImVec2 mp = ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton("##micstatus", ImVec2(iw, px(30)));
        if (ImGui::IsItemHovered() && compact) ImGui::SetTooltip("%s", mic_text);
        const float cy = mp.y + px(15);
        dl->AddCircleFilled(ImVec2(compact ? mp.x + iw / 2 : mp.x + px(14), cy), px(4), hex(ok ? kOk : kWarn), 16);
        if (!compact) {
            const std::string t = ui::fit_text(fonts.sm, mic_text, iw - px(34));
            ui::text_at(dl, fonts.sm, ImVec2(mp.x + px(28), cy - ui::text_size(fonts.sm, t.c_str()).y / 2), hex(ok ? kOkText : kWarnText), t.c_str());
        }
    }
    ImGui::SetCursorPos(ImVec2(pad, foot + px(34)));
    {
        ImVec2 ap = ImGui::GetCursorScreenPos();
        if (ImGui::InvisibleButton("##about", ImVec2(iw, px(32)))) open_about_popup_ = true;
        const bool hov = ImGui::IsItemHovered();
        if (hov) dl->AddRectFilled(ap, ImVec2(ap.x + iw, ap.y + px(32)), hex(kSidebarActive, 0.6f), px(8));
        if (hov && compact) ImGui::SetTooltip("About PodStudio");
        const char* t = "About";
        const std::string ver = std::string("v") + PS_VERSION;
        ImVec2 ts = ui::text_size(fonts.body, t);
        ui::text_at(dl, fonts.body, ImVec2(compact ? ap.x + (iw - ts.x) / 2 : ap.x + px(14), ap.y + (px(32) - ts.y) / 2), hex(hov ? kText : kDim), t);
        if (!compact) {
            ImVec2 vs = ui::text_size(fonts.sm, ver.c_str());
            ui::text_at(dl, fonts.sm, ImVec2(ap.x + iw - px(10) - vs.x, ap.y + (px(32) - vs.y) / 2), hex(kFaint), ver.c_str());
        }
    }

    // recent sessions, in whatever room is left between the pages and the footer
    if (!compact) {
        y += px(10);
        ui::text_at(dl, fonts.sm, ImVec2(pad + px(8), y + px(4)), hex(kFaint), "Sessions");
        ImGui::SetCursorPos(ImVec2(w - pad - px(26), y));
        ImVec2 pp = ImGui::GetCursorScreenPos();
        const std::string blocked = switch_blocker();
        if (ImGui::InvisibleButton("##newsess", ImVec2(px(26), px(26)))) new_session("Session " + stamp());
        if (ImGui::IsItemHovered()) {
            dl->AddRectFilled(pp, ImVec2(pp.x + px(26), pp.y + px(26)), hex(kSidebarActive, 0.7f), px(7));
            ImGui::SetTooltip("%s", blocked.empty() ? "New session" : blocked.c_str());
        }
        const ImVec2 pc(pp.x + px(13), pp.y + px(13));
        dl->AddLine(ImVec2(pc.x - px(5), pc.y), ImVec2(pc.x + px(5), pc.y), hex(kDim), px(1.6f));
        dl->AddLine(ImVec2(pc.x, pc.y - px(5)), ImVec2(pc.x, pc.y + px(5)), hex(kDim), px(1.6f));
        y += px(30);
        const float row_h = px(46);
        for (size_t i = 0; i < sessions_.size() && i < 5 && y + row_h < foot - px(10); i++) {
            const SessionInfo& si = sessions_[i];
            const bool cur = have_proj_ && si.path == proj_.root;
            ImGui::SetCursorPos(ImVec2(pad, y));
            ImVec2 rp = ImGui::GetCursorScreenPos();
            char id[24]; std::snprintf(id, sizeof id, "##recent%zu", i);
            if (ImGui::InvisibleButton(id, ImVec2(iw, row_h - px(4))) && !cur) open_session(si.path);
            const bool hov = ImGui::IsItemHovered();
            if (hov && !cur && !blocked.empty()) ImGui::SetTooltip("%s", blocked.c_str());
            if (cur) dl->AddRectFilled(rp, ImVec2(rp.x + iw, rp.y + row_h - px(4)), hex(kSidebarActive), px(8));
            else if (hov) dl->AddRectFilled(rp, ImVec2(rp.x + iw, rp.y + row_h - px(4)), hex(kSidebarActive, 0.6f), px(8));
            const std::string nm = ui::fit_text(cur ? fonts.semibold : fonts.body, si.name, iw - px(24));
            ui::text_at(dl, cur ? fonts.semibold : fonts.body, ImVec2(rp.x + px(12), rp.y + px(4)), hex(cur || hov ? kText : kDim), nm.c_str());
            ui::text_at(dl, fonts.mono, ImVec2(rp.x + px(12), rp.y + px(22)), hex(kFaint), ui::fit_text(fonts.mono, friendly_when(si.created, si.duration), iw - px(24)).c_str());
            y += row_h;
        }
    }
}

void App::topbar(float x0, float w, float h) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddLine(ImVec2(x0, h), ImVec2(x0 + w, h), hex(kLine));
    const float by = (h - px(36)) / 2;

    ImGui::SetCursorPos(ImVec2(x0 + px(14), by));
    if (ui::icon_button("##sbtoggle", sidebar_collapsed_ ? "Show the sidebar" : "Hide the sidebar")) { sidebar_collapsed_ = !sidebar_collapsed_; save_settings(); }

    // right side, built from the edge inwards: theme control (system, light, dark), mic badge, update pill, recording badge
    float rx = x0 + w - px(14);
    {
        const float seg_w = px(34), seg_h = px(32);
        rx -= seg_w * 3;
        ImGui::SetCursorPos(ImVec2(rx, (h - seg_h) / 2));
        static const char* const tips[] = {"Follow the system theme", "Light theme", "Dark theme"};
        int sel = theme_pref_;
        if (ui::segmented("##themeseg", 3, &sel, seg_w, seg_h, [](ImDrawList* d, int i, ImVec2 c, ImVec2, ImU32 col) { ui::theme_icon(d, i, c, px(7.5f), col); })) {
            theme_pref_ = sel;
            theme::apply(sel == 0 ? platform::system_prefers_dark() : sel == 2);
            save_settings();
        }
        for (int i = 0; i < 3; i++) {                                                       // tooltips for the three icons
            const ImVec2 a(rx + seg_w * float(i), (h - seg_h) / 2), b2(a.x + seg_w, a.y + seg_h);
            if (ImGui::IsMouseHoveringRect(a, b2)) ImGui::SetTooltip("%s", tips[i]);
        }
    }
    {
        const bool ok = engine_.input_open();
        const char* t = ok ? (demo_ ? "Demo signal" : "PodMic USB") : "No mic";
        const ImVec2 ts = ui::text_size(fonts.sm, t);
        const float w2 = ts.x + px(30);
        rx -= px(10) + w2;
        ui::badge(ImVec2(rx, (h - px(24)) / 2), t, hex(ok ? kOk : kWarn), hex(ok ? kOkText : kWarnText), hex(ok ? kOkBg : kWarnBg), hex(ok ? kOkLine : kWarnLine), false);
    }

    float left_limit = x0 + px(14) + px(36) + px(12);
    if (update_info_) {
        const char* t = "Update available";
        ImVec2 ts = ui::text_size(fonts.semibold, t);
        const float bw = ts.x + px(34);
        rx -= px(10) + bw;
        ImGui::SetCursorPos(ImVec2(rx, px(9)));
        ImVec2 ub = ImGui::GetCursorScreenPos();
        if (ImGui::InvisibleButton("##upd", ImVec2(bw, px(38)))) open_update_popup_ = true;
        const bool hv = ImGui::IsItemHovered();
        dl->AddRectFilled(ub, ImVec2(ub.x + bw, ub.y + px(38)), hex(hv ? kInfoBgHover : kInfoBg), px(19));
        dl->AddRect(ub, ImVec2(ub.x + bw, ub.y + px(38)), hex(kInfoAccent), px(19));
        ui::text_at(dl, fonts.semibold, ImVec2(ub.x + px(17), ub.y + (px(38) - ts.y) / 2), hex(kInfoPillText), t);
    }
    if (engine_.recording()) {
        const std::string t = "REC  " + ui::fmt_time(engine_.rec_seconds());
        ImVec2 ts = ui::text_size(fonts.mono, t.c_str());
        const float bw = ts.x + px(34), bh = px(28);
        rx -= px(10) + bw;
        const float pulse = 0.5f + 0.5f * std::sin(float(ImGui::GetTime()) * 5.f);
        ImVec2 rp(rx, (h - bh) / 2);
        dl->AddRectFilled(rp, ImVec2(rp.x + bw, rp.y + bh), hex(kAccent, 0.14f), bh / 2);
        dl->AddRect(rp, ImVec2(rp.x + bw, rp.y + bh), hex(kAccent, 0.6f), bh / 2);
        dl->AddCircleFilled(ImVec2(rp.x + px(14), rp.y + bh / 2), px(4), hex(kAccent, 0.5f + 0.5f * pulse), 16);
        ui::text_at(dl, fonts.mono, ImVec2(rp.x + px(26), rp.y + (bh - ts.y) / 2), hex(kAccent), t.c_str());
    }

    // breadcrumb: session / page
    const std::string sname = ui::fit_text(fonts.body, have_proj_ ? proj_.name : "No session", std::max(px(80), (rx - left_limit - px(40)) * 0.6f));
    ImVec2 ss = ui::text_size(fonts.body, sname.c_str());
    ui::text_at(dl, fonts.body, ImVec2(left_limit, (h - ss.y) / 2), hex(kDim), sname.c_str());
    ui::text_at(dl, fonts.body, ImVec2(left_limit + ss.x + px(8), (h - ss.y) / 2), hex(kFaint), "/");
    ui::text_at(dl, fonts.semibold, ImVec2(left_limit + ss.x + px(24), (h - ss.y) / 2), hex(kText), kPageNames[page_]);
}

void App::about_popup() {
    if (open_about_popup_) { ImGui::OpenPopup("About PodStudio"); open_about_popup_ = false; }
    ImGui::SetNextWindowSize(ImVec2(px(700), 0));
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.45f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(26), px(22)));
    if (ImGui::BeginPopupModal("About PodStudio", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::PushFont(fonts.title); ImGui::TextUnformatted("PodStudio"); ImGui::PopFont();
        ui::label_dim((std::string("Version ") + PS_VERSION + "-" + PS_REVISION + "  -  The Tyler Woodward Project").c_str());
        ImGui::Dummy(ImVec2(0, px(8)));
        ImGui::PushTextWrapPos(px(648));
        ImGui::TextWrapped("A recording console for the RODE PodMic USB: record, fire hotkey sounds on their own track, clean up the noise, "
                           "master to -16 LUFS and send it to Buzzsprout.");
        ImGui::Dummy(ImVec2(0, px(6)));
        ImGui::PushStyleColor(ImGuiCol_Text, hexv(kDim));
        ImGui::TextWrapped("PodStudio is an independent project. It is not affiliated with, endorsed by, or sponsored by RODE Microphones. "
                           "\"RODE\", \"PodMic\" and \"RODE Central\" are trademarks of their owner and are used only to describe the hardware "
                           "this software works with. PodStudio works with the PodMic USB only.");
        ImGui::PopStyleColor();
        ImGui::PopTextWrapPos();
        ImGui::Dummy(ImVec2(0, px(10)));
        ImGui::PushFont(fonts.semibold); ImGui::TextUnformatted("Credits"); ImGui::PopFont();
        static const char* credits[][2] = {
            {"PodMic control protocol and tables", "podmicusb-doctor by rumkit (MIT)"},
            {"Noise reduction", "DeepFilterNet by Hendrik Schroter (MIT or Apache-2.0)"},
            {"Loudness", "ITU-R BS.1770-4"},
            {"Interface", "Dear ImGui by Omar Cornut (MIT)"},
            {"Audio", "miniaudio by David Reid (public domain / MIT-0)"},
            {"Project files", "nlohmann/json by Niels Lohmann (MIT)"},
            {"Typefaces", "Inter (SIL OFL), Cousine (Apache-2.0)"},
        };
        for (auto& c : credits) {                                            // one line each: what, then who
            ImVec2 p = ImGui::GetCursorScreenPos();
            ImGui::GetWindowDrawList()->AddText(fonts.sm, ui::font_px(fonts.sm), p, hex(kDim), c[0]);
            ImGui::SetCursorScreenPos(ImVec2(p.x + px(190), p.y - px(1)));
            ImGui::TextUnformatted(c[1]);
            ImGui::Dummy(ImVec2(0, px(1)));
        }
        ImGui::Dummy(ImVec2(0, px(6)));
        ui::label_dim("Copyright 2026 The Tyler Woodward Project. MIT licensed.");
        ImGui::Dummy(ImVec2(0, px(10)));
        if (ui::primary_button("Close", px(100), px(38)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::SameLine();
        if (ImGui::Button("Project page", ImVec2(px(130), px(38)))) platform::open_url("https://github.com/thetylerwoodwardproject/podstudio");
        ImGui::SameLine();
        if (ImGui::Button("Releases", ImVec2(px(100), px(38)))) platform::open_url("https://github.com/thetylerwoodwardproject/podstudio/releases");
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();
}

void App::session_popup() {
    if (open_session_popup_) { ImGui::OpenPopup("Sessions"); open_session_popup_ = false; new_name_[0] = 0; }
    ImGui::SetNextWindowSize(ImVec2(px(540), 0));
    ImVec2 c = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(c, ImGuiCond_Appearing, ImVec2(0.5f, 0.4f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(22), px(20)));
    if (ImGui::BeginPopupModal("Sessions", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::PushFont(fonts.title); ImGui::TextUnformatted("Sessions"); ImGui::PopFont();
        ui::label_dim("Each session is a folder with its mic take, sounds and master.");
        ImGui::Dummy(ImVec2(0, px(6)));
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - px(96) - ImGui::GetStyle().ItemSpacing.x);
        ImGui::InputTextWithHint("##nn", "Name a new session", new_name_, sizeof new_name_);
        ImGui::SameLine();
        if (ui::primary_button("Create", px(96), px(38)) ) {
            std::string n = new_name_[0] ? new_name_ : "Session " + stamp();
            new_session(n); ImGui::CloseCurrentPopup();
        }
        ImGui::Dummy(ImVec2(0, px(4)));
        ImGui::BeginChild("##slist", ImVec2(0, px(260)), ImGuiChildFlags_None);
        for (size_t i = 0; i < sessions_.size(); i++) {
            auto& s = sessions_[i];
            const bool cur = have_proj_ && fs::path(s.path) == fs::path(proj_.root);
            ImGui::PushID(int(i));
            ImVec2 p = ImGui::GetCursorScreenPos();
            const float w = ImGui::GetContentRegionAvail().x, h = px(52);
            if (ImGui::InvisibleButton("##row", ImVec2(w, h)) && !cur) { open_session(s.path); ImGui::CloseCurrentPopup(); }
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), hex(cur ? kMuted : ImGui::IsItemHovered() ? kRaised : kBg), px(10));
            ui::text_at(dl, fonts.semibold, ImVec2(p.x + px(14), p.y + px(8)), hex(kText), ui::fit_text(fonts.semibold, s.name, w - px(28)).c_str());
            std::string sub = s.created + (s.duration > 0 ? "  -  " + ui::fmt_time(s.duration) : "") + (s.has_master ? "  -  mastered" : "");
            ui::text_at(dl, fonts.sm, ImVec2(p.x + px(14), p.y + px(29)), hex(kDim), sub.c_str());
            ImGui::PopID();
        }
        if (sessions_.empty()) ui::label_dim("No sessions yet.");
        ImGui::EndChild();
        if (ImGui::Button("Show folder")) platform::reveal(root_);
        ImGui::SameLine();
        if (ImGui::Button("Check for updates")) { update_manual_ = true; update_check_async(); ImGui::CloseCurrentPopup(); }
        ImGui::SameLine();
        if (ImGui::Button("About")) { open_about_popup_ = true; ImGui::CloseCurrentPopup(); }
        ImGui::SameLine();
        if (ImGui::Button("Close") || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();
}

void App::update_check_async() {
    if (update_busy_ || !http_) return;
    if (update_thread_.joinable()) update_thread_.join();
    update_busy_ = true;
    update_thread_ = std::thread([this] {
        std::optional<updates::UpdateInfo> info; std::string err;
        try { info = updates::check(*http_, std::string(PS_VERSION) + "-" + PS_REVISION, kUserAgent); }
        catch (const std::exception& e) { err = e.what(); }
        std::lock_guard<std::mutex> l(update_mu_);
        update_error_ = err;
        update_after_ = [this, info] {
            update_info_ = info;
            if (update_manual_) {
                update_manual_ = false;
                if (!info && update_error_.empty()) toast(std::string("You're up to date (v") + PS_VERSION + ")."); 
                else if (!update_error_.empty()) toast("Couldn't check for updates. " + update_error_);
                else open_update_popup_ = true;
            }
        };
        update_busy_ = false; update_done_ = true;
    });
}

void App::update_download_async() {
    if (update_busy_ || !update_info_) return;
    if (update_thread_.joinable()) update_thread_.join();
    update_busy_ = true; update_frac_ = 0.f;
    const updates::UpdateInfo info = *update_info_;
    { std::lock_guard<std::mutex> l(update_mu_); update_error_.clear(); update_status_ = "Downloading..."; }
    update_thread_ = std::thread([this, info] {
        std::string path, err;
        try {
            path = updates::download(*http_, info, platform::exe_dir() + "/../update-cache", kUserAgent,
                                     [this](uint64_t a, uint64_t b) { update_frac_ = b ? float(double(a) / double(b)) : -1.f; });
        } catch (const std::exception& e) { err = e.what(); }
        std::lock_guard<std::mutex> l(update_mu_);
        update_error_ = err; update_path_ = path; update_status_ = err.empty() ? "Downloaded and verified. PodStudio will close, update, and open again." : "";
        update_busy_ = false; update_done_ = true; update_frac_ = -1.f;
    });
}

void App::update_popup() {
    if (open_update_popup_) { ImGui::OpenPopup("Update available"); open_update_popup_ = false; }
    ImGui::SetNextWindowSize(ImVec2(px(500), 0));
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.4f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(24), px(22)));
    if (ImGui::BeginPopupModal("Update available", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize)) {
        if (!update_info_) { ImGui::CloseCurrentPopup(); ImGui::EndPopup(); ImGui::PopStyleVar(); return; }
        const updates::UpdateInfo& u = *update_info_;
        ImGui::PushFont(fonts.title); ImGui::Text("PodStudio v%s is available", u.version.c_str()); ImGui::PopFont();
        ui::label_dim((std::string("You have v") + PS_VERSION + "-" + PS_REVISION + ".").c_str());
        ImGui::Dummy(ImVec2(0, px(6)));
        ImGui::BeginChild("##notes", ImVec2(px(452), px(130)), ImGuiChildFlags_Borders);
        ImGui::PushTextWrapPos(px(430));
        ImGui::TextUnformatted(u.notes.empty() ? "No release notes." : u.notes.substr(0, 1800).c_str());
        ImGui::PopTextWrapPos();
        ImGui::EndChild();
        std::string status, error, path;
        { std::lock_guard<std::mutex> l(update_mu_); status = update_status_; error = update_error_; path = update_path_; }
        ImGui::Dummy(ImVec2(0, px(4)));
        const bool can = u.can_install() && platform::installed_by_setup();
        if (!u.problems.empty()) { ImGui::PushStyleColor(ImGuiCol_Text, hexv(kWarn)); for (auto& p : u.problems) ui::label_dim(p.c_str()); ImGui::PopStyleColor(); }
        else if (!platform::installed_by_setup()) ui::label_dim("This copy wasn't installed with the setup program, so install the new version the same way. The release page has the download.");
        else ui::label_dim("The download is checked against the checksum published with the release.");
        if (update_busy_) {
            ui::label_dim(status.c_str());
            ImVec2 p = ImGui::GetCursorScreenPos(); const float w = px(452), f = update_frac_.load();
            ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(p.x, p.y + px(4)), ImVec2(p.x + w, p.y + px(8)), hex(kMuted), px(2));
            if (f >= 0) ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(p.x, p.y + px(4)), ImVec2(p.x + w * f, p.y + px(8)), hex(kText), px(2));
            ImGui::Dummy(ImVec2(0, px(12)));
        } else if (!error.empty()) { ImGui::PushStyleColor(ImGuiCol_Text, hexv(kErrText)); ImGui::TextWrapped("%s", error.c_str()); ImGui::PopStyleColor(); }
        else if (!status.empty()) ui::label_dim(status.c_str());
        ImGui::Dummy(ImVec2(0, px(8)));
        const bool ready = !path.empty() && error.empty() && !update_busy_;
        if (ready) {
            if (ui::primary_button("Install and restart", px(190), px(38))) {
                if (engine_.recording()) toast("Finish your recording first.");
                else if (platform::start_detached(path, {"/SILENT", "/SUPPRESSMSGBOXES", "/NORESTART", "/CLOSEAPPLICATIONS", "/RELAUNCH=1"})) quit_ = true;
                else toast("Couldn't start the installer. You can run it yourself: " + path);
            }
        } else {
            if (!can || update_busy_) ImGui::BeginDisabled();
            if (ui::primary_button("Download and install", px(200), px(38))) update_download_async();
            if (!can || update_busy_) ImGui::EndDisabled();
        }
        ImGui::SameLine();
        if (ImGui::Button("View release", ImVec2(px(120), px(38)))) platform::open_url(u.page);
        ImGui::SameLine();
        if (ImGui::Button("Later", ImVec2(px(80), px(38))) && !update_busy_) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();
}

void App::recover(const std::string& path) {
    Recovery r = recover_session(path);
    if (!r.ok) { toast("Couldn't recover: " + r.error); return; }
    char b[96]; std::snprintf(b, sizeof b, "Recovered %s of audio.", ui::fmt_time(r.seconds).c_str());
    toast(b);
    refresh_sessions();
    open_session(path);
    sel_session_ = -1;
    render_async();                                      // the master was never made for this take
}

void App::recovery_popup() {
    if (open_recover_popup_) { ImGui::OpenPopup("Recover"); open_recover_popup_ = false; }
    ImGui::SetNextWindowSize(ImVec2(px(470), 0));
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.4f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(24), px(22)));
    if (ImGui::BeginPopupModal("Recover", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::PushFont(fonts.title); ImGui::TextUnformatted("A recording didn't finish"); ImGui::PopFont();
        ImGui::Dummy(ImVec2(0, px(4)));
        ImGui::PushTextWrapPos(px(420));
        ImGui::TextWrapped("PodStudio closed while \"%s\" was recording. The audio is on disk and your hotkey hits were journaled as you pressed them, "
                           "so the take can be repaired. Nothing is deleted.", recover_name_.c_str());
        ImGui::PopTextWrapPos();
        ImGui::Dummy(ImVec2(0, px(10)));
        if (ui::primary_button("Recover it", px(130), px(38))) { recover(recover_path_); ImGui::CloseCurrentPopup(); }
        ImGui::SameLine();
        if (ImGui::Button("Not now", ImVec2(px(100), px(38)))) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();
}

void App::pad_editor() {
    if (open_edit_popup_ && edit_pad_ >= 0 && size_t(edit_pad_) < proj_.pads.size()) {
        std::snprintf(edit_label_, sizeof edit_label_, "%s", proj_.pads[size_t(edit_pad_)].label.c_str());
        ImGui::OpenPopup("Edit pad");
        open_edit_popup_ = false;
    }
    ImGui::SetNextWindowSize(ImVec2(px(440), 0));
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.4f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(22), px(20)));
    if (ImGui::BeginPopupModal("Edit pad", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize)) {
        if (edit_pad_ < 0 || size_t(edit_pad_) >= proj_.pads.size()) { ImGui::CloseCurrentPopup(); ImGui::EndPopup(); ImGui::PopStyleVar(); return; }
        Pad& p = proj_.pads[size_t(edit_pad_)];
        ImGui::PushFont(fonts.title);
        ImGui::Text("Pad %d", edit_pad_ + 1);
        ImGui::PopFont();
        ImGui::Dummy(ImVec2(0, px(4)));
        ui::label_dim("Sound");
        std::string cur = p.clip.empty() ? "No sound chosen" : p.clip;
        if (ui::primary_button("Choose a sound...", 0, px(36))) {
            std::string f = platform::open_file_dialog("Choose a sound", "Audio files", "*.wav;*.mp3;*.flac;*.ogg;*.m4a");
            if (!f.empty()) { assign_sound(edit_pad_, f); std::snprintf(edit_label_, sizeof edit_label_, "%s", p.label.c_str()); }
        }
        ImGui::SameLine(); ImGui::AlignTextToFramePadding(); ui::label_dim(cur.c_str());
        ImGui::Dummy(ImVec2(0, px(6)));
        ui::label_dim("Label");
        ImGui::SetNextItemWidth(-1);
        if (ImGui::InputText("##label", edit_label_, sizeof edit_label_)) { p.label = edit_label_; }
        ui::label_dim("Key");
        char key[4]; std::snprintf(key, sizeof key, "%s", p.key.c_str());
        ImGui::SetNextItemWidth(px(80));
        if (ImGui::InputText("##key", key, sizeof key)) p.key = key;
        ImGui::Dummy(ImVec2(0, px(4)));
        ui::label_dim("Button mode");
        static const char* modes[] = {"once", "momentary", "toggle", "loop"};
        for (int m = 0; m < 4; m++) {
            if (m) ImGui::SameLine();
            if (ui::chip(mode_name(modes[m]), p.mode == modes[m], px(84))) p.mode = modes[m];
        }
        ImGui::Dummy(ImVec2(0, px(6)));
        float g = float(p.gain_db);
        if (ui::slider_row("Level", &g, -24.f, 12.f, "%+.1f dB", px(396), "Added to the automatic level-matching.")) p.gain_db = double(g);
        ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted("Duck under my voice");
        ImGui::SameLine(px(352));
        ui::toggle("##duck", &p.duck);
        ImGui::Dummy(ImVec2(0, px(8)));
        if (ui::primary_button("Done", px(110), px(38))) { save(); ImGui::CloseCurrentPopup(); }
        ImGui::SameLine();
        if (!p.clip.empty() && ImGui::Button("Remove sound")) { p.clip.clear(); p.label.clear(); p.norm_db.reset(); engine_.stop_handle(edit_pad_); save(); }
        ImGui::SameLine();
        if (ImGui::Button("Test") && !p.clip.empty()) { const Clip* c = get_clip(p.clip); if (c) engine_.play(c, pad_gain(p), false, false, 100 + edit_pad_); }
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();
}

// ------------------------------------------------------------------------------------------------ script storage
void App::script_load() {
    script_.clear(); script_dirty_ = false;
    std::ifstream f(proj_.root + "/script.txt", std::ios::binary);
    if (f) { std::stringstream ss; ss << f.rdbuf(); script_ = ss.str(); }
}

void App::script_save() {
    if (!have_proj_ || !script_dirty_) return;
    script_dirty_ = false;
    if (script_.empty() && !file_exists(proj_.root + "/script.txt")) return;
    std::ofstream f(proj_.root + "/script.txt", std::ios::binary | std::ios::trunc);
    f << script_;
}

void App::debug_select_session(int i) { if (i >= 0 && size_t(i) < sessions_.size()) sel_session_ = i; }

}  // namespace ps
