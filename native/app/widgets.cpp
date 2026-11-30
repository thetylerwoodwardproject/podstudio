#include "widgets.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <vector>

#include "theme.h"

using namespace theme;

namespace ui {

static float clampf(float v, float lo, float hi) { return std::max(lo, std::min(hi, v)); }

float db_to_frac(float db) { return clampf((db + 60.f) / 60.f, 0.f, 1.f); }

std::string fmt_time(double s, bool tenths) {
    if (s < 0) s = 0;
    long t = long(s);
    char b[32];
    if (t >= 3600) std::snprintf(b, sizeof b, "%ld:%02ld:%02ld", t / 3600, (t / 60) % 60, t % 60);
    else if (tenths) std::snprintf(b, sizeof b, "%02ld:%02ld.%ld", t / 60, t % 60, long((s - double(t)) * 10));
    else std::snprintf(b, sizeof b, "%02ld:%02ld", t / 60, t % 60);
    return b;
}

ImVec2 text_size(ImFont* f, const char* t) {
    ImGui::PushFont(f);
    ImVec2 s = ImGui::CalcTextSize(t);
    ImGui::PopFont();
    return s;
}

// The size ImGui itself draws this font at. The fonts are baked at size * raster_scale and shown at io.FontGlobalScale (see
// theme::setup), so text drawn straight onto a draw list must apply that scale too, or on a retina Mac it comes out twice as big.
float font_px(ImFont* f) { return f->FontSize * f->Scale * ImGui::GetIO().FontGlobalScale; }

void text_at(ImDrawList* dl, ImFont* f, ImVec2 p, ImU32 col, const char* t) {
    dl->AddText(f, font_px(f), p, col, t);
}

void MeterState::update(float db, float dt) {
    if (db > level) level = db; else level = std::max(db, level - 30.f * dt);
    if (db >= peak) { peak = db; hold_t = 1.4f; }
    else { hold_t -= dt; if (hold_t < 0) peak = std::max(level, peak - 20.f * dt); }
}

// ------------------------------------------------------------------------------------------------ meters
void meter_vertical(const char* id, const MeterState& m, float h, bool ruler_right, float target_db) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float bar_w = px(14), ruler_w = px(30);
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::PushID(id);
    ImGui::Dummy(ImVec2(bar_w + ruler_w, h));
    ImGui::PopID();
    const int N = 40;
    const float gap = px(2), seg_h = (h - gap * (N - 1)) / N;
    for (int i = 0; i < N; i++) {
        const float db_top = -60.f + (i + 1) * 60.f / N, db_mid = db_top - 30.f / N;
        const float y1 = p.y + h - i * (seg_h + gap), y0 = y1 - seg_h;
        ImU32 on = db_mid > -3.f ? hex(kAccent) : db_mid > -12.f ? hex(kWarn) : hex(kOk);
        bool lit = m.level >= db_mid;
        dl->AddRectFilled(ImVec2(p.x, y0), ImVec2(p.x + bar_w, y1), lit ? on : hex(kMeterOff), px(2));
    }
    if (m.peak > -59.f) {                                                    // peak-hold tick
        float y = p.y + h - db_to_frac(m.peak) * h;
        dl->AddRectFilled(ImVec2(p.x - px(2), y - px(1.5f)), ImVec2(p.x + bar_w + px(2), y + px(1.5f)), hex(kText, 0.95f), px(1));
    }
    if (target_db > -999.f) {                                              // a marked level, drawn across the bar
        const float y = p.y + h - db_to_frac(target_db) * h;
        dl->AddLine(ImVec2(p.x - px(3), y), ImVec2(p.x + bar_w + px(3), y), hex(0x38bdf8), px(2));
        if (ruler_right) {
            char t[16]; std::snprintf(t, sizeof t, "%.0f", double(target_db));
            ImVec2 ts = text_size(fonts.sm, t);
            text_at(dl, fonts.sm, ImVec2(p.x + bar_w + px(8), y - ts.y / 2), hex(0x38bdf8), t);
        }
    }
    if (ruler_right) {
        // Scale labels, skipping any that would land on the one above (small windows give the meter little height).
        const int marks[] = {0, -6, -12, -24, -36, -48};
        float last_y = -1e9f;
        const float th = text_size(fonts.sm, "-48").y;
        const bool has_target = target_db > -999.f;
        const float target_y = has_target ? p.y + h - db_to_frac(target_db) * h : 0.f;
        for (int db : marks) {
            float y = p.y + h - db_to_frac(float(db)) * h;
            char t[8]; std::snprintf(t, sizeof t, "%d", db);
            ImVec2 ts = text_size(fonts.sm, t);
            float ty = std::max(p.y, std::min(p.y + h - ts.y, y - ts.y / 2));
            if (ty - last_y < th + px(2)) continue;
            if (has_target && std::fabs(y - target_y) < th) continue;           // the target's own label takes this spot
            last_y = ty;
            text_at(dl, fonts.sm, ImVec2(p.x + bar_w + px(8), ty), db == 0 ? hex(kText) : hex(kFaint), t);
        }
    }
}

void meter_horizontal(const MeterState& m, float w, float h) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(w, h));
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), hex(kMeterOff), h / 2);
    float f = db_to_frac(m.level);
    if (f > 0) {
        ImU32 c = m.level > -3.f ? hex(kAccent) : m.level > -12.f ? hex(kWarn) : hex(kOk);
        dl->AddRectFilled(p, ImVec2(p.x + w * f, p.y + h), c, h / 2);
    }
}

