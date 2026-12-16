// Ritual Helper - finds the Favours window's buttons among visible UI elements.
// Pure logic (no host calls) so it can be tested; the scanner feeds it candidates.
// Copyright (C) Omer Faruk ARPA and POEFixer contributors. Licensed under GPL-3.0 (see LICENSE).
#pragma once

#include "RitualTypes.h"
#include "Text.h"

#include <cmath>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace RitualHelper {

// The game's own names for the Favours window's two buttons (each element's control name, the
// same in every client language). A host that searches the UI by name (POEFixer 365 and later)
// finds them by these; the text and geometry rules below remain for an older host.
inline constexpr const char* kBottomButtonName = "tribute_button";
inline constexpr const char* kDeferToggleName = "layby_pay_button";

// Where the game draws the hourglass, relative to the reward grid at every resolution and UI
// scale: a square of 114 window units beside a grid of 78-unit cells (1.46 cells), its right
// edge 0.70 cell inside the grid's right edge, its bottom 0.14 cell above the grid.
inline constexpr float kToggleSideCells = 114.f / 78.f;
inline constexpr float kToggleRightInsetCells = 0.70f;
inline constexpr float kToggleBottomGapCells = 0.14f;

inline ScreenRect ExpectedToggleRect(const RitualWindow& w) {
    const float c = w.cellSize;
    const float side = kToggleSideCells * c;
    const float right = w.gridX + w.GridW() - kToggleRightInsetCells * c;
    const float bottom = w.gridY - kToggleBottomGapCells * c;
    return {right - side, bottom - side, side, side};
}

// The hourglass found by its control name: the name says what it is, so only check that it
// belongs to this grid (above it, over its right half) and has a size.
inline bool NamedTogglePlausible(const ScreenRect& r, const RitualWindow& w) {
    if (r.w <= 0.f || r.h <= 0.f) return false;
    const float c = w.cellSize;
    const float cx = r.CenterX(), cy = r.CenterY();
    const float midX = w.gridX + w.GridW() * 0.5f;
    const float right = w.gridX + w.GridW();
    return cx > midX && cx <= right + 1.5f * c && cy < w.gridY && cy >= w.gridY - 6.0f * c;
}

// The reroll button sits on the same row as the hourglass, its right edge 2.31 cells right of
// the grid's left edge (window units 279..403, the grid starting at 223). DEFER keeps a small
// margin from it.
inline constexpr float kRerollRightCells = (403.f - 223.f) / 78.f;

inline float DeferButtonLeftLimit(const RitualWindow& w) { return w.gridX + (kRerollRightCells + 0.15f) * w.cellSize; }

// Where the DEFER button goes: left of the hourglass and centred on it, over the Tribute
// label, never over a game button (a click on DEFER can reach the game as well, and a click
// on the hourglass switches defer mode, one on the reroll button rerolls). The hourglass the
// scanner found, else where the game draws it. A button wider than the room between the two
// comes back narrower: the caller shrinks its label to the width given.
inline ScreenRect PlaceDeferButton(const RitualWindow& w, bool toggleFound, const ScreenRect& toggle,
                                   float width, float height, float gap) {
    const ScreenRect t = toggleFound ? toggle : ExpectedToggleRect(w);
    const float right = t.x - gap;
    const float room = std::fmax(1.0f, right - DeferButtonLeftLimit(w));
    const float fit = std::fmin(width, room);
    return {right - fit, t.CenterY() - height * 0.5f, fit, height};
}

// The button under the reward grid reads "Offer Tribute" normally and "Defer Item" while
// defer mode is on, in the client's language. "Defer Item" is recognised by its text: the
// game's own RitualRewardWindowPrepayButton text in the game language (`deferText`, from the
// host's GameString on desktop 371+) or the English words. "Offer Tribute" is in no balance
// table (F13): the English words name it here, and on a client whose defer text is known
// PickBottomButton / ClassifyPlacedBottomText take another text on the button's place for
// it. Such a pick by place is provisional (BottomPick::byPlace, PlanButtonSearch): the
// scanner keeps looking until a text it recognises names the button. Without either the
// click sequence never starts (rewards are only ever clicked while the button reads Defer
// Item).
inline BottomMode ClassifyBottomText(const std::string& text, const std::string& deferText = {}) {
    if (!deferText.empty() && ContainsCI(text, deferText)) return BottomMode::DeferItem;
    if (ContainsCI(text, "defer item")) return BottomMode::DeferItem;
    if (ContainsCI(text, "offer tribute")) return BottomMode::OfferTribute;
    return BottomMode::None;
}

