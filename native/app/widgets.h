// Custom-drawn controls: LED meters, faders, pads, toggles, tab bar, cards.
#pragma once
#include <imgui.h>

#include <functional>
#include <string>
#include <vector>

namespace ui {

// A meter value that rises instantly and falls smoothly, with a peak-hold tick.
struct MeterState {
    float level = -90.f, peak = -90.f, hold_t = 0.f;
    void update(float db, float dt);
};

// Vertical LED meter with a dBFS ruler. `h` is the height in pixels; width is derived.
void meter_vertical(const char* id, const MeterState& m, float h, bool ruler_right = true, float target_db = -1000.f);   // target_db: a marked level (e.g. -16 LUFS)
// Horizontal thin meter, used in the Recordings player.
void meter_horizontal(const MeterState& m, float w, float h);

// Vertical fader, -60..+12 dB, with a detent and highlighted mark at 0 dB. Double-click resets. Returns true on change.
bool fader(const char* id, float* db, float h, unsigned color = 0xfafafa);

bool toggle(const char* id, bool* v);
std::string fit_text(ImFont* f, const std::string& text, float max_w);       // shortened with ... to fit a width
bool chip(const char* label, bool selected, float min_w = 0);
// A sidebar row: page icon (0 Session, 1 Mic, 2 Mix, 3 Recordings, 4 Script, 5 Publish) and label, `w` pixels wide. When
// `collapsed` only the icon shows, with the label as a tooltip. `badge` is an optional count at the right.
bool nav_item(const char* id, int icon, const char* label, bool active, bool collapsed, float w, const char* badge = nullptr);
// The app's mark for the sidebar: a dark tile with a white microphone. `p` is the top-left.
void brand_mark(ImVec2 p, float size);
// The top bar's sidebar toggle (a window with a left panel).
bool icon_button(const char* id, const char* tip);
bool primary_button(const char* label, float w = 0, float h = 0);
bool danger_button(const char* label, float w = 0, float h = 0);
bool record_button(bool recording, float size, bool enabled);
// A hotkey pad. Returns true when clicked. `flash` 0..1 lights it. `active` shows a playing/looping state.
bool pad_button(const char* id, ImVec2 size, const char* key, const char* label, const char* mode_text, ImU32 color,
                float flash, bool active, bool empty, bool ducks);

// Card: rounded raised surface with a hairline border. Use begin/end like a child window.
bool card_begin(const char* id, ImVec2 size, const char* title = nullptr, const char* subtitle = nullptr);
void card_end();

void label_dim(const char* text);
void label_value(const char* label, const char* value, ImU32 value_color = 0);
ImVec2 text_size(ImFont* f, const char* t);
void text_at(ImDrawList* dl, ImFont* f, ImVec2 p, ImU32 col, const char* t);
float font_px(ImFont* f);                                    // the size a font is really drawn at (see theme::setup)
// Slider with a label above, a value readout on the right, and the app's look. Returns true on change.
bool slider_row(const char* label, float* v, float lo, float hi, const char* fmt, float w, const char* hint = nullptr);

// A horizontal level bar on a -60..0 dBFS scale: green, amber from -12, red from -3, a tick at -12, a peak mark, and the level and
// peak as numbers on the right. `show_scale` adds the dB labels underneath.
// `large` is the console's taller bar with a bigger readout. `target_db` draws a blue mark (the -16 LUFS target); `off` shows "--" and no bar.
void level_meter(const MeterState& m, float w, bool show_scale = false, bool large = false, float target_db = -1000.f, bool off = false);
// A horizontal fader, -60..+12 dB, notch at unity, double-click for 0 dB. `w` includes the thumb. Returns true on change.
bool hfader(const char* id, float* db, float w);
// Joined buttons with one selected. `draw_item(dl, index, centre, size, colour)` paints each. Returns true when the selection changed.
bool segmented(const char* id, int n, int* sel, float item_w, float h,
               const std::function<void(ImDrawList*, int, ImVec2, ImVec2, ImU32)>& draw_item);
// A small rounded label with a coloured dot (Ready, PodMic USB). `p` is the top-left, or the top-right if `align_right`. Returns the width.
float badge(ImVec2 p, const char* text, ImU32 dot, ImU32 fg, ImU32 bg, ImU32 line, bool align_right);
float kbd(ImVec2 p, const char* text);                                      // a key cap ("Ctrl"); `p` is the top-left. Returns the width.
void theme_icon(ImDrawList* dl, int kind, ImVec2 centre, float r, ImU32 col);   // 0 system (monitor), 1 light (sun), 2 dark (moon)
// The mic's tone shape, drawn from `gains_db` (samples spread evenly over 20 Hz to 20 kHz on a log axis, +-12 dB). Pass 0 for a
// marker frequency to leave it out. A sketch made from the settings, not a measurement.
void tone_curve(ImVec2 size, const std::vector<float>& gains_db, float bottom_hz, float exciter_hz);
// An input/output graph (-60..0 dB both ways) for the compressor or the gate. `out_db` is sampled evenly from -60 to 0 dB in.
void transfer_curve(ImVec2 size, unsigned color, const std::vector<float>& out_db, float threshold_db);

// A bordered row: a label, an optional dimmer line under it and a switch at the right. Returns true when the switch was pressed.
bool setting_toggle(const char* id, const char* label, const char* sub, bool* v, float w, bool enabled = true);

float db_to_frac(float db);                              // -60..0 -> 0..1 for the meter scale
std::string fmt_time(double s, bool tenths = false);

}  // namespace ui