// ------------------------------------------------------------------------------------------------ fader
bool fader(const char* id, float* db, float h, unsigned color) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float w = px(40), thumb_w = px(34), thumb_h = px(16);
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton(id, ImVec2(w, h));
    bool changed = false;
    const float travel = h - thumb_h;
    if (ImGui::IsItemActive()) {
        float f = 1.f - (ImGui::GetIO().MousePos.y - p.y - thumb_h / 2) / travel;
        float v = -60.f + clampf(f, 0.f, 1.f) * 72.f;
        if (std::fabs(v) < 1.4f) v = 0.f;                                    // detent at unity
        if (v != *db) { *db = v; changed = true; }
    }
    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) { *db = 0.f; changed = true; }
    if (ImGui::IsItemHovered()) {
        float wheel = ImGui::GetIO().MouseWheel;
        if (wheel != 0) { *db = clampf(*db + wheel * 1.0f, -60.f, 12.f); changed = true; }
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
    }
    const float cx = p.x + w / 2;
    const float frac = (clampf(*db, -60.f, 12.f) + 60.f) / 72.f;
    const float ty = p.y + travel * (1.f - frac) + thumb_h / 2;                  // thumb centre
    const float unity_y = p.y + travel * (1.f - 60.f / 72.f) + thumb_h / 2;
    dl->AddRectFilled(ImVec2(cx - px(2), p.y + thumb_h / 2), ImVec2(cx + px(2), p.y + h - thumb_h / 2), hex(kMeterOff), px(2));
    dl->AddRectFilled(ImVec2(cx - px(2), ty), ImVec2(cx + px(2), p.y + h - thumb_h / 2), hex(color, 0.55f), px(2));
    // unity mark
    dl->AddLine(ImVec2(p.x, unity_y), ImVec2(p.x + px(6), unity_y), hex(kText, 0.85f), 1.5f);
    dl->AddLine(ImVec2(p.x + w - px(6), unity_y), ImVec2(p.x + w, unity_y), hex(kText, 0.85f), 1.5f);
    const bool hot = ImGui::IsItemActive() || ImGui::IsItemHovered();
    dl->AddRectFilled(ImVec2(cx - thumb_w / 2, ty - thumb_h / 2), ImVec2(cx + thumb_w / 2, ty + thumb_h / 2),
                      hot ? hex(0xffffff) : hex(0xe4e4e7), px(5));
    dl->AddRect(ImVec2(cx - thumb_w / 2, ty - thumb_h / 2), ImVec2(cx + thumb_w / 2, ty + thumb_h / 2), hex(0, 0.35f), px(5));
    dl->AddLine(ImVec2(cx - px(8), ty), ImVec2(cx + px(8), ty), hex(kFaint), 1.5f);
    return changed;
}

// ------------------------------------------------------------------------------------------------ small controls
std::string fit_text(ImFont* f, const std::string& text, float max_w) {
    if (text_size(f, text.c_str()).x <= max_w) return text;
    std::string t = text;
    while (!t.empty()) {
        do t.pop_back(); while (!t.empty() && (static_cast<unsigned char>(t.back()) & 0xC0) == 0x80);      // whole UTF-8 characters
        while (!t.empty() && t.back() == ' ') t.pop_back();
        if (text_size(f, (t + "...").c_str()).x <= max_w) return t + "...";
    }
    return "...";
}

bool toggle(const char* id, bool* v) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float w = px(38), h = px(22);
    ImVec2 p = ImGui::GetCursorScreenPos();
    bool pressed = ImGui::InvisibleButton(id, ImVec2(w, h));
    if (pressed) *v = !*v;
    const bool hov = ImGui::IsItemHovered();
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), *v ? hex(kText) : hex(hov ? kLine2 : kMuted), h / 2);
    const float r = h / 2 - px(3);
    dl->AddCircleFilled(ImVec2(*v ? p.x + w - h / 2 : p.x + h / 2, p.y + h / 2), r, *v ? hex(kBg) : hex(kDim), 20);
    return pressed;
}

bool chip(const char* label, bool selected, float min_w) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 ts = text_size(fonts.body, label);
    const float w = std::max(min_w, ts.x + px(26)), h = px(32);
    ImVec2 p = ImGui::GetCursorScreenPos();
    bool pressed = ImGui::InvisibleButton(label, ImVec2(w, h));
    const bool hov = ImGui::IsItemHovered();
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), selected ? hex(kMuted) : hex(hov ? kRaised : kBg), px(8));
    dl->AddRect(p, ImVec2(p.x + w, p.y + h), hex(selected ? kLine2 : kLine), px(8));
    text_at(dl, fonts.body, ImVec2(p.x + (w - ts.x) / 2, p.y + (h - ts.y) / 2), selected ? hex(kText) : hex(kDim), label);
    return pressed;
}