// Whether a text can be a button's label: it holds a letter (any non-ASCII character counts
// as one), not only digits, spaces and punctuation (a count "12" or "3/10" never is).
inline bool HasLetter(std::string_view text) {
    for (const char ch : text) {
        const unsigned char c = static_cast<unsigned char>(ch);
        if (c >= 0x80 || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) return true;
    }
    return false;
}

// A text already at the button's place (BottomButtonPlausible): recognised as above, else,
// when the defer text is known, Offer Tribute (another text there that can be a label).
inline BottomMode ClassifyPlacedBottomText(const std::string& text, const std::string& deferText) {
    const BottomMode mode = ClassifyBottomText(text, deferText);
    if (mode != BottomMode::None || deferText.empty()) return mode;
    return HasLetter(text) ? BottomMode::OfferTribute : BottomMode::None;
}

// The label of a button: its own text, else the first text among its children. PoE2 1.0's
// tribute_button holds no text itself; its child label reads "Offer Tribute to the King" or
// "Defer Item" (live 2026-12-16), so the button found by its name is read through that label.
inline std::string ButtonLabel(std::string own, const std::vector<std::string>& children) {
    if (!own.empty()) return own;
    for (const std::string& t : children)
        if (!t.empty()) return t;
    return {};
}

// What the bottom button found by its control name (kBottomButtonName) says. Shown: its label,
// recognised as above (the name says it is the button, so another label is Offer Tribute when
// the defer text is known). Hidden by the game inside the shown window: defer mode is off.
inline BottomMode NamedBottomMode(bool shown, const std::string& label, const std::string& deferText) {
    if (!shown) return BottomMode::Hidden;
    return ClassifyPlacedBottomText(label, deferText);
}

// Shaped like the button: at least one and a half cells wide and wider than tall. A text
// picked by place prefers this shape (a short label just under the grid is not the button);
// a short translated label on the button itself still counts when nothing else is there.
inline bool ButtonShaped(const ScreenRect& r, const RitualWindow& w) {
    return r.w >= 1.5f * w.cellSize && r.w >= r.h;
}

// Geometry is judged relative to the grid's cell size so it holds at every resolution
// and UI scale; the original fixed pixel windows (tuned at one resolution) are kept as
// an alternative so nothing that matched before stops matching.
inline bool BottomButtonPlausible(const ScreenRect& r, const RitualWindow& w) {
    const float c = w.cellSize;
    const float gridBottom = w.gridY + w.GridH();
    const float cx = r.CenterX();
    if (cx < w.gridX || cx > w.gridX + w.GridW()) return false;
    const bool relative = r.y >= gridBottom - 0.5f * c && r.y <= gridBottom + 6.0f * c;
    const bool legacy = r.y >= gridBottom - 20.f && r.y <= gridBottom + 220.f;
    return relative || legacy;
}

inline bool DeferTogglePlausible(const UiCandidate& e, const RitualWindow& w) {
    if (!e.text.empty() || e.childCount != 0) return false;
    const ScreenRect& r = e.rect;
    if (r.w <= 0.f || r.h <= 0.f) return false;
    const float c = w.cellSize;
    const float midX = w.gridX + w.GridW() * 0.5f;
    const float right = w.gridX + w.GridW();
    const float cx = r.CenterX(), cy = r.CenterY();
    const float squareTol = std::fmax(6.f, 0.12f * r.w);
    if (std::fabs(r.w - r.h) > squareTol) return false;

    // The game's hourglass is 1.46 cells (kToggleSideCells; 77 px at 1080p, 154 px at 2160p).
    const bool sizeRel = r.w >= 0.85f * kToggleSideCells * c && r.w <= 4.0f * c;
    const bool sizeLegacy = r.w >= 80.f && r.w <= 130.f;
    if (!sizeRel && !sizeLegacy) return false;

    if (cx <= midX) return false;
    const bool xRel = cx <= right + 1.5f * c;
    const bool xLegacy = cx <= right + 60.f;
    if (!xRel && !xLegacy) return false;
    const bool yRel = cy >= w.gridY - 5.5f * c && cy <= w.gridY - 0.5f * c;
    const bool yLegacy = cy >= w.gridY - 220.f && cy <= w.gridY - 20.f;
    return yRel || yLegacy;
}

