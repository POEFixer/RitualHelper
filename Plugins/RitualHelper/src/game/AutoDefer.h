// Ritual Helper - when a run may start without a press ("Defer by itself"). Pure logic: once per
// offer list, on a window that stands still, while nobody else uses the mouse.
// Copyright (C) Omer Faruk ARPA and POEFixer contributors. Licensed under GPL-3.0 (see LICENSE).
#pragma once

#include "DeferPlanner.h"
#include "DeferSequence.h"
#include "RitualTypes.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace RitualHelper {

// What the guard is told every frame in which the overlay is on and the game is played.
struct AutoDeferView {
    bool enabled = false;               // the setting
    // The latest scan (ScanSnapshot).
    bool windowOpen = false;
    uint64_t scanSeq = 0;               // changes with every published scan
    int64_t scanAgeMs = 0;
    int64_t windowReadMs = 0;           // the reward list is no older than this
    const RitualWindow* window = nullptr;               // set while windowOpen
    const std::vector<DeferMatch>* matches = nullptr;   // what a run would defer from that window
    bool toggleFound = false;
    BottomMode bottom = BottomMode::None;
    // Who has the screen and the mouse.
    bool gameInFront = false;           // the game's own window, not one of ours
    bool menuVisible = false;           // the overlay's menu
    bool typing = false;                // a text field of the overlay has the keyboard
    bool hostAutomation = false;        // POEFixer itself drives the game's input
    bool keysHeld = false;              // a mouse button, Esc or a modifier key is down
    int cursorX = 0, cursorY = 0;
    bool running = false;               // a run is going on
};

class AutoDeferGuard {
public:
    // The list, the places of its rewards and what would be deferred must not change this long, and
    // a read taken after the last change must have confirmed them: the window slides in, a list
    // arrives in parts, prices load.
    static constexpr int64_t kSteadyMs = 700;
    // The game in front, the cursor still and nobody busy for this long.
    static constexpr int64_t kQuietMs = 500;
    static constexpr int     kCursorSlackPx = 2;
    static constexpr int64_t kMaxScanAgeMs = DeferSequence::kMaxScanAgeMs;
    // A window seen closed for this long is another one when it opens; a shorter gap is a read that
    // failed, or the scanner starting again after the game came back to the front.
    static constexpr int64_t kNewWindowMs = 3000;
    // Frames that skip the guard for longer (the overlay pauses while another program is in front)
    // prove nothing about the time between them.
    static constexpr int64_t kFrameGapMs = 400;

    // Once per frame. True: start a run now; the caller tells RunStarted() when it did.
    bool Update(int64_t nowMs, const AutoDeferView& v) {
        if (m_seenMs < 0 || nowMs - m_seenMs > kFrameGapMs) {
            m_steadySinceMs = m_quietSinceMs = nowMs;
            if (m_closedSinceMs >= 0) m_closedSinceMs = nowMs;
        }
        m_seenMs = nowMs;

        const bool moved = std::max(std::abs(v.cursorX - m_cursorX), std::abs(v.cursorY - m_cursorY)) > kCursorSlackPx;
        if (moved) {
            m_cursorX = v.cursorX;
            m_cursorY = v.cursorY;
        }
        // Defer mode that is on belongs to the player: a run would switch it off and take out what
        // was selected by hand.
        const bool deferModeOff = v.bottom == BottomMode::OfferTribute || v.bottom == BottomMode::Hidden;
        if (moved || !v.gameInFront || v.menuVisible || v.typing || v.hostAutomation || v.keysHeld || v.running ||
            !deferModeOff)
            m_quietSinceMs = nowMs;

        if (!v.windowOpen || !v.window || !v.matches) {
            if (m_closedSinceMs < 0) m_closedSinceMs = nowMs;
            return false;
        }
        if (m_closedSinceMs >= 0) {
            if (nowMs - m_closedSinceMs >= kNewWindowMs) {
                m_stopped = false;
                m_offer.clear();   // whatever it lists is a new offer
            }
            m_closedSinceMs = -1;
            m_scanSeq = 0;
        }
        if (v.scanSeq != m_scanSeq) {
            m_scanSeq = v.scanSeq;
            ReadList(nowMs, v);
        }

        return v.enabled && !m_tried && !m_stopped && !v.matches->empty() && v.toggleFound && v.scanAgeMs <= kMaxScanAgeMs &&
               nowMs - m_steadySinceMs >= kSteadyMs && v.windowReadMs > m_changedReadMs && nowMs - m_quietSinceMs >= kQuietMs;
    }

    // A run began, by itself or by a press: what the game will refuse is not tried again by itself.
    void RunStarted() { m_tried = true; }
    // The player stopped a run (mouse, right click, Esc): nothing starts by itself in this window.
    void StoppedByPlayer() { m_stopped = true; }

private:
    struct Place {
        int slotX = 0, slotY = 0, stack = 1;
        std::string path;
        int x = 0, y = 0;       // on screen
        bool match = false;
        bool SameReward(const Place& o) const {
            return slotX == o.slotX && slotY == o.slotY && stack == o.stack && path == o.path;
        }
        bool operator==(const Place& o) const { return SameReward(o) && x == o.x && y == o.y && match == o.match; }
    };

    void ReadList(int64_t nowMs, const AutoDeferView& v) {
        std::vector<Place> list;
        list.reserve(v.window->rewards.size());
        for (const RitualReward& r : v.window->rewards)
            list.push_back({r.slotX, r.slotY, r.stack, r.path, static_cast<int>(std::lround(r.rect.x)),
                            static_cast<int>(std::lround(r.rect.y)), false});
        for (const DeferMatch& m : *v.matches)
            if (m.reward < list.size()) list[m.reward].match = true;

        if (list != m_list) {
            m_steadySinceMs = nowMs;
            m_changedReadMs = v.windowReadMs;
            m_list = list;
        }
        // Rewards only leave an offer list (deferred, bought). One that was not there means a reroll.
        const bool sameOffer = std::all_of(list.begin(), list.end(), [&](const Place& p) {
            return std::any_of(m_offer.begin(), m_offer.end(), [&](const Place& o) { return o.SameReward(p); });
        });
        if (!sameOffer) {
            m_offer = std::move(list);
            m_tried = false;
        }
    }

    int64_t m_seenMs = -1;
    int64_t m_quietSinceMs = 0;
    int64_t m_steadySinceMs = 0;
    int64_t m_changedReadMs = 0;    // windowReadMs of the read that showed the last change
    int64_t m_closedSinceMs = 0;    // -1 while the window is open
    uint64_t m_scanSeq = 0;
    int m_cursorX = 0, m_cursorY = 0;
    std::vector<Place> m_list;      // the latest list
    std::vector<Place> m_offer;     // the offer list as it was first seen
    bool m_tried = false;           // a run was started for this offer list
    bool m_stopped = false;         // the player stopped one in this window
};

}  // namespace RitualHelper