// ---- tab icons, drawn with lines so no icon font is needed. `c` is the centre, `s` the size in pixels.
static void tab_icon(ImDrawList* dl, int kind, ImVec2 c, float s, ImU32 col) {
    const float r = s / 2, w = std::max(1.5f, s * 0.11f);
    switch (kind) {
        case 0:                                                                   // Session: the record symbol
            dl->AddCircle(c, r * 0.95f, col, 24, w);
            dl->AddCircleFilled(c, r * 0.42f, col, 20);
            break;
        case 1: {                                                                 // Mic: capsule, cradle and stand
            dl->AddRect(ImVec2(c.x - r * 0.32f, c.y - r), ImVec2(c.x + r * 0.32f, c.y + r * 0.2f), col, r * 0.32f, 0, w);
            dl->PathArcTo(ImVec2(c.x, c.y - r * 0.05f), r * 0.68f, 0.f, 3.14159f, 16);
            dl->PathStroke(col, 0, w);
            dl->AddLine(ImVec2(c.x, c.y + r * 0.63f), ImVec2(c.x, c.y + r), col, w);
            dl->AddLine(ImVec2(c.x - r * 0.4f, c.y + r), ImVec2(c.x + r * 0.4f, c.y + r), col, w);
            break; }
        case 2:                                                                   // Mix: three sliders
            for (int i = 0; i < 3; i++) {
                const float x = c.x - r * 0.7f + i * r * 0.7f, k = (i == 0 ? 0.25f : i == 1 ? -0.3f : 0.1f);
                dl->AddLine(ImVec2(x, c.y - r), ImVec2(x, c.y + r), col, w);
                dl->AddRectFilled(ImVec2(x - r * 0.24f, c.y + r * k - r * 0.14f), ImVec2(x + r * 0.24f, c.y + r * k + r * 0.14f), col, 2.f);
            }
            break;
        case 3: {                                                                 // Recordings: a music note
            dl->AddCircleFilled(ImVec2(c.x - r * 0.4f, c.y + r * 0.62f), r * 0.34f, col, 16);
            dl->AddLine(ImVec2(c.x - r * 0.07f, c.y + r * 0.62f), ImVec2(c.x - r * 0.07f, c.y - r * 0.85f), col, w);
            dl->AddLine(ImVec2(c.x - r * 0.07f, c.y - r * 0.85f), ImVec2(c.x + r * 0.7f, c.y - r * 0.55f), col, w);
            dl->AddLine(ImVec2(c.x + r * 0.7f, c.y - r * 0.55f), ImVec2(c.x + r * 0.7f, c.y - r * 0.15f), col, w);
            break; }
        case 4:                                                                   // Script: a page with lines
            dl->AddRect(ImVec2(c.x - r * 0.72f, c.y - r), ImVec2(c.x + r * 0.72f, c.y + r), col, 2.5f, 0, w);
            for (int i = 0; i < 3; i++)
                dl->AddLine(ImVec2(c.x - r * 0.38f, c.y - r * 0.4f + i * r * 0.45f), ImVec2(c.x + r * (i == 2 ? 0.05f : 0.38f), c.y - r * 0.4f + i * r * 0.45f), col, w);
            break;
        default: {                                                                // Publish: a paper plane
            const ImVec2 a(c.x - r, c.y - r * 0.05f), b(c.x + r, c.y - r), d(c.x + r * 0.15f, c.y + r), e(c.x + r * 0.05f, c.y + r * 0.1f);
            dl->AddTriangle(a, b, d, col, w);
            dl->AddLine(e, b, col, w);
            break; }
    }
}

bool nav_item(const char* id, int icon, const char* label, bool active, bool collapsed, float w, const char* badge) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float h = px(36);
    ImVec2 p = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton(id, ImVec2(w, h));
    const bool hov = ImGui::IsItemHovered();
    const ImVec2 q(p.x + w, p.y + h);
    if (active) dl->AddRectFilled(p, q, hex(kSidebarActive), px(8));
    else if (hov) dl->AddRectFilled(p, q, hex(kSidebarActive, 0.6f), px(8));
    const ImU32 col = hex(active || hov ? kText : kDim);
    tab_icon(dl, icon, ImVec2(collapsed ? p.x + w / 2 : p.x + px(22), p.y + h / 2), px(18), col);
    if (!collapsed) {
        ImFont* f = active ? fonts.semibold : fonts.body;
        ImVec2 ts = text_size(f, label);
        text_at(dl, f, ImVec2(p.x + px(42), p.y + (h - ts.y) / 2), col, label);
        if (badge && badge[0]) {
            ImVec2 bs = text_size(fonts.sm, badge);
            const float bw = std::max(px(22), bs.x + px(12)), bh = px(20);
            ImVec2 b0(q.x - px(10) - bw, p.y + (h - bh) / 2);
            dl->AddRectFilled(b0, ImVec2(b0.x + bw, b0.y + bh), hex(kMuted), bh / 2);
            text_at(dl, fonts.sm, ImVec2(b0.x + (bw - bs.x) / 2, b0.y + (bh - bs.y) / 2), hex(kDim), badge);
        }
    } else if (hov) {
        ImGui::SetTooltip("%s", label);
    }
    return pressed;
}

// The top bar's sidebar toggle: a window with a left panel.
bool icon_button(const char* id, const char* tip) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float s = px(36);
    ImVec2 p = ImGui::GetCursorScreenPos();
    const bool pressed = ImGui::InvisibleButton(id, ImVec2(s, s));
    const bool hov = ImGui::IsItemHovered();
    if (hov) { dl->AddRectFilled(p, ImVec2(p.x + s, p.y + s), hex(kMuted, 0.7f), px(8)); if (tip) ImGui::SetTooltip("%s", tip); }
    const ImU32 col = hex(hov ? kText : kDim);
    const ImVec2 c(p.x + s / 2, p.y + s / 2);
    const float r = px(8), w = px(1.6f);
    dl->AddRect(ImVec2(c.x - r - px(1), c.y - r + px(1)), ImVec2(c.x + r + px(1), c.y + r - px(1)), col, px(3), 0, w);
    dl->AddLine(ImVec2(c.x - r * 0.35f, c.y - r + px(1)), ImVec2(c.x - r * 0.35f, c.y + r - px(1)), col, w);
    return pressed;
}