struct BottomPick {
    std::optional<UiCandidate> element;
    BottomMode mode = BottomMode::None;
    // Taken for the button by its place alone (no text recognised it): provisional.
    bool byPlace = false;
};

// The texted element under the grid closest to its bottom edge: a recognised text first;
// only when none is recognised and the defer text is known, another text there that can be
// a label (Offer Tribute in the client's language, F13), a button-shaped one before a
// closer one that is not. That last pick is by place only (byPlace).
inline BottomPick PickBottomButton(const std::vector<UiCandidate>& all, const RitualWindow& w,
                                   const std::string& deferText = {}) {
    const float gridBottom = w.gridY + w.GridH();
    for (int pass = 0; pass < 2; ++pass) {
        if (pass == 1 && deferText.empty()) break;
        BottomPick best;
        float bestDist = 1e30f;
        bool bestShaped = false;
        for (const auto& e : all) {
            if (e.text.empty()) continue;
            const BottomMode mode =
                pass == 0 ? ClassifyBottomText(e.text, deferText) : ClassifyPlacedBottomText(e.text, deferText);
            if (mode == BottomMode::None || !BottomButtonPlausible(e.rect, w)) continue;
            const float d = std::fabs(e.rect.y - gridBottom);
            const bool shaped = pass == 1 && ButtonShaped(e.rect, w);
            const bool better = !best.element || (shaped != bestShaped ? shaped : d < bestDist);
            if (better) {
                bestDist = d;
                bestShaped = shaped;
                best.element = e;
                best.mode = mode;
                best.byPlace = pass == 1;
            }
        }
        if (best.element) return best;
    }
    return {};
}

// A button taken by its place alone is checked again while the click sequence runs (fast
// polling): the remembered panel is searched every kPlacedRecheckMs, so the real button wins
// as soon as it shows the defer text (a wrong pick never reads it, and the sequence would
// wait for it in vain).
inline constexpr int64_t kPlacedRecheckMs = 250;

struct ButtonSearch {
    bool search = false;     // look for the buttons in this iteration
    bool allowFull = false;  // the whole UI tree may be walked (else the remembered panel only)
};

// Whether the scanner looks for the window's buttons in this iteration. Never while both are
// known for good; a button known only by its place does not count as found (byPlace). A
// search is made when the regular one is due (`walkDue`, whole tree allowed), and in the
// remembered panel at once after the button was lost, or every kPlacedRecheckMs during the
// click sequence while the button is known by its place only.
inline ButtonSearch PlanButtonSearch(bool bottomFound, bool bottomByPlace, bool toggleFound, bool panelKnown,
                                     bool walkDue, bool fastPoll, int64_t sinceLastSearchMs) {
    const bool allFound = bottomFound && !bottomByPlace && toggleFound;
    if (allFound) return {};
    const bool recheck = bottomFound && bottomByPlace && fastPoll && sinceLastSearchMs >= kPlacedRecheckMs;
    const bool quickPanel = panelKnown && (!bottomFound || recheck);
    ButtonSearch plan;
    plan.search = walkDue || quickPanel;
    plan.allowFull = walkDue;
    return plan;
}

// The hourglass (defer toggle): a square icon above the grid's right half; the one
// nearest the grid's top-right corner wins.
inline std::optional<UiCandidate> PickDeferToggle(const std::vector<UiCandidate>& all, const RitualWindow& w) {
    std::optional<UiCandidate> best;
    float bestDist = 1e30f;
    const float cornerX = w.gridX + w.GridW(), cornerY = w.gridY;
    for (const auto& e : all) {
        if (!DeferTogglePlausible(e, w)) continue;
        const float dx = e.rect.CenterX() - cornerX, dy = e.rect.CenterY() - cornerY;
        const float d = dx * dx + dy * dy;
        if (d < bestDist) {
            bestDist = d;
            best = e;
        }
    }
    return best;
}

}  // namespace RitualHelper
