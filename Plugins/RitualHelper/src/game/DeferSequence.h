// Ritual Helper - the non-blocking click sequence that defers the matched rewards.
// Ticked once per frame on the render thread; input goes through an InputPort so the
// state machine can be tested without sending real clicks.
// Copyright (C) Omer Faruk ARPA and POEFixer contributors. Licensed under GPL-3.0 (see LICENSE).
#pragma once

#include "LocText.h"
#include "RitualTypes.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

namespace RitualHelper {

// The window in front, which is the one the game's input needs to be: a click that lands on a game
// window in the background only brings it to the front.
enum class FrontWindow {
    Game,
    Ours,   // a window of this program (the overlay takes the front when it is clicked)
    Other,  // another program's, or none (while Windows passes the focus on)
};

// Everything the sequence does to the real mouse/keyboard.
class InputPort {
public:
    virtual ~InputPort() = default;
    // Game client point -> absolute screen point. False when the game window is gone.
    virtual bool ClientToScreen(float cx, float cy, int& sx, int& sy) = 0;
    virtual bool GetCursor(int& sx, int& sy) = 0;
    virtual void MoveTo(int sx, int sy) = 0;
    virtual void ClickAt(int sx, int sy) = 0;   // left button down + up at an absolute point
    virtual void RestoreCursor(int sx, int sy) = 0;
    virtual bool RightButtonDown() = 0;
    virtual bool EscapeDown() = 0;
    virtual void FocusGame() = 0;               // asks Windows to bring the game window to the front
};

// What the rest of the plugin knows this frame.
struct SequenceView {
    FrontWindow front = FrontWindow::Other;
    bool       menuVisible = false;   // the overlay's own menu is open
    bool       windowOpen = false;    // the latest scan still sees the Favours window
    int64_t    scanAgeMs = 0;         // age of that scan
    uint64_t   buttonPollSeq = 0;     // increases with every fresh read of the bottom button
    int64_t    buttonPolledMs = 0;    // when that read was taken (the same clock as nowMs)
    int64_t    windowReadMs = 0;      // when the latest reward list was asked for (the same clock)
    bool       planIntact = true;     // that list still holds every planned reward (PlanStillHolds)
    BottomMode bottom = BottomMode::None;
    ScreenRect bottomRect;
};

// A reward the run will click, as it was when DEFER was pressed.
struct PlannedClick {
    int slotX = 0, slotY = 0;
    std::string path, name;
    int stack = 1;
    bool unique = false;
    ScreenRect rect;
};

inline PlannedClick PlanOf(const RitualReward& r) {
    return {r.slotX, r.slotY, r.path, r.name, r.stack, r.unique, r.rect};
}

// Whether the window still holds every planned reward on its slot, at its place: a reroll or a
// refresh from the server puts other rewards there, and the remembered places would name them.
inline bool PlanStillHolds(const std::vector<PlannedClick>& plan, const RitualWindow& w) {
    const float tol = std::max(2.0f, 0.15f * w.cellSize);
    for (const PlannedClick& p : plan) {
        bool held = false;
        for (const RitualReward& r : w.rewards) {
            if (r.slotX != p.slotX || r.slotY != p.slotY) continue;
            held = r.path == p.path && r.name == p.name && r.stack == p.stack && r.unique == p.unique &&
                   std::fabs(r.rect.x - p.rect.x) <= tol && std::fabs(r.rect.y - p.rect.y) <= tol;
            break;
        }
        if (!held) return false;
    }
    return true;
}

enum class SequenceOutcome { None, Done, Cancelled, Aborted };

class DeferSequence {
public:
    static constexpr int64_t kVerifyTimeoutMs = 2500;
    static constexpr int64_t kMaxScanAgeMs = 700;
    static constexpr int     kCursorSlackPx = 4;
    // A hand resting on the mouse nudges the cursor: up to this far off the target it is put back,
    // at most kMaxReaims times per click. Further away the player moved it, which stops the run.
    static constexpr int     kNudgePx = 24;
    static constexpr int     kMaxReaims = 3;
    // The run takes the cursor only once the hand that pressed DEFER has come to rest this long.
    static constexpr int64_t kCursorRestMs = 60;
    static constexpr int     kRestSlackPx = 2;
    static constexpr int64_t kButtonGraceMs = 600;
    // How long after DEFER was pressed a button read must be taken to say whether defer mode
    // is on: taking the overlay's click moves the game's focus, and a click that also reached
    // the hourglass switches defer mode, so a read from the moment of the press can be stale.
    static constexpr int64_t kDecideSettleMs = 150;
    // How long the run waits for that read and for a reward list asked for after the press.
    static constexpr int64_t kDecideTimeoutMs = 1500;
    // A reward or the confirming button is clicked only on a button read at most this old: the
    // game can leave defer mode at any moment (a refresh from the server), and outside it the
    // button under the grid offers all the Tribute and a reward click buys.
    static constexpr int64_t kClickFreshMs = 250;
    // How long the run holds still, without a click, while the game is not in front.
    static constexpr int64_t kFocusGraceMs = 1000;
    static constexpr int64_t kFocusAskEveryMs = 50;