static bool solid_button(const char* label, float w, float h, unsigned bg, unsigned bg_hover, unsigned fg) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 ts = text_size(fonts.semibold, label);
    if (w <= 0) w = ts.x + px(34);
    if (h <= 0) h = px(38);
    ImVec2 p = ImGui::GetCursorScreenPos();
    bool pressed = ImGui::InvisibleButton(label, ImVec2(w, h));
    const bool hov = ImGui::IsItemHovered(), act = ImGui::IsItemActive();
    const bool dis = ImGui::GetStyle().Alpha < 0.99f;
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), hex(act ? bg_hover : hov ? bg_hover : bg), px(9));
    text_at(dl, fonts.semibold, ImVec2(p.x + (w - ts.x) / 2, p.y + (h - ts.y) / 2), hex(fg), label);
    (void)dis;
    return pressed;
}
bool primary_button(const char* label, float w, float h) { return solid_button(label, w, h, kText, dark ? 0xd4d4d8 : 0x3f3f46, kBg); }
bool danger_button(const char* label, float w, float h) { return solid_button(label, w, h, 0xdc2626, 0xef4444, 0xfafafa); }

bool record_button(bool recording, float size, bool enabled) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    bool pressed = ImGui::InvisibleButton("##rec", ImVec2(size, size)) && enabled;
    const bool hov = ImGui::IsItemHovered() && enabled;
    const ImVec2 c(p.x + size / 2, p.y + size / 2);
    const float t = float(ImGui::GetTime());
    const float pulse = recording ? 0.5f + 0.5f * std::sin(t * 5.f) : 0.f;
    if (recording) dl->AddCircleFilled(c, size / 2 + px(4) * pulse, hex(kAccent, 0.10f + 0.12f * pulse), 48);
    dl->AddCircle(c, size / 2 - px(1), enabled ? hex(hov || recording ? kText : kDim, 0.9f) : hex(kLine2), 48, px(2.5f));
    const unsigned col = enabled ? kAccent : kFaint;
    if (recording) {
        const float s = size * 0.19f;
        dl->AddRectFilled(ImVec2(c.x - s, c.y - s), ImVec2(c.x + s, c.y + s), hex(col), px(5));
    } else {
        dl->AddCircleFilled(c, size * (hov ? 0.30f : 0.28f), hex(col), 40);
    }
    return pressed;
}

bool pad_button(const char* id, ImVec2 size, const char* key, const char* label, const char* mode_text, ImU32 color,
                float flash, bool active, bool empty, bool ducks) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    bool pressed = ImGui::InvisibleButton(id, size);
    const bool hov = ImGui::IsItemHovered(), down = ImGui::IsItemActive();
    ImVec2 q(p.x + size.x, p.y + size.y);
    const int cr = int(color & 255), cg = int((color >> 8) & 255), cb = int((color >> 16) & 255);
    auto tint = [&](float a) { return IM_COL32(cr, cg, cb, int(a * 255)); };
    ImU32 bg = hex(down ? kMuted : hov ? kRaised : kInset);
    dl->AddRectFilled(p, q, bg, px(12));
    if (!empty) {
        if (flash > 0.f || active) dl->AddRectFilled(p, q, tint(std::max(active ? 0.16f : 0.f, flash * 0.40f)), px(12));
        dl->AddRectFilled(ImVec2(p.x + px(1), p.y + size.y - px(5)), ImVec2(q.x - px(1), q.y - px(1)), tint(0.85f),
                          px(12), ImDrawFlags_RoundCornersBottom);
    }
    dl->AddRect(p, q, empty ? hex(kLine) : tint(active || flash > 0.1f ? 0.95f : hov ? 0.55f : 0.30f), px(12), 0, active ? px(2) : 1.f);
    // key chip
    ImVec2 ks = text_size(fonts.mono, key);
    const float kw = std::max(px(24), ks.x + px(14)), kh = px(24);
    ImVec2 k0(p.x + px(12), p.y + px(12));
    dl->AddRectFilled(k0, ImVec2(k0.x + kw, k0.y + kh), empty ? hex(kMuted) : tint(0.22f), px(7));
    text_at(dl, fonts.mono, ImVec2(k0.x + (kw - ks.x) / 2, k0.y + (kh - ks.y) / 2), empty ? hex(kDim) : tint(1.f), key);
    if (empty) {
        const char* t = "+  Add a sound";
        ImVec2 ts = text_size(fonts.body, t);
        text_at(dl, fonts.body, ImVec2(p.x + px(12), q.y - px(14) - ts.y), hex(kFaint), t);
        return pressed;
    }
    // top right: the mode as an outlined pill, and "Duck" as a filled one beside it
    auto pill = [&](float right, const char* t, bool filled) {
        const ImVec2 ts = text_size(fonts.sm, t);
        const float pw = ts.x + px(14), ph = px(20), px0 = right - pw, py0 = k0.y + (kh - ph) / 2;
        if (filled) dl->AddRectFilled(ImVec2(px0, py0), ImVec2(px0 + pw, py0 + ph), hex(kMuted), ph / 2);
        else dl->AddRect(ImVec2(px0, py0), ImVec2(px0 + pw, py0 + ph), hex(kLine2), ph / 2);
        text_at(dl, fonts.sm, ImVec2(px0 + px(7), py0 + (ph - ts.y) / 2), hex(filled ? kText : kDim), t);
        return px0;
    };
    float right = q.x - px(12);
    right = pill(right, mode_text, false);
    if (ducks) pill(right - px(6), "Duck", true);
    const std::string shown = fit_text(fonts.semibold, label, size.x - px(24));        // "name…" instead of a hard cut
    text_at(dl, fonts.semibold, ImVec2(p.x + px(12), q.y - px(14) - text_size(fonts.semibold, shown.c_str()).y), hex(kText), shown.c_str());
    return pressed;
}

