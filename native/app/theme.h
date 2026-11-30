// Visual design: the zinc/shadcn palette (dark and light) from the mockup, drawn with Dear ImGui.
#pragma once
#include <imgui.h>

namespace theme {

inline ImU32 hex(unsigned rgb, float alpha = 1.0f) {
    return IM_COL32((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255, int(alpha * 255));
}
inline ImVec4 hexv(unsigned rgb, float alpha = 1.0f) { return ImGui::ColorConvertU32ToFloat4(hex(rgb, alpha)); }
ImU32 parse_color(const char* css, ImU32 fallback);          // "#rrggbb"

// Colour tokens. These are plain variables, not constants, so the theme can switch between dark and light at run time:
// apply(true/false) overwrites them. Dark values are the zinc/shadcn dark set, light values are the zinc light set.
extern unsigned kBg, kRaised, kMuted, kLine, kLine2;                // page, buttons and fields, hover, hairlines, stronger hairlines
extern unsigned kText, kDim, kFaint;                                 // primary, secondary and tertiary text
extern unsigned kAccent, kOk, kWarn;                                 // record red, connected green, caution amber
extern unsigned kSidebar, kSidebarActive;                            // sidebar surface and its selected row
extern unsigned kCard, kInset, kMeterOff, kPopup;                    // card surface, recessed panels (waveform, console), unlit meter segments, popups
extern unsigned kOkBg, kOkLine, kOkText;                             // "connected" pill
extern unsigned kWarnBg, kWarnLine, kWarnText;                       // "not connected" pill and warnings
extern unsigned kErrText;                                            // error messages
extern unsigned kInfoBg, kInfoBgHover, kInfoLine, kInfoText, kInfoAccent, kInfoPillText;   // update banner and update pill

extern bool dark;                                                    // which set is active
// Pastel accents (pad pink, mic cyan, ...) are picked for a dark surface. On the light theme they wash out, so darken them.
inline unsigned accent(unsigned rgb) {
    if (dark) return rgb;
    auto k = [](unsigned c) { return unsigned(float(c) * 0.72f); };
    return (k((rgb >> 16) & 255) << 16) | (k((rgb >> 8) & 255) << 8) | k(rgb & 255);
}
void apply(bool use_dark);                                           // switches the tokens and rebuilds the ImGui colours

struct Fonts {
    ImFont* body = nullptr;       // 15 px
    ImFont* sm = nullptr;         // 12.5 px
    ImFont* semibold = nullptr;   // 15 px
    ImFont* title = nullptr;      // 22 px semibold
    ImFont* mono = nullptr;       // 14 px, tabular digits
    ImFont* mono_lg = nullptr;    // 20 px, the large meter readout
    ImFont* mono_big = nullptr;   // 46 px
};
extern Fonts fonts;

// Loads fonts for the given UI scale (DPI) and applies the style. Call once before the first frame, and again
// (after clearing the atlas) if the scale changes.
// `ui_scale` is what px() multiplies by. `raster_scale` is how finely the fonts are drawn: it defaults to `ui_scale` (Windows, where
// the window is measured in physical pixels). On a Mac the window is measured in points, so ui_scale is 1 and raster_scale is the
// screen's backing scale (2 on a retina display): the fonts are drawn at twice the size and shown at half, which keeps text sharp.
void setup(float ui_scale, float raster_scale = 0.f);
extern float scale;
inline float px(float v) { return v * scale; }

}  // namespace theme