    bool IsRunning() const { return m_phase != Phase::Idle; }
    // How the last run ended (a key of lang/en.json and its arguments); empty while none ended.
    const LocText& Status() const { return m_status; }
    SequenceOutcome Outcome() const { return m_outcome; }
    int64_t FinishedAtMs() const { return m_finishedAt; }
    size_t Done() const { return m_index; }
    size_t Total() const { return m_items.size(); }

    // toggleKnown: `toggle` is the hourglass the scanner found. Whether defer mode is on is read
    // again after the press (Phase::Decide): on, the rewards are clicked; off, the hourglass is
    // clicked first, or the run stops when it is not known.
    // clickPauseMs: time per click (cursor settle + wait after the click).
    void Start(int64_t nowMs, bool toggleKnown, const ScreenRect& toggle,
               std::vector<ScreenRect> items, int clickPauseMs, InputPort& in) {
        if (IsRunning() || items.empty()) return;
        m_toggleKnown = toggleKnown;
        m_toggle = toggle;
        m_items = std::move(items);
        m_index = 0;
        m_sub = Sub::Move;
        const int pause = std::clamp(clickPauseMs, 100, 1000);
        m_settleMs = std::max(40, pause * 35 / 100);
        m_postMs = std::max(60, pause - m_settleMs);
        m_haveCursor = in.GetCursor(m_savedX, m_savedY);
        const int64_t perClick = m_settleMs + m_postMs + 150;
        m_watchdogAt = nowMs + std::min<int64_t>(60000, 5000 + perClick * static_cast<int64_t>(m_items.size() + 2));
        m_deferSeenMs = nowMs;
        m_startMs = nowMs;
        m_decideFromMs = nowMs;
        m_freshFromMs = 0;
        m_awaySinceMs = -1;
        m_focusAskMs = 0;
        m_moved = false;
        m_restX = m_savedX;
        m_restY = m_savedY;
        m_restSinceMs = nowMs;
        m_outcome = SequenceOutcome::None;
        m_status = {};
        m_phase = Phase::Decide;
    }

    // Stops a running sequence (plugin disabled, area change); `why` is the status to show.
    void Cancel(int64_t nowMs, InputPort& in, const LocText& why) {
        if (IsRunning()) Finish(in, SequenceOutcome::Cancelled, why, nowMs);
    }