// ------------------------------------------------------------------------------------------------ cards and labels
bool card_begin(const char* id, ImVec2 size, const char* title, const char* subtitle) {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, hexv(kCard));
    ImGui::PushStyleColor(ImGuiCol_Border, hexv(kLine));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(px(18), px(16)));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, px(14));
    bool open = ImGui::BeginChild(id, size, ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding,
                                  ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    if (open && title) {
        const float room = ImGui::GetContentRegionAvail().x;         // a long session name is shortened, never cut off
        ImGui::PushFont(fonts.semibold);
        ImGui::TextUnformatted(fit_text(fonts.semibold, title, room).c_str());
        ImGui::PopFont();
        if (subtitle) {
            ImGui::PushFont(fonts.sm);
            ImGui::PushStyleColor(ImGuiCol_Text, hexv(kDim));
            ImGui::TextUnformatted(fit_text(fonts.sm, subtitle, room).c_str());
            ImGui::PopStyleColor();
            ImGui::PopFont();
        }
        ImGui::Dummy(ImVec2(0, px(2)));
    }
    return open;
}

void card_end() {
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
}

void label_dim(const char* text) {
    ImGui::PushFont(fonts.sm);
    ImGui::PushStyleColor(ImGuiCol_Text, hexv(kDim));
    ImGui::TextUnformatted(text);
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

void label_value(const char* label, const char* value, ImU32 value_color) {
    // Both lines are drawn at the cursor's x, so this works in a column placed with SetCursorScreenPos (a plain second
    // Text() would start again at the window's left edge and overlap the other columns).
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 ls = text_size(fonts.sm, label);
    text_at(dl, fonts.sm, p, hex(kDim), label);
    const ImVec2 vs = text_size(fonts.semibold, value);
    text_at(dl, fonts.semibold, ImVec2(p.x, p.y + ls.y + px(4)), value_color ? value_color : hex(kText), value);
    ImGui::Dummy(ImVec2(std::max(ls.x, vs.x), ls.y + px(4) + vs.y));
}

bool slider_row(const char* label, float* v, float lo, float hi, const char* fmt, float w, const char* hint) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    char val[48]; std::snprintf(val, sizeof val, fmt, double(*v));
    text_at(dl, fonts.body, p, hex(kText), label);
    ImVec2 vs = text_size(fonts.mono, val);
    text_at(dl, fonts.mono, ImVec2(p.x + w - vs.x, p.y + px(1)), hex(kDim), val);
    const float lh = px(24);
    ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + lh));
    const float th = px(22);
    ImVec2 q = ImGui::GetCursorScreenPos();
    ImGui::PushID(label);
    ImGui::InvisibleButton("##s", ImVec2(w, th));
    ImGui::PopID();
    bool changed = false;
    if (ImGui::IsItemActive()) {
        float f = clampf((ImGui::GetIO().MousePos.x - q.x - px(8)) / (w - px(16)), 0.f, 1.f);
        float nv = lo + f * (hi - lo);
        if (nv != *v) { *v = nv; changed = true; }
    }
    const float f = clampf((*v - lo) / (hi - lo), 0.f, 1.f);
    const float cy = q.y + th / 2, x0 = q.x + px(8), x1 = q.x + w - px(8), tx = x0 + (x1 - x0) * f;
    dl->AddRectFilled(ImVec2(x0, cy - px(2)), ImVec2(x1, cy + px(2)), hex(kMuted), px(2));
    dl->AddRectFilled(ImVec2(x0, cy - px(2)), ImVec2(tx, cy + px(2)), hex(kText), px(2));
    const bool hot = ImGui::IsItemActive() || ImGui::IsItemHovered();
    dl->AddCircleFilled(ImVec2(tx, cy), hot ? px(8.5f) : px(7.5f), hex(kText), 24);
    dl->AddCircle(ImVec2(tx, cy), hot ? px(8.5f) : px(7.5f), hex(kBg, 0.5f), 24, 1.f);
    if (hint) {
        ImGui::SetCursorScreenPos(ImVec2(q.x, q.y + th + px(2)));
        label_dim(hint);
    }
    ImGui::Dummy(ImVec2(0, px(4)));
    return changed;
}

