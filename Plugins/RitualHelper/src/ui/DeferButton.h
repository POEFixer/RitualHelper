// Ritual Helper - the look of the in-game DEFER button, of the progress shown in its place and of
// the notices under it: a bevelled bronze frame around dark leather, an hourglass on its own tile
// like the game's hourglass button beside it, the number of rewards on a gold badge and the hotkey
// on a key cap. Drawing only: where it stands and what a click does is Overlay.cpp's.
// Copyright (C) Omer Faruk ARPA and POEFixer contributors. Licensed under GPL-3.0 (see LICENSE).
#pragma once

#include "../../../../POEFixer/plugin_sdk/PluginUi.h"   // imgui.h and imgui_internal.h

#include <algorithm>
#include <cfloat>
#include <cmath>

namespace RitualHelper::ButtonArt {

struct Metrics {
    float text = 16.f;     // font size of the label
    float minor = 13.f;    // of the number and of the key
    float height = 34.f;
    float frame = 2.f;     // thickness of the bronze frame
    float rounding = 6.f;
    float pad = 11.f;      // from the tile to the label, and at the right end
    float gap = 8.f;       // between the label, the badge and the key cap
};

// The button follows the program's font scale and grows with the game window (cellSize: a cell of
// the reward grid), so it keeps its size beside the game's own hourglass at every resolution.
// `shrink` < 1 fits a long label into the room it has.
inline Metrics MakeMetrics(float fontSize, float cellSize, float shrink = 1.f) {
    Metrics m;
    const float s = std::max(8.f, std::max(fontSize, cellSize * 0.28f) * shrink);
    m.text = std::round(s);
    m.minor = std::round(s * 0.86f);
    m.height = std::round(s * 2.1f);
    m.frame = std::max(2.f, std::round(s * 0.14f));
    m.rounding = std::round(s * 0.38f);
    m.pad = std::round(s * 0.65f);
    m.gap = std::round(s * 0.5f);
    return m;
}

struct Palette {
    ImU32 frameTop, frameBottom;   // the frame, lit from above
    ImU32 bodyTop, bodyBottom;
    ImU32 tileTop, tileBottom;     // under the icon
    ImU32 text, icon;
    ImU32 badge, badgeText;
    ImU32 glow;                    // around a hovered button
};

inline constexpr Palette kGold{
    IM_COL32(232, 194, 118, 255), IM_COL32(126, 90, 42, 255),
    IM_COL32(50, 37, 22, 246),    IM_COL32(20, 14, 9, 246),
    IM_COL32(122, 88, 38, 255),   IM_COL32(58, 38, 15, 255),
    IM_COL32(246, 228, 184, 255), IM_COL32(255, 234, 178, 255),
    IM_COL32(222, 178, 92, 255),  IM_COL32(34, 22, 8, 255),
    IM_COL32(255, 200, 104, 255)};
// Dry run clicks nothing: steel instead of gold, so it is never taken for the real button.
inline constexpr Palette kSteel{
    IM_COL32(172, 198, 220, 255), IM_COL32(74, 94, 114, 255),
    IM_COL32(33, 41, 50, 246),    IM_COL32(13, 17, 22, 246),
    IM_COL32(78, 100, 122, 255),  IM_COL32(32, 43, 55, 255),
    IM_COL32(222, 234, 244, 255), IM_COL32(226, 240, 252, 255),
    IM_COL32(158, 188, 214, 255), IM_COL32(14, 22, 31, 255),
    IM_COL32(150, 200, 240, 255)};

struct Look {
    const char* icon = "";
    const char* label = "";
    const char* count = nullptr;   // on the badge
    const char* key = nullptr;     // on the key cap
    float progress = -1.f;         // 0..1: a run in progress fills the body
    bool dryRun = false;
    bool hovered = false;
    bool held = false;
};

inline ImVec2 TextSize(float px, const char* text) {
    if (!text || !*text) return ImVec2(0.f, 0.f);
    return ImGui::GetFont()->CalcTextSizeA(px, FLT_MAX, 0.f, text);
}

inline ImU32 Fade(ImU32 c, float alpha) {
    const float a = static_cast<float>((c >> IM_COL32_A_SHIFT) & 0xFF) * std::clamp(alpha, 0.f, 1.f);
    return (c & ~IM_COL32_A_MASK) | (static_cast<ImU32>(a + 0.5f) << IM_COL32_A_SHIFT);
}

inline ImU32 Mix(ImU32 a, ImU32 b, float t) {
    return ImGui::ColorConvertFloat4ToU32(
        ImLerp(ImGui::ColorConvertU32ToFloat4(a), ImGui::ColorConvertU32ToFloat4(b), std::clamp(t, 0.f, 1.f)));
}

// A rounded rectangle filled from `top` to `bottom`.
inline void FillGradient(ImDrawList* dl, ImVec2 p0, ImVec2 p1, ImU32 top, ImU32 bottom, float rounding,
                         ImDrawFlags corners = ImDrawFlags_RoundCornersAll) {
    if (p1.x - p0.x < 1.f || p1.y - p0.y < 1.f) return;
    const int first = dl->VtxBuffer.Size;
    dl->AddRectFilled(p0, p1, IM_COL32_WHITE, std::max(0.f, rounding), corners);
    // The antialiased rim keeps its own (faded) alpha, scaled by the colour's.
    const ImVec4 a = ImGui::ColorConvertU32ToFloat4(top), b = ImGui::ColorConvertU32ToFloat4(bottom);
    const float h = p1.y - p0.y;
    for (int i = first; i < dl->VtxBuffer.Size; ++i) {
        ImDrawVert& v = dl->VtxBuffer[i];
        ImVec4 c = ImLerp(a, b, std::clamp((v.pos.y - p0.y) / h, 0.f, 1.f));
        c.w *= static_cast<float>((v.col >> IM_COL32_A_SHIFT) & 0xFF) / 255.f;
        v.col = ImGui::ColorConvertFloat4ToU32(c);
    }
}

inline ImVec2 Inset(ImVec2 p, float by) { return ImVec2(p.x + by, p.y + by); }

// Shadow, frame and body, the same for the button, the progress and the notices.
inline void DrawPlate(ImDrawList* dl, ImVec2 p0, ImVec2 p1, const Palette& c, float frame, float rounding,
                      bool hovered, bool held) {
    // A soft shadow lifts the plate off the game's own art.
    for (int i = 3; i >= 1; --i) {
        const float d = static_cast<float>(i);
        dl->AddRectFilled(ImVec2(p0.x - d, p0.y - d + 1.f), ImVec2(p1.x + d, p1.y + d + 1.f), IM_COL32(0, 0, 0, 46),
                          rounding + d);
    }
    if (hovered && !held) {
        for (int i = 4; i >= 1; --i) {
            const float d = static_cast<float>(i);
            dl->AddRectFilled(ImVec2(p0.x - d, p0.y - d), ImVec2(p1.x + d, p1.y + d), Fade(c.glow, 0.11f), rounding + d);
        }
    }
    dl->AddRectFilled(ImVec2(p0.x - 1.f, p0.y - 1.f), ImVec2(p1.x + 1.f, p1.y + 1.f), IM_COL32(8, 5, 3, 235), rounding + 1.f);
    const float lift = hovered && !held ? 0.28f : 0.f;
    const ImU32 white = IM_COL32(255, 246, 222, 255);
    // Pressed, the light turns round: the frame sinks in.
    FillGradient(dl, p0, p1, held ? c.frameBottom : Mix(c.frameTop, white, lift),
                 held ? Mix(c.frameBottom, c.frameTop, 0.6f) : Mix(c.frameBottom, c.frameTop, lift), rounding);
    // The dark groove between the frame and the body, then the body.
    dl->AddRectFilled(Inset(p0, frame), Inset(p1, -frame), IM_COL32(8, 5, 3, 255), rounding - frame);
    const ImVec2 b0 = Inset(p0, frame + 1.f), b1 = Inset(p1, -frame - 1.f);
    const float br = rounding - frame - 1.f;
    const ImU32 top = held ? c.bodyBottom : Mix(c.bodyTop, c.tileTop, lift);
    const ImU32 bottom = held ? Mix(c.bodyBottom, c.bodyTop, 0.35f) : Mix(c.bodyBottom, c.tileBottom, lift);
    FillGradient(dl, b0, b1, top, bottom, br);
    if (!held && b1.x - b0.x > 2.f * std::max(1.f, br))   // light along the upper edge
        dl->AddRectFilled(ImVec2(b0.x + std::max(1.f, br), b0.y), ImVec2(b1.x - std::max(1.f, br), b0.y + 1.f),
                          Fade(c.frameTop, 0.32f));
}

// Text centred on the line by its capital letters, which every label starts with.
inline void DrawCentred(ImDrawList* dl, float px, float x, float centreY, ImU32 col, const char* text) {
    PluginUi::TextOutlined(dl, nullptr, px, ImVec2(x, centreY - TextSize(px, text).y * 0.5f), col, text);
}

inline float BadgeWidth(const Metrics& m, const char* text) {
    return std::max(std::round(m.minor * 1.45f), std::ceil(TextSize(m.minor, text).x + m.minor * 0.8f));
}

inline ImVec2 Measure(const Metrics& m, const Look& k) {
    float w = m.height + m.pad + std::ceil(TextSize(m.text, k.label).x) + m.pad + m.frame;
    if (k.count && *k.count) w += m.gap + BadgeWidth(m, k.count);
    if (k.key && *k.key) w += m.gap + BadgeWidth(m, k.key);
    return ImVec2(w, m.height);
}

// The button (progress < 0) or a run's progress, `size` px large with its corner at `pos`.
inline void Draw(ImDrawList* dl, ImVec2 pos, ImVec2 size, const Metrics& m, const Look& k) {
    const Palette& c = k.dryRun ? kSteel : kGold;
    const ImVec2 p0 = pos, p1(pos.x + size.x, pos.y + size.y);
    DrawPlate(dl, p0, p1, c, m.frame, m.rounding, k.hovered, k.held);

    const float in = m.frame + 1.f;
    const ImVec2 b0 = Inset(p0, in), b1 = Inset(p1, -in);
    const float br = std::max(0.f, m.rounding - in);
    const float tileX = p0.x + size.y - m.frame;   // the tile is as wide as the plate is high

    if (k.progress >= 0.f) {
        const float x = std::round(tileX + (b1.x - tileX) * std::clamp(k.progress, 0.f, 1.f));
        const bool full = x >= b1.x - 0.5f;
        FillGradient(dl, ImVec2(tileX, b0.y), ImVec2(x, b1.y), Fade(c.badge, 0.62f), Fade(c.tileBottom, 0.95f),
                     full ? br : 0.f, ImDrawFlags_RoundCornersRight);
    }

    // The tile with the icon, set off by a line like the frame's.
    const float lift = k.hovered && !k.held ? 0.22f : 0.f;
    FillGradient(dl, b0, ImVec2(tileX, b1.y), k.held ? c.tileBottom : Mix(c.tileTop, c.badge, lift),
                 k.held ? Mix(c.tileBottom, c.tileTop, 0.3f) : Mix(c.tileBottom, c.tileTop, lift), br,
                 ImDrawFlags_RoundCornersLeft);
    dl->AddRectFilled(ImVec2(tileX, b0.y), ImVec2(tileX + 1.f, b1.y), IM_COL32(8, 5, 3, 255));
    dl->AddRectFilled(ImVec2(tileX + 1.f, b0.y), ImVec2(tileX + 2.f, b1.y), Fade(c.frameTop, 0.30f));

    const float drop = k.held ? 1.f : 0.f;   // the pressed face moves down with the light
    const float cy = std::round((p0.y + p1.y) * 0.5f) + drop;
    const float iconPx = std::round(m.text * 1.12f);
    const ImVec2 is = TextSize(iconPx, k.icon);
    PluginUi::TextOutlined(dl, nullptr, iconPx, ImVec2((b0.x + tileX) * 0.5f - is.x * 0.5f, cy - is.y * 0.5f), c.icon, k.icon);

    // The label, then the badge and the key cap, centred in the rest of the plate.
    const float labelW = std::ceil(TextSize(m.text, k.label).x);
    const float countW = k.count && *k.count ? BadgeWidth(m, k.count) : 0.f;
    const float keyW = k.key && *k.key ? BadgeWidth(m, k.key) : 0.f;
    const float all = labelW + (countW > 0.f ? m.gap + countW : 0.f) + (keyW > 0.f ? m.gap + keyW : 0.f);
    float x = std::round(tileX + std::max(m.pad * 0.5f, (b1.x - tileX - all) * 0.5f));
    DrawCentred(dl, m.text, x, cy, k.hovered && !k.held ? IM_COL32(255, 246, 222, 255) : c.text, k.label);
    x += labelW;
    const float half = std::round(m.minor * 0.72f);
    if (countW > 0.f) {
        x += m.gap;
        const ImVec2 q0(x, cy - half), q1(x + countW, cy + half);
        dl->AddRectFilled(ImVec2(q0.x - 1.f, q0.y - 1.f), ImVec2(q1.x + 1.f, q1.y + 1.f), IM_COL32(8, 5, 3, 200), half + 1.f);
        FillGradient(dl, q0, q1, Mix(c.badge, IM_COL32_WHITE, 0.25f), Mix(c.badge, c.frameBottom, 0.35f), half);
        const ImVec2 ts = TextSize(m.minor, k.count);
        dl->AddText(ImGui::GetFont(), m.minor,
                    PluginUi::SnapPx(ImVec2(x + (countW - ts.x) * 0.5f, cy - ts.y * 0.5f)), c.badgeText, k.count);
        x += countW;
    }
    if (keyW > 0.f) {
        x += m.gap;
        const ImVec2 q0(x, cy - half), q1(x + keyW, cy + half);
        const float r = std::round(m.minor * 0.28f);
        dl->AddRectFilled(ImVec2(q0.x, q0.y + 1.f), ImVec2(q1.x, q1.y + 2.f), IM_COL32(8, 5, 3, 230), r);
        FillGradient(dl, q0, q1, IM_COL32(74, 68, 60, 255), IM_COL32(40, 36, 31, 255), r);
        dl->AddRect(q0, q1, Fade(c.text, 0.45f), r, 1.f);
        const ImVec2 ts = TextSize(m.minor, k.key);
        dl->AddText(ImGui::GetFont(), m.minor,
                    PluginUi::SnapPx(ImVec2(x + (keyW - ts.x) * 0.5f, cy - ts.y * 0.5f)), Fade(c.text, 0.92f), k.key);
    }
}

// A notice: the same plate, thinner, with an icon and wrapped text in the notice's colour. Its upper
// right corner stands at `anchor`; returns its lower edge.
inline float DrawNotice(ImDrawList* dl, ImVec2 anchor, const Metrics& m, const char* icon, const char* text, ImU32 colour,
                        float maxWidth) {
    const float px = m.minor + 1.f;
    const float padX = std::round(px * 0.75f), padY = std::round(px * 0.5f);
    const ImVec2 is = TextSize(px, icon);
    const float lead = std::ceil(is.x) + std::round(px * 0.5f);
    const float wrap = std::max(px * 8.f, maxWidth - padX * 2.f - lead);
    ImFont* font = ImGui::GetFont();
    const ImVec2 ts = font->CalcTextSizeA(px, FLT_MAX, wrap, text);
    const ImVec2 size(std::ceil(ts.x) + lead + padX * 2.f, std::ceil(ts.y) + padY * 2.f);
    const ImVec2 disp = ImGui::GetIO().DisplaySize;
    const ImVec2 p0(std::round(std::clamp(anchor.x - size.x, 4.f, std::max(4.f, disp.x - size.x - 4.f))),
                    std::round(std::clamp(anchor.y, 4.f, std::max(4.f, disp.y - size.y - 4.f))));
    const ImVec2 p1(p0.x + size.x, p0.y + size.y);
    const float rounding = std::round(px * 0.35f);
    dl->AddRectFilled(ImVec2(p0.x - 2.f, p0.y - 1.f), ImVec2(p1.x + 2.f, p1.y + 3.f), IM_COL32(0, 0, 0, 70), rounding + 2.f);
    FillGradient(dl, p0, p1, kGold.frameTop, kGold.frameBottom, rounding);
    dl->AddRectFilled(Inset(p0, 1.f), Inset(p1, -1.f), IM_COL32(8, 5, 3, 255), rounding - 1.f);
    FillGradient(dl, Inset(p0, 2.f), Inset(p1, -2.f), Fade(kGold.bodyTop, 1.f), Fade(kGold.bodyBottom, 1.f), rounding - 2.f);
    const ImVec2 at(p0.x + padX, p0.y + padY);
    PluginUi::TextOutlined(dl, nullptr, px, at, colour, icon);
    dl->AddText(font, px, ImVec2(at.x + lead + 1.f, at.y + 1.f), IM_COL32(0, 0, 0, 200), text, nullptr, wrap);
    dl->AddText(font, px, ImVec2(at.x + lead, at.y), colour, text, nullptr, wrap);
    return p1.y;
}

}  // namespace RitualHelper::ButtonArt
