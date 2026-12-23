// Ritual Helper - in-game drawing: highlights, value labels, the DEFER button (its look is
// DeferButton.h) with its hotkey, and the feedback under it. Everything is sized from the font,
// snapped to whole pixels and drawn on the background list so the overlay's own windows stay on
// top. The scan status line uses the kit's in-game panel and outlined text (PluginUi.h).
// Copyright (C) Omer Faruk ARPA and POEFixer contributors. Licensed under GPL-3.0 (see LICENSE).
#include "../RitualHelperPlugin.h"
#include "../game/UiLocator.h"
#include "../../../../POEFixer/plugin_sdk/PluginUi.h"
#include "DeferButton.h"
#include "UiText.h"

#include "../../../../POEFixer/imgui/IconsFontAwesome6.h"

#include <Windows.h>

#include <algorithm>
#include <cmath>
#include <string>

namespace RitualHelper {

namespace {

constexpr ImU32 kPanelBg = IM_COL32(14, 12, 10, 215);
constexpr float kPillOpacity = 0.84f;
constexpr ImU32 kTextMain = IM_COL32(236, 224, 196, 255);
constexpr ImU32 kTextGood = IM_COL32(140, 230, 140, 255);
constexpr ImU32 kTextWarn = IM_COL32(255, 196, 96, 255);
constexpr ImU32 kTextBad = IM_COL32(255, 128, 110, 255);

float Snap(float v) { return PluginUi::SnapPx(v); }

}  // namespace

void RitualHelperPlugin::SetCapture(bool on) {
    if (on == m_captureOn) return;
    m_captureOn = on;
    ctx()->Overlay.SetWantsOverlayInput(on);
}

// Whether the cursor is within `margin` px of the button, read from Windows: it is current even
// in the frames in which the overlay gets no mouse input.
bool RitualHelperPlugin::CursorOn(const ImVec2& p0, const ImVec2& p1, float margin) const {
    POINT pt{};
    if (!::GetCursorPos(&pt)) return false;
    const HWND hwnd = ctx()->Game.GetGameWindow();
    if (hwnd && !::ScreenToClient(hwnd, &pt)) return false;
    const float x = static_cast<float>(pt.x), y = static_cast<float>(pt.y);
    return x >= p0.x - margin && x < p1.x + margin && y >= p0.y - margin && y < p1.y + margin;
}

// Whether the hotkey went down this frame. Not while text is typed or the menu is open (where a
// key is bound too): the key belongs to those then.
bool RitualHelperPlugin::HotkeyPressed(int64_t nowMs) {
    const int vk = m_settings.deferKey;
    const bool down = vk != 0 && (::GetAsyncKeyState(vk) & 0x8000) != 0;
    const bool blocked = ImGui::GetIO().WantTextInput || ctx()->Game.IsMenuVisible();
    return m_hotkeyPress.Update(nowMs, vk, down, blocked);
}

void RitualHelperPlugin::DrawPill(const ImVec2& anchor, const char* text, ImU32 textColor) {
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    const ImVec2 ts = ImGui::CalcTextSize(text);
    const ImVec2 pad = PluginUi::PanelPadding();
    const ImVec2 size(ts.x + pad.x * 2.f, ts.y + pad.y * 2.f);
    const ImVec2 disp = ImGui::GetIO().DisplaySize;
    const ImVec2 p0(Snap(std::clamp(anchor.x, 2.f, std::max(2.f, disp.x - size.x - 2.f))),
                    Snap(std::clamp(anchor.y, 2.f, std::max(2.f, disp.y - size.y - 2.f))));
    const ImVec2 p1(p0.x + Snap(size.x), p0.y + Snap(size.y));
    PluginUi::Panel(dl, p0, p1, kPillOpacity);
    PluginUi::TextOutlined(dl, ImVec2(p0.x + pad.x, p0.y + pad.y), textColor, text);
}

void RitualHelperPlugin::DrawOverlay(const ScanSnapshot& snap, int64_t nowMs, bool hotkey) {
    DrawHighlights(snap, nowMs);
    DrawDeferButton(snap, nowMs, hotkey);
}

void RitualHelperPlugin::DrawHighlights(const ScanSnapshot& snap, int64_t nowMs) {
    if (m_matches.empty()) return;
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    const float fs = ImGui::GetFontSize();
    const bool flash = nowMs < m_dryFlashUntil;
    const ImU32 col = ImGui::ColorConvertFloat4ToU32(
        ImVec4(m_settings.highlight[0], m_settings.highlight[1], m_settings.highlight[2], m_settings.highlight[3]));
    const float thick = flash ? 3.0f : 2.0f;
    constexpr float kGap = 2.0f;  // between the reward's cell and the frame
    for (const auto& m : m_matches) {
        if (m.reward >= snap.window.rewards.size()) continue;
        const ScreenRect& r = snap.window.rewards[m.reward].rect;
        // Outer edge of the frame; ImGui 1.93 strokes closed shapes inside it.
        const ImVec2 o0(Snap(r.x) + kGap, Snap(r.y) + kGap);
        const ImVec2 o1(Snap(r.Right()) - kGap, Snap(r.Bottom()) - kGap);
        if (o1.x - o0.x <= thick * 2.0f || o1.y - o0.y <= thick * 2.0f) continue;
        // A 1 px dark rim just outside the frame keeps it visible on bright art.
        dl->AddRect(ImVec2(o0.x - 1, o0.y - 1), ImVec2(o1.x + 1, o1.y + 1), IM_COL32(0, 0, 0, 160), 3.0f, 1.0f);
        dl->AddRect(o0, o1, col, 3.0f, thick);
        const ImVec2 a(o0.x + thick, o0.y + thick);  // inner edge of the frame
        if (!m_settings.showValues || !m.priced) continue;
        const std::string val = FormatValue(m.totalExalt, m.totalDivine);
        const ImVec2 ts = ImGui::CalcTextSize(val.c_str());
        const float pad = Snap(fs * 0.2f);
        const ImVec2 p0(Snap(a.x), Snap(a.y));
        const ImVec2 p1(p0.x + Snap(ts.x) + pad * 2.f, p0.y + Snap(ts.y) + 2.f);
        dl->AddRectFilled(p0, p1, kPanelBg, fs * 0.2f);
        PluginUi::TextOutlined(dl, ImVec2(p0.x + pad, p0.y + 1.f), col | IM_COL32_A_MASK, val.c_str());
    }
}

void RitualHelperPlugin::DrawDeferButton(const ScanSnapshot& snap, int64_t nowMs, bool hotkey) {
    const ImGuiIO& io = ImGui::GetIO();
    const float fs = ImGui::GetFontSize();
    ImDrawList* dl = ImGui::GetBackgroundDrawList();

    // What it shows: the button, or a run's progress in its place.
    const bool running = m_sequence.IsRunning();
    const std::string count = std::to_string(m_matches.size());
    const std::string key = m_settings.deferKey != 0 ? PluginUi::KeyName(m_settings.deferKey) : "";
    std::string label = m_settings.dryRun ? I18n::Tr("button_dry_run") : I18n::Tr("button_defer");
    ButtonArt::Look look;
    look.icon = ICON_FA_HOURGLASS;
    if (running) {
        label = I18n::TrF("progress_deferring", { { "done", std::to_string(m_sequence.Done()) },
                                                  { "total", std::to_string(m_sequence.Total()) } });
        look.progress = static_cast<float>(m_sequence.Done()) / static_cast<float>(std::max<size_t>(1, m_sequence.Total()));
    } else {
        look.count = count.c_str();
        look.key = key.c_str();
        look.dryRun = m_settings.dryRun;
    }
    look.label = label.c_str();

    // Where it lives: left of the hourglass (the one found, else where the game draws it), never
    // over it or the reroll button: a click on the button can reach the game too, and a click on
    // the hourglass switches defer mode. A label wider than the room there is drawn smaller.
    ButtonArt::Metrics metrics = ButtonArt::MakeMetrics(fs, snap.window.cellSize);
    ImVec2 wanted = ButtonArt::Measure(metrics, look);
    const float gap = Snap(metrics.text * 0.5f);
    ScreenRect place = PlaceDeferButton(snap.window, snap.toggleFound, snap.toggleRect, wanted.x, wanted.y, gap);
    if (place.w < wanted.x) {
        metrics = ButtonArt::MakeMetrics(fs, snap.window.cellSize, place.w / wanted.x);
        wanted = ButtonArt::Measure(metrics, look);
        place = PlaceDeferButton(snap.window, snap.toggleFound, snap.toggleRect, wanted.x, wanted.y, gap);
    }
    const ImVec2 size(std::floor(place.w), wanted.y);
    const ImVec2 pos(Snap(std::clamp(std::ceil(place.x), 2.f, std::max(2.f, io.DisplaySize.x - size.x - 2.f))),
                     Snap(std::clamp(place.y, 2.f, std::max(2.f, io.DisplaySize.y - size.y - 2.f))));
    const ImVec2 p1(pos.x + size.x, pos.y + size.y);
    const ImVec2 under(p1.x, p1.y + Snap(metrics.text * 0.4f));
    const auto notice = [&](const ImVec2& at, const char* icon, const std::string& text, ImU32 colour) {
        ButtonArt::DrawNotice(dl, at, metrics, icon, text.c_str(), colour, metrics.text * 26.f);
    };

    if (running) {
        SetCapture(false);
        ButtonArt::Draw(dl, pos, size, metrics, look);
        notice(under, ICON_FA_CIRCLE_INFO, I18n::Tr("tip_defer_stop"), kTextMain);
        return;
    }

    if (hotkey && m_matches.empty()) {
        m_notice = Loc::Key("notice_nothing");
        m_noticeUntil = nowMs + 3000;
    }
    const bool showNotice = !m_notice.empty() && nowMs < m_noticeUntil;
    if (showNotice) {
        const char* icon = ICON_FA_CIRCLE_INFO;
        ImU32 colour = kTextMain;
        if (m_notice.key.rfind("status_", 0) == 0) {  // how the last run ended
            const bool done = m_sequence.Outcome() == SequenceOutcome::Done;
            icon = done ? ICON_FA_CIRCLE_CHECK : ICON_FA_CIRCLE_XMARK;
            colour = done ? kTextGood : kTextBad;
        } else if (m_notice.key != "notice_nothing") {
            icon = ICON_FA_TRIANGLE_EXCLAMATION;
            colour = kTextWarn;
        }
        notice(m_matches.empty() ? ImVec2(p1.x, pos.y) : under, icon, ToText(m_notice), colour);
    }

    if (m_matches.empty()) {
        SetCapture(false);
        return;
    }
    // Defer mode can only be driven when the game's buttons were recognised.
    if (!snap.bottomFound || (!snap.toggleFound && snap.bottom != BottomMode::DeferItem)) {
        SetCapture(false);
        if (!showNotice && !snap.note.empty())
            notice(ImVec2(p1.x, pos.y), ICON_FA_TRIANGLE_EXCLAMATION, ToText(snap.note), kTextWarn);
        return;
    }
    // The overlay menu covers the game: the sequence would stop at once.
    if (ctx()->Game.IsMenuVisible()) {
        SetCapture(false);
        if (!showNotice) notice(ImVec2(p1.x, pos.y), ICON_FA_CIRCLE_INFO, I18n::Tr("pill_close_menu"), kTextMain);
        return;
    }

    // An invisible window takes the mouse; the button is drawn under the overlay's own windows.
    ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(size, ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(1, 1));
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground |
                                   ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                                   ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMove;
    bool clicked = false, active = false, windowHovered = false, showTip = false;
    if (ImGui::Begin("##ritualhelper_defer", nullptr, flags)) {
        clicked = ImGui::InvisibleButton("###defer", size);
        active = ImGui::IsItemActive();
        showTip = ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort);
        windowHovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
    }
    ImGui::End();
    ImGui::PopStyleVar(3);