// ------------------------------------------------------------------------------------------------ mic screen: meter and curves
void level_meter(const MeterState& m, float w, bool show_scale, bool large, float target_db, bool off) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float bh = large ? px(12) : px(8), read_w = large ? px(76) : px(132), bar_w = std::max(px(40), w - read_w);
    ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 q(p.x + bar_w, p.y + bh);
    dl->AddRectFilled(p, q, hex(kMeterOff), bh / 2);
    const float f = db_to_frac(m.level);
    const unsigned col = m.level > -3.f ? kAccent : m.level > -12.f ? kWarn : kOk;
    if (!off && f > 0.f) dl->AddRectFilled(p, ImVec2(p.x + std::max(bh, bar_w * f), q.y), hex(col), bh / 2);
    const float x12 = p.x + bar_w * db_to_frac(-12.f);
    dl->AddLine(ImVec2(x12, p.y), ImVec2(x12, q.y), hex(kText, 0.25f), 1.f);
    if (!off && m.peak > -59.f) { const float xp = p.x + bar_w * db_to_frac(m.peak); dl->AddLine(ImVec2(xp, p.y - px(1)), ImVec2(xp, q.y + px(1)), hex(kText), px(2)); }
    if (target_db > -999.f) {                                                          // a marked level, e.g. the -16 LUFS target
        const float xt = p.x + bar_w * db_to_frac(target_db);
        dl->AddLine(ImVec2(xt, p.y - px(3)), ImVec2(xt, q.y + px(3)), hex(0x38bdf8), px(2));
    }
    ImFont* rf = large ? fonts.mono_lg : fonts.mono;
    char lv[24], pk[24];
    if (off) std::snprintf(lv, sizeof lv, "--"); else std::snprintf(lv, sizeof lv, "%.1f", double(std::max(-60.f, m.level)));
    ImVec2 ls = text_size(rf, lv);
    const float lx = large ? p.x + w - ls.x : p.x + bar_w + px(14);                  // large: right-aligned; small: just after the bar
    text_at(dl, rf, ImVec2(lx, p.y + bh / 2 - ls.y / 2), off ? hex(kFaint) : hex(kText), lv);
    if (!large) {                                                                      // the small meter also prints the held peak
        std::snprintf(pk, sizeof pk, "%.1f", double(std::max(-60.f, m.peak)));
        ImVec2 ps = text_size(fonts.mono, pk);
        text_at(dl, fonts.mono, ImVec2(p.x + w - ps.x, p.y + bh / 2 - ps.y / 2), hex(kFaint), pk);
    }
    if (show_scale) {
        static const float marks[] = {-60.f, -40.f, -20.f, -12.f, 0.f};
        for (float mk : marks) {
            char t[8]; std::snprintf(t, sizeof t, "%.0f", double(mk));
            ImVec2 ts = text_size(fonts.sm, t);
            const float x = std::min(p.x + bar_w * db_to_frac(mk), p.x + bar_w - ts.x);
            text_at(dl, fonts.sm, ImVec2(std::max(p.x, x - (mk == 0.f ? 0.f : ts.x / 2)), q.y + px(4)), hex(kFaint), t);
        }
    }
    ImGui::Dummy(ImVec2(w, bh + (show_scale ? px(24) : px(8))));
}

// A horizontal fader, -60..+12 dB, with a notch at unity. Double-click resets to 0 dB, the wheel nudges it.
bool hfader(const char* id, float* db, float w) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float h = px(22);
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton(id, ImVec2(w, h));
    bool changed = false;
    const float x0 = p.x + px(8), x1 = p.x + w - px(8);
    if (ImGui::IsItemActive()) {
        float v = -60.f + clampf((ImGui::GetIO().MousePos.x - x0) / (x1 - x0), 0.f, 1.f) * 72.f;
        if (std::fabs(v) < 1.4f) v = 0.f;                                              // detent at unity
        if (v != *db) { *db = v; changed = true; }
    }
    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) { *db = 0.f; changed = true; }
    if (ImGui::IsItemHovered()) {
        const float wheel = ImGui::GetIO().MouseWheel;
        if (wheel != 0) { *db = clampf(*db + wheel, -60.f, 12.f); changed = true; }
    }
    const float cy = p.y + h / 2, frac = (clampf(*db, -60.f, 12.f) + 60.f) / 72.f, tx = x0 + (x1 - x0) * frac;
    dl->AddRectFilled(ImVec2(x0, cy - px(2)), ImVec2(x1, cy + px(2)), hex(kMuted), px(2));
    dl->AddRectFilled(ImVec2(x0, cy - px(2)), ImVec2(tx, cy + px(2)), hex(kText), px(2));
    const float xu = x0 + (x1 - x0) * (60.f / 72.f);
    dl->AddLine(ImVec2(xu, cy - px(8)), ImVec2(xu, cy - px(5)), hex(kFaint), 1.5f);
    const bool hot = ImGui::IsItemActive() || ImGui::IsItemHovered();
    dl->AddCircleFilled(ImVec2(tx, cy), hot ? px(8.5f) : px(7.5f), hex(0xffffff), 24);
    dl->AddCircle(ImVec2(tx, cy), hot ? px(8.5f) : px(7.5f), hex(kText, 0.5f), 24, 1.f);
    return changed;
}

// A row of joined buttons where one is selected (LUFS | dBFS, system | light | dark). `draw_item` paints the content of each.
bool segmented(const char* id, int n, int* sel, float item_w, float h,
               const std::function<void(ImDrawList*, int, ImVec2, ImVec2, ImU32)>& draw_item) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float total = item_w * float(n);
    dl->AddRect(p, ImVec2(p.x + total, p.y + h), hex(kLine2), px(8));
    bool changed = false;
    ImGui::PushID(id);
    for (int i = 0; i < n; i++) {
        ImGui::SetCursorScreenPos(ImVec2(p.x + item_w * float(i), p.y));
        if (ImGui::InvisibleButton(std::to_string(i).c_str(), ImVec2(item_w, h)) && *sel != i) { *sel = i; changed = true; }
        const bool hov = ImGui::IsItemHovered(), on = *sel == i;
        const ImVec2 a(p.x + item_w * float(i) + px(2), p.y + px(2)), b(p.x + item_w * float(i + 1) - px(2), p.y + h - px(2));
        if (on) dl->AddRectFilled(a, b, hex(kMuted), px(6));
        else if (hov) dl->AddRectFilled(a, b, hex(kMuted, 0.5f), px(6));
        draw_item(dl, i, ImVec2((a.x + b.x) / 2, (a.y + b.y) / 2), ImVec2(b.x - a.x, b.y - a.y), hex(on || hov ? kText : kDim));
    }
    ImGui::PopID();
    ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + h));
    ImGui::Dummy(ImVec2(total, 0));
    return changed;
}

