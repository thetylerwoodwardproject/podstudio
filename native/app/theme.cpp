#include "theme.h"

#include <cstdio>
#include <cstdlib>

#include "fonts/cousine.inc"
#include "fonts/inter_regular.inc"
#include "fonts/inter_semibold.inc"

namespace theme {

Fonts fonts;
float scale = 1.0f;
bool dark = true;

unsigned kBg, kRaised, kMuted, kLine, kLine2, kText, kDim, kFaint, kAccent, kOk, kWarn;
unsigned kSidebar, kSidebarActive, kCard, kInset, kMeterOff, kPopup;
unsigned kOkBg, kOkLine, kOkText, kWarnBg, kWarnLine, kWarnText, kErrText;
unsigned kInfoBg, kInfoBgHover, kInfoLine, kInfoText, kInfoAccent, kInfoPillText;

namespace {
struct Palette {
    unsigned bg, raised, muted, line, line2, text, dim, faint, accent, ok, warn;
    unsigned sidebar, sidebar_active, card, inset, meter_off, popup;
    unsigned ok_bg, ok_line, ok_text, warn_bg, warn_line, warn_text, err_text;
    unsigned info_bg, info_bg_hover, info_line, info_text, info_accent, info_pill_text;
    unsigned frame_hover, header_hover, grab_active;          // ImGui-only shades
};
const Palette kDark = {
    0x09090b, 0x18181b, 0x27272a, 0x27272a, 0x3f3f46, 0xfafafa, 0xa1a1aa, 0x71717a, 0xef4444, 0x22c55e, 0xf59e0b,
    0x111113, 0x27272a, 0x0c0c0e, 0x0f0f12, 0x1d1d21, 0x111113,
    0x0f2a1a, 0x14532d, 0x86efac, 0x2a1f0a, 0x713f12, 0xfcd34d, 0xfca5a5,
    0x172554, 0x1e3a8a, 0x1e3a8a, 0xbfdbfe, 0x3b82f6, 0x93c5fd,
    0x1f1f23, 0x303034, 0xd4d4d8};
const Palette kLight = {
    0xffffff, 0xf4f4f5, 0xe4e4e7, 0xe4e4e7, 0xd4d4d8, 0x09090b, 0x52525b, 0x71717a, 0xdc2626, 0x16a34a, 0xd97706,
    0xfafafa, 0xe4e4e7, 0xfafafa, 0xf4f4f5, 0xe4e4e7, 0xffffff,
    0xdcfce7, 0x86efac, 0x166534, 0xfef3c7, 0xfcd34d, 0x92400e, 0xb91c1c,
    0xdbeafe, 0xbfdbfe, 0x93c5fd, 0x1e40af, 0x2563eb, 0x1d4ed8,
    0xeeeef0, 0xd4d4d8, 0x3f3f46};
}  // namespace

void apply(bool use_dark) {
    dark = use_dark;
    const Palette& p = use_dark ? kDark : kLight;
    kBg = p.bg; kRaised = p.raised; kMuted = p.muted; kLine = p.line; kLine2 = p.line2;
    kText = p.text; kDim = p.dim; kFaint = p.faint; kAccent = p.accent; kOk = p.ok; kWarn = p.warn;
    kSidebar = p.sidebar; kSidebarActive = p.sidebar_active; kCard = p.card; kInset = p.inset; kMeterOff = p.meter_off; kPopup = p.popup;
    kOkBg = p.ok_bg; kOkLine = p.ok_line; kOkText = p.ok_text; kWarnBg = p.warn_bg; kWarnLine = p.warn_line; kWarnText = p.warn_text; kErrText = p.err_text;
    kInfoBg = p.info_bg; kInfoBgHover = p.info_bg_hover; kInfoLine = p.info_line; kInfoText = p.info_text;
    kInfoAccent = p.info_accent; kInfoPillText = p.info_pill_text;

    ImVec4* c = ImGui::GetStyle().Colors;
    c[ImGuiCol_Text] = hexv(kText);                 c[ImGuiCol_TextDisabled] = hexv(kFaint);
    c[ImGuiCol_WindowBg] = hexv(kBg);               c[ImGuiCol_ChildBg] = hexv(0, 0);
    c[ImGuiCol_PopupBg] = hexv(kPopup);             c[ImGuiCol_Border] = hexv(kLine);
    c[ImGuiCol_BorderShadow] = hexv(0, 0);
    c[ImGuiCol_FrameBg] = hexv(kRaised);            c[ImGuiCol_FrameBgHovered] = hexv(p.frame_hover);
    c[ImGuiCol_FrameBgActive] = hexv(kMuted);
    c[ImGuiCol_Button] = hexv(kRaised);             c[ImGuiCol_ButtonHovered] = hexv(kMuted);
    c[ImGuiCol_ButtonActive] = hexv(kLine2);
    c[ImGuiCol_Header] = hexv(kMuted);              c[ImGuiCol_HeaderHovered] = hexv(p.header_hover);
    c[ImGuiCol_HeaderActive] = hexv(kLine2);
    c[ImGuiCol_SliderGrab] = hexv(kText);           c[ImGuiCol_SliderGrabActive] = hexv(p.grab_active);
    c[ImGuiCol_CheckMark] = hexv(kText);
    c[ImGuiCol_ScrollbarBg] = hexv(0, 0);           c[ImGuiCol_ScrollbarGrab] = hexv(kLine2);
    c[ImGuiCol_ScrollbarGrabHovered] = hexv(kFaint); c[ImGuiCol_ScrollbarGrabActive] = hexv(kDim);
    c[ImGuiCol_Separator] = hexv(kLine);
    c[ImGuiCol_TextSelectedBg] = hexv(0x3b82f6, 0.45f);
    c[ImGuiCol_NavHighlight] = hexv(0, 0);
    c[ImGuiCol_ModalWindowDimBg] = hexv(0, use_dark ? 0.6f : 0.35f);
}

ImU32 parse_color(const char* css, ImU32 fallback) {
    unsigned r, g, b;
    if (css && css[0] == '#' && std::sscanf(css + 1, "%2x%2x%2x", &r, &g, &b) == 3) return IM_COL32(r, g, b, 255);
    return fallback;
}

void setup(float s, float raster) {
    scale = s;
    if (raster <= 0.f) raster = s;
    ImGuiIO& io = ImGui::GetIO();
    io.Fonts->Clear();
    static const ImWchar ranges[] = {0x0020, 0x00FF, 0x2010, 0x2027, 0x2190, 0x2193, 0x2212, 0x2212, 0x2022, 0x2022, 0};
    ImFontConfig cfg;
    cfg.OversampleH = 2; cfg.OversampleV = 2;
    cfg.PixelSnapH = false;
    auto add = [&](const char* b85, float size) {
        return io.Fonts->AddFontFromMemoryCompressedBase85TTF(b85, size * raster, &cfg, ranges);
    };
    fonts.body = add(inter_regular_compressed_data_base85, 15.0f);
    fonts.sm = add(inter_regular_compressed_data_base85, 12.5f);
    fonts.semibold = add(inter_semibold_compressed_data_base85, 15.0f);
    fonts.title = add(inter_semibold_compressed_data_base85, 22.0f);
    fonts.mono = add(cousine_compressed_data_base85, 14.0f);
    fonts.mono_lg = add(cousine_compressed_data_base85, 20.0f);
    fonts.mono_big = add(cousine_compressed_data_base85, 46.0f);
    io.FontDefault = fonts.body;
    io.FontGlobalScale = s / raster;                    // 1 when they match; below 1 when the fonts were drawn finer than they are shown

    ImGuiStyle& st = ImGui::GetStyle();
    st = ImGuiStyle();
    st.WindowRounding = 0; st.FrameRounding = 8 * s; st.ChildRounding = 12 * s; st.PopupRounding = 10 * s;
    st.GrabRounding = 8 * s; st.ScrollbarRounding = 8 * s; st.TabRounding = 8 * s;
    st.WindowBorderSize = 0; st.ChildBorderSize = 1; st.FrameBorderSize = 1; st.PopupBorderSize = 1;
    st.WindowPadding = ImVec2(0, 0); st.FramePadding = ImVec2(12 * s, 7 * s);
    st.ItemSpacing = ImVec2(10 * s, 10 * s); st.ItemInnerSpacing = ImVec2(8 * s, 6 * s);
    st.ScrollbarSize = 10 * s; st.GrabMinSize = 14 * s;
    st.SeparatorTextBorderSize = 1;

    apply(dark);                                         // the style was just reset: put the colours back
}

}  // namespace theme