    void Tick(int64_t nowMs, const SequenceView& v, InputPort& in) {
        if (m_phase == Phase::Idle) return;

        if (in.RightButtonDown() || in.EscapeDown()) {
            Finish(in, SequenceOutcome::Cancelled, Loc::Key("status_cancelled"), nowMs);
            return;
        }
        if (v.menuVisible) { Finish(in, SequenceOutcome::Aborted, Loc::Key("status_menu_opened"), nowMs); return; }
        if (!v.windowOpen || v.scanAgeMs > kMaxScanAgeMs) {
            Finish(in, SequenceOutcome::Aborted, Loc::Key("status_window_closed"), nowMs);
            return;
        }
        if (nowMs > m_watchdogAt) { Finish(in, SequenceOutcome::Aborted, Loc::Key("status_too_long"), nowMs); return; }
        if (!GameInFront(nowMs, v, in)) return;

        switch (m_phase) {
            case Phase::Decide: {
                // Only a button read taken kDecideSettleMs after the press (or after the game got the
                // focus back) says what the game shows now, and only a reward list asked for after the
                // press says the planned rewards are still there (a reroll or a refresh from the
                // server replaces them).
                const bool settled = v.buttonPolledMs >= m_decideFromMs + kDecideSettleMs &&
                                     v.windowReadMs >= m_startMs && v.bottom != BottomMode::None;
                const bool rested = CursorRested(nowMs, in);
                if (settled && !v.planIntact) {
                    FinishRewardsChanged(in, nowMs);
                    return;
                }
                if (settled && DeferModeOff(v.bottom) && !m_toggleKnown) {
                    Finish(in, SequenceOutcome::Aborted, Loc::Key("status_defer_turned_off"), nowMs);
                    return;
                }
                if (settled && rested) {
                    m_phase = v.bottom == BottomMode::DeferItem ? Phase::Items : Phase::Toggle;
                    m_sub = Sub::Move;
                    m_deferSeenMs = nowMs;
                    if (m_haveCursor && !m_moved) {  // it returns to where the hand left it
                        m_savedX = m_restX;
                        m_savedY = m_restY;
                    }
                } else if (nowMs - m_decideFromMs > kDecideTimeoutMs) {
                    if (settled) Finish(in, SequenceOutcome::Cancelled, Loc::Key("status_mouse_moved"), nowMs);
                    else Finish(in, SequenceOutcome::Aborted, Loc::Key("status_buttons_unknown"), nowMs);
                }
                break;
            }
            case Phase::Toggle:
                // The toggle is only clicked while the game's buttons are recognised.
                if (!ButtonKnown(nowMs, v, false, in)) return;
                if (m_sub != Sub::Post && !v.planIntact) {
                    FinishRewardsChanged(in, nowMs);
                    return;
                }
                // Defer mode came on meanwhile: a click on the hourglass would switch it off.
                if (m_sub != Sub::Post && v.bottom == BottomMode::DeferItem) {
                    m_phase = Phase::Items;
                    m_sub = Sub::Move;
                    m_deferSeenMs = nowMs;
                    return;
                }
                if (StepClick(nowMs, m_toggle, in, true)) {
                    m_phase = Phase::Verify;
                    m_verifyAfterSeq = v.buttonPollSeq;
                    m_verifyUntil = nowMs + kVerifyTimeoutMs;
                }
                break;
            case Phase::Verify:
                // Only a button read taken after the toggle click counts. The hourglass is never clicked
                // a second time: a game that stutters can handle the first click late, the second one
                // would then switch defer mode off again, and the clicks on the rewards would buy them.
                if (v.buttonPollSeq > m_verifyAfterSeq && v.bottom == BottomMode::DeferItem) {
                    m_phase = Phase::Items;
                    m_sub = Sub::Move;
                    m_deferSeenMs = nowMs;
                } else if (nowMs > m_verifyUntil) {
                    Finish(in, SequenceOutcome::Aborted, Loc::Key("status_defer_not_on"), nowMs);
                }
                break;
            case Phase::Items:
                // Never touch a reward unless the game is in defer mode: a click outside
                // it would pick the reward for purchase instead.
                if (!ButtonKnown(nowMs, v, true, in)) return;
                if (m_index >= m_items.size()) {
                    m_phase = Phase::Apply;
                    m_sub = Sub::Move;
                    break;
                }
                // Each reward only while the window still holds the planned ones where they were,
                // and only on a recent read of the button.
                if (m_sub != Sub::Post && !v.planIntact) {
                    FinishRewardsChanged(in, nowMs);
                    return;
                }
                if (StepClick(nowMs, m_items[m_index], in, Recent(nowMs, v))) ++m_index;
                break;
            case Phase::Apply: {
                // Checked until the click: once it landed the game sends the deferral, refreshes the
                // window and leaves defer mode, which is the success being waited out.
                if (m_sub != Sub::Post) {
                    if (!ButtonKnown(nowMs, v, true, in)) return;
                    if (!v.planIntact) {
                        FinishRewardsChanged(in, nowMs);
                        return;
                    }
                }
                if (StepClick(nowMs, v.bottomRect, in, Recent(nowMs, v))) {
                    const LocText done = m_items.size() == 1
                                             ? LocText(Loc::Key("status_deferred_one"))
                                             : LocText(Loc::Key("status_deferred"),
                                                       { { "count", std::to_string(m_items.size()) } });
                    Finish(in, SequenceOutcome::Done, done, nowMs);
                }
                break;
            }
            default:
                break;
        }
    }

private:
    enum class Phase { Idle, Decide, Toggle, Verify, Items, Apply };