// A small rounded label with a dot (Ready, PodMic USB). `p` is its top-left, or its top-right when `align_right`. Returns its width.
float badge(ImVec2 p, const char* text, ImU32 dot, ImU32 fg, ImU32 bg, ImU32 line, bool align_right) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 ts = text_size(fonts.sm, text);
    const float w = ts.x + px(30), h = px(24);
    const float x = align_right ? p.x - w : p.x;
    dl->AddRectFilled(ImVec2(x, p.y), ImVec2(x + w, p.y + h), bg, h / 2);
    dl->AddRect(ImVec2(x, p.y), ImVec2(x + w, p.y + h), line, h / 2);
    dl->AddCircleFilled(ImVec2(x + px(12), p.y + h / 2), px(3.5f), dot, 14);
    text_at(dl, fonts.sm, ImVec2(x + px(22), p.y + (h - ts.y) / 2), fg, text);
    return w;
}

// A keyboard key cap ("Ctrl", "R"). `p` is its top-left. Returns its width.
float kbd(ImVec2 p, const char* text) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 ts = text_size(fonts.sm, text);
    const float w = ts.x + px(14), h = px(22);
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), hex(kMuted), px(5));
    text_at(dl, fonts.sm, ImVec2(p.x + (w - ts.x) / 2, p.y + (h - ts.y) / 2), hex(kDim), text);
    return w;
}

// System (a monitor), light (a sun) and dark (a moon). `r` is about half the glyph's size.
void theme_icon(ImDrawList* dl, int kind, ImVec2 c, float r, ImU32 col) {
    const float w = px(1.6f);
    if (kind == 0) {
        dl->AddRect(ImVec2(c.x - r * 1.15f, c.y - r * 0.85f), ImVec2(c.x + r * 1.15f, c.y + r * 0.45f), col, px(2), 0, w);
        dl->AddLine(ImVec2(c.x, c.y + r * 0.45f), ImVec2(c.x, c.y + r * 0.95f), col, w);
        dl->AddLine(ImVec2(c.x - r * 0.55f, c.y + r * 0.95f), ImVec2(c.x + r * 0.55f, c.y + r * 0.95f), col, w);
    } else if (kind == 1) {
        dl->AddCircle(c, r * 0.5f, col, 20, w);
        for (int i = 0; i < 8; i++) {
            const float a = float(i) * 0.785398f, ca = std::cos(a), sa = std::sin(a);
            dl->AddLine(ImVec2(c.x + ca * r * 0.8f, c.y + sa * r * 0.8f), ImVec2(c.x + ca * r * 1.1f, c.y + sa * r * 1.1f), col, w);
        }
    } else {
        dl->PathArcTo(c, r * 0.95f, 0.9f, 5.4f, 24);
        dl->PathArcTo(ImVec2(c.x + r * 0.45f, c.y - r * 0.2f), r * 0.75f, 5.0f, 1.1f, 20);
        dl->PathStroke(col, ImDrawFlags_Closed, w);
    }
}

namespace {
// Frame and grid for a curve plot. Returns the plot rectangle inside `size` (room is left for the axis labels).
struct Plot { ImVec2 a, b; };
Plot plot_frame(ImDrawList* dl, ImVec2 p, ImVec2 size) {
    const float left = px(34), bottom = px(24), top = px(8), right = px(10);
    Plot r{ImVec2(p.x + left, p.y + top), ImVec2(p.x + size.x - right, p.y + size.y - bottom)};
    dl->AddRectFilled(p, ImVec2(p.x + size.x, p.y + size.y), hex(kInset), px(10));
    dl->AddRect(p, ImVec2(p.x + size.x, p.y + size.y), hex(kLine), px(10));
    return r;
}
}  // namespace

void tone_curve(ImVec2 size, const std::vector<float>& gains_db, float bottom_hz, float exciter_hz) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::Dummy(size);
    const Plot r = plot_frame(dl, p, size);
    const float W = r.b.x - r.a.x, H = r.b.y - r.a.y;
    const float f_lo = 20.f, f_hi = 20000.f, range = 12.f;
    auto fx = [&](float f) { return r.a.x + W * std::log10(f / f_lo) / std::log10(f_hi / f_lo); };
    auto gy = [&](float db) { return r.a.y + H / 2 - db * (H / 2 / range); };
    static const float ticks[] = {50.f, 100.f, 200.f, 500.f, 1000.f, 2000.f, 5000.f, 10000.f};
    for (float f : ticks) {
        dl->AddLine(ImVec2(fx(f), r.a.y), ImVec2(fx(f), r.b.y), hex(kLine));
        char t[8]; if (f >= 1000.f) std::snprintf(t, sizeof t, "%.0fk", double(f / 1000.f)); else std::snprintf(t, sizeof t, "%.0f", double(f));
        ImVec2 ts = text_size(fonts.sm, t);
        text_at(dl, fonts.sm, ImVec2(fx(f) - ts.x / 2, r.b.y + px(4)), hex(kFaint), t);
    }
    for (int g = -12; g <= 12; g += 6) {
        dl->AddLine(ImVec2(r.a.x, gy(float(g))), ImVec2(r.b.x, gy(float(g))), g == 0 ? hex(kLine2) : hex(kLine));
        char t[8]; std::snprintf(t, sizeof t, g > 0 ? "+%d" : "%d", g);
        ImVec2 ts = text_size(fonts.sm, t);
        text_at(dl, fonts.sm, ImVec2(r.a.x - px(6) - ts.x, gy(float(g)) - ts.y / 2), hex(kFaint), t);
    }
    if (bottom_hz > 0.f) dl->AddLine(ImVec2(fx(bottom_hz), r.a.y), ImVec2(fx(bottom_hz), r.b.y), hex(accent(0xff7ad9), 0.5f), 1.f);
    if (exciter_hz > 0.f) dl->AddLine(ImVec2(fx(exciter_hz), r.a.y), ImVec2(fx(exciter_hz), r.b.y), hex(accent(0xb48bff), 0.5f), 1.f);
    const size_t n = gains_db.size();
    if (n < 2) return;
    std::vector<ImVec2> pts(n);
    for (size_t i = 0; i < n; i++) {                                                  // samples are spaced evenly on the log axis
        const float f = f_lo * std::pow(f_hi / f_lo, float(i) / float(n - 1));
        pts[i] = ImVec2(fx(f), gy(std::max(-range, std::min(range, gains_db[i]))));
    }
    dl->AddPolyline(pts.data(), int(n), hex(kText), ImDrawFlags_None, px(2.2f));
}