    // Another window lying over the button keeps its own clicks: one of the overlay's, or one drawn
    // outside the game (the overlay gets no mouse position over those).
    const bool covered = !active && (!ImGui::IsMousePosValid() || (io.WantCaptureMouse && !windowHovered));
    const bool over = !covered && CursorOn(pos, p1, 0.f);
    const bool down = (::GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
    const bool heldBefore = m_buttonPress.Held();
    if (m_buttonPress.Update(nowMs, down, over, CursorOn(pos, p1, metrics.gap))) clicked = true;
    look.hovered = over || active;
    look.held = active || m_buttonPress.Held();
    ButtonArt::Draw(dl, pos, size, metrics, look);
    SetCapture(look.hovered || look.held);

    if (showTip && !look.held) {
        ImGui::BeginTooltip();
        ImGui::PushTextWrapPos(fs * 26.0f);
        if (m_settings.dryRun) {
            // The section is the kit's own Diagnostics card, named as the host names it.
            ImGui::TextUnformatted(
                I18n::TrF("tip_dry_run", { { "section", I18n::KitText("plugin_kit_diagnostics", "Diagnostics") } }).c_str());
        } else {
            ImGui::TextUnformatted(I18n::TrF("tip_defer", { { "count", count } }).c_str());
            ImGui::Spacing();
            ImGui::TextUnformatted(I18n::Tr("tip_defer_stop"));
        }
        ImGui::Spacing();
        ImGui::TextUnformatted(
            (key.empty() ? I18n::TrF("tip_hotkey_none", { { "section", I18n::Tr("click_heading") } })
                         : I18n::TrF("tip_hotkey", { { "key", key } })).c_str());
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }

    if (clicked || hotkey) {
        SetCapture(false);
        StartDefer(snap, nowMs);
    }
    // The press may have brought the overlay to the front. A run gives the game its focus back
    // before its first click; without a run (dry run, a press dragged off the button) it is given
    // back here.
    const bool released = heldBefore && !down;
    if ((clicked || released) && !m_sequence.IsRunning()) {
        m_input.SetGameWindow(ctx()->Game.GetGameWindow());
        if (m_input.Front(true) == FrontWindow::Ours) m_input.FocusGame();
    }
}

void RitualHelperPlugin::DrawScanStatusLine(const ScanSnapshot& snap) {
    // The game's own button text as the game writes it (what the scanner matched).
    const char* bottom = snap.bottom == BottomMode::None   ? I18n::Tr("state_not_found")
                       : snap.bottom == BottomMode::Hidden ? I18n::Tr("state_hidden")
                       : !snap.bottomText.empty()          ? snap.bottomText.c_str()
                       : snap.bottom == BottomMode::DeferItem ? "Defer Item"
                                                              : "Offer Tribute";
    // The plugin's name, then one text per value; the separators are code.
    std::string line = std::string(kPluginName) + ": ";
    if (snap.windowOpen) {
        line += I18n::TrF("scanline_rewards", { { "rewards", std::to_string(snap.window.rewards.size()) },
                                                { "highlighted", std::to_string(m_matches.size()) } }) +
                " | " + I18n::TrF("scanline_button", { { "state", bottom } }) + " | " +
                I18n::TrF("scanline_hourglass",
                          { { "state", snap.toggleFound ? I18n::Tr("state_found") : I18n::Tr("state_not_found") } });
    } else {
        line += I18n::Tr("scanline_no_window");
    }
    const float fs = ImGui::GetFontSize();
    DrawPill(ImVec2(fs, fs * 4.0f), line.c_str(), IM_COL32(150, 220, 255, 255));
}

}  // namespace RitualHelper