    // The game shows defer mode off: the button reads Offer Tribute, or the game hides it (some
    // PoE2 1.0 Favours windows show it only in defer mode, BottomMode::Hidden).
    static bool DeferModeOff(BottomMode b) { return b == BottomMode::OfferTribute || b == BottomMode::Hidden; }

    // True while the game's window is in front. Clicking DEFER can bring the overlay window to the
    // front, and the next click on the game would then be spent on bringing the game back: the focus
    // is given back first, and nothing is clicked until the game has it. The switch passes through
    // moments without any front window, so only a longer loss (another program) stops the run.
    bool GameInFront(int64_t nowMs, const SequenceView& v, InputPort& in) {
        if (v.front == FrontWindow::Game) {
            if (m_awaySinceMs >= 0) Resume(nowMs);
            return true;
        }
        if (m_awaySinceMs < 0) m_awaySinceMs = nowMs;
        if (nowMs - m_awaySinceMs > kFocusGraceMs) {
            m_moved = false;  // the player works in another window now: the cursor is theirs
            Finish(in, SequenceOutcome::Aborted, Loc::Key("status_lost_focus"), nowMs);
            return false;
        }
        if (v.front == FrontWindow::Ours && nowMs >= m_focusAskMs) {
            m_focusAskMs = nowMs + kFocusAskEveryMs;
            in.FocusGame();
        }
        return false;
    }

    // The game is back in front: it takes input a moment later, and the switch may have ended defer
    // mode, so whatever was read before it no longer counts.
    void Resume(int64_t nowMs) {
        const int64_t away = nowMs - m_awaySinceMs;
        m_awaySinceMs = -1;
        m_freshFromMs = nowMs + kDecideSettleMs;
        m_deadline = std::max(m_deadline, m_freshFromMs);
        m_verifyUntil += away;
        m_watchdogAt += away;
        m_deferSeenMs = nowMs;
        if (m_phase == Phase::Decide || (m_phase == Phase::Toggle && m_sub != Sub::Post)) {
            m_phase = Phase::Decide;
            m_sub = Sub::Move;
            m_decideFromMs = nowMs;
        }
    }

    // Whether the cursor has been still for kCursorRestMs.
    bool CursorRested(int64_t nowMs, InputPort& in) {
        int x = 0, y = 0;
        if (!in.GetCursor(x, y)) return true;
        if (std::max(std::abs(x - m_restX), std::abs(y - m_restY)) > kRestSlackPx) {
            m_restX = x;
            m_restY = y;
            m_restSinceMs = nowMs;
        }
        return nowMs - m_restSinceMs >= kCursorRestMs;
    }

    // True when the step may proceed. A button read that briefly finds nothing (the
    // scanner is re-locating it) only pauses the step; a definite wrong state, or no
    // read for kButtonGraceMs, stops the sequence.
    bool ButtonKnown(int64_t nowMs, const SequenceView& v, bool needDeferMode, InputPort& in) {
        const bool known = needDeferMode ? v.bottom == BottomMode::DeferItem : v.bottom != BottomMode::None;
        if (known) {
            m_deferSeenMs = nowMs;
            return true;
        }
        if (needDeferMode && DeferModeOff(v.bottom)) {
            Finish(in, SequenceOutcome::Aborted, Loc::Key("status_defer_turned_off"), nowMs);
            return false;
        }
        if (nowMs - m_deferSeenMs > kButtonGraceMs) {
            Finish(in, SequenceOutcome::Aborted, Loc::Key("status_buttons_unknown"), nowMs);
        }
        return false;
    }
    enum class Sub { Move, Settle, Post };

    // The rewards on screen are no longer the ones DEFER was pressed for: nothing more is clicked.
    void FinishRewardsChanged(InputPort& in, int64_t nowMs) {
        Finish(in, SequenceOutcome::Aborted,
               LocText(Loc::Key("status_rewards_changed"), {}, { { "button", Loc::Key("button_defer") } }), nowMs);
    }