void transfer_curve(ImVec2 size, unsigned color, const std::vector<float>& out_db, float threshold_db) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::Dummy(size);
    const Plot r = plot_frame(dl, p, size);
    const float W = r.b.x - r.a.x, H = r.b.y - r.a.y, lo = -60.f;
    auto x = [&](float db) { return r.a.x + W * (db - lo) / -lo; };
    auto y = [&](float db) { return r.b.y - H * (std::max(lo, std::min(0.f, db)) - lo) / -lo; };
    for (int g = -48; g <= -12; g += 12) {
        dl->AddLine(ImVec2(x(float(g)), r.a.y), ImVec2(x(float(g)), r.b.y), hex(kLine));
        dl->AddLine(ImVec2(r.a.x, y(float(g))), ImVec2(r.b.x, y(float(g))), hex(kLine));
        char t[8]; std::snprintf(t, sizeof t, "%d", g);
        ImVec2 ts = text_size(fonts.sm, t);
        text_at(dl, fonts.sm, ImVec2(r.a.x - px(6) - ts.x, y(float(g)) - ts.y / 2), hex(kFaint), t);
    }
    dl->AddLine(ImVec2(r.a.x, r.b.y), ImVec2(r.b.x, r.a.y), hex(kFaint, 0.5f), 1.f);          // straight through: no processing
    dl->AddLine(ImVec2(x(threshold_db), r.a.y), ImVec2(x(threshold_db), r.b.y), hex(color, 0.55f), 1.f);
    const char* lbl = "Input (dB)";
    ImVec2 ls = text_size(fonts.sm, lbl);
    text_at(dl, fonts.sm, ImVec2((r.a.x + r.b.x - ls.x) / 2, r.b.y + px(5)), hex(kFaint), lbl);
    const size_t n = out_db.size();                                                      // samples run from -60 to 0 dB in
    if (n < 2) return;
    std::vector<ImVec2> pts(n);
    for (size_t i = 0; i < n; i++) pts[i] = ImVec2(x(lo + -lo * float(i) / float(n - 1)), y(out_db[i]));
    dl->AddPolyline(pts.data(), int(n), hex(color), ImDrawFlags_None, px(2.2f));
    dl->AddRect(r.a, r.b, hex(kLine2));
}

// A bordered row: a label, an optional dimmer line under it, and a switch at the right (the mockup's setting row).
bool setting_toggle(const char* id, const char* label, const char* sub, bool* v, float w, bool enabled) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float h = sub && sub[0] ? px(54) : px(42);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    dl->AddRect(p, ImVec2(p.x + w, p.y + h), hex(kLine), px(10));
    const ImVec2 ls = text_size(fonts.body, label);
    if (sub && sub[0]) {
        const ImVec2 ss = text_size(fonts.sm, sub);
        text_at(dl, fonts.body, ImVec2(p.x + px(14), p.y + h / 2 - ls.y + px(1)), hex(kText), label);
        text_at(dl, fonts.sm, ImVec2(p.x + px(14), p.y + h / 2 + px(2)), hex(kDim), fit_text(fonts.sm, sub, w - px(14) - px(70)).c_str());
        (void)ss;
    } else {
        text_at(dl, fonts.body, ImVec2(p.x + px(14), p.y + (h - ls.y) / 2), hex(kText), label);
    }
    ImGui::SetCursorScreenPos(ImVec2(p.x + w - px(14) - px(38), p.y + (h - px(22)) / 2));
    if (!enabled) ImGui::BeginDisabled();
    const bool pressed = toggle(id, v);
    if (!enabled) ImGui::EndDisabled();
    ImGui::SetCursorScreenPos(ImVec2(p.x, p.y + h + px(10)));
    ImGui::Dummy(ImVec2(w, 0));
    return pressed;
}

// The app's mark in the sidebar: a dark rounded tile with a thin light border and a white microphone, as in the mockup. `p` is the top-left.
void brand_mark(ImVec2 p, float size) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + size, p.y + size), hex(0x09090b), px(10));
    dl->AddRect(p, ImVec2(p.x + size, p.y + size), hex(0xffffff, 0.15f), px(10));
    tab_icon(dl, 1, ImVec2(p.x + size / 2, p.y + size / 2), size * 0.5f, hex(0xfafafa));
}

}  // namespace ui