    bool Recent(int64_t nowMs, const SequenceView& v) const {
        return v.buttonPolledMs >= std::max(nowMs - kClickFreshMs, m_freshFromMs);
    }

    // Move, let the cursor settle, click, wait. True once the wait after the click is over.
    // mayClick false holds the click with the cursor in place (no recent read of the button);
    // a hold longer than kButtonGraceMs stops the run.
    bool StepClick(int64_t nowMs, const ScreenRect& target, InputPort& in, bool mayClick) {
        switch (m_sub) {
            case Sub::Move: {
                if (!in.ClientToScreen(target.CenterX(), target.CenterY(), m_tx, m_ty)) {
                    Finish(in, SequenceOutcome::Aborted, Loc::Key("status_window_gone"), nowMs);
                    return false;
                }
                in.MoveTo(m_tx, m_ty);
                m_moved = true;
                m_deadline = nowMs + m_settleMs;
                m_reaims = 0;
                m_sub = Sub::Settle;
                return false;
            }
            case Sub::Settle: {
                if (nowMs < m_deadline) return false;
                int cx = 0, cy = 0;
                const bool known = in.GetCursor(cx, cy);
                const int off = known ? std::max(std::abs(cx - m_tx), std::abs(cy - m_ty)) : 0;
                if (known && off > kCursorSlackPx && off <= kNudgePx && m_reaims < kMaxReaims) {
                    ++m_reaims;
                    in.MoveTo(m_tx, m_ty);
                    m_deadline = nowMs + m_settleMs;
                    return false;
                }
                if (!known || off > kCursorSlackPx) {
                    // The player moved the mouse: never click somewhere unplanned.
                    Finish(in, SequenceOutcome::Cancelled, Loc::Key("status_mouse_moved"), nowMs);
                    return false;
                }
                if (!mayClick) {
                    if (nowMs - m_deadline > kButtonGraceMs)
                        Finish(in, SequenceOutcome::Aborted, Loc::Key("status_buttons_unknown"), nowMs);
                    return false;
                }
                in.ClickAt(m_tx, m_ty);
                m_deadline = nowMs + m_postMs;
                m_sub = Sub::Post;
                return false;
            }
            case Sub::Post:
                if (nowMs < m_deadline) return false;
                m_sub = Sub::Move;
                return true;
        }
        return false;
    }

    void Finish(InputPort& in, SequenceOutcome outcome, const LocText& status, int64_t nowMs) {
        m_phase = Phase::Idle;
        m_sub = Sub::Move;
        m_outcome = outcome;
        m_status = status;
        m_finishedAt = nowMs;
        if (m_haveCursor && m_moved) in.RestoreCursor(m_savedX, m_savedY);
        m_haveCursor = false;
    }

    Phase m_phase = Phase::Idle;
    Sub m_sub = Sub::Move;
    bool m_toggleKnown = false;
    ScreenRect m_toggle;
    std::vector<ScreenRect> m_items;
    size_t m_index = 0;
    int m_settleMs = 80, m_postMs = 150;
    int m_tx = 0, m_ty = 0;
    int64_t m_deadline = 0, m_verifyUntil = 0, m_watchdogAt = 0, m_finishedAt = 0;
    uint64_t m_verifyAfterSeq = 0;
    int64_t m_deferSeenMs = 0;
    int64_t m_startMs = 0;
    int64_t m_decideFromMs = 0;   // the press, or when the game got the focus back after it
    int64_t m_freshFromMs = 0;    // after the focus came back: a reward is clicked on a later read only
    int64_t m_awaySinceMs = -1;   // since when the game is not in front (-1: it is)
    int64_t m_focusAskMs = 0;     // when the focus may be asked for again
    bool m_moved = false;         // the run has moved the cursor, so it puts it back at the end
    int m_reaims = 0;
    int m_restX = 0, m_restY = 0;
    int64_t m_restSinceMs = 0;
    int m_savedX = 0, m_savedY = 0;
    bool m_haveCursor = false;
    SequenceOutcome m_outcome = SequenceOutcome::None;
    LocText m_status;
};

}  // namespace RitualHelper
