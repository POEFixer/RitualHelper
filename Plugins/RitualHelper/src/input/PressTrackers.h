// Ritual Helper - turns the physical state of the mouse button and of the hotkey, polled once
// per frame, into single presses. Pure: no Windows or ImGui calls, so the tests drive it.
// Copyright (C) Omer Faruk ARPA and POEFixer contributors. Licensed under GPL-3.0 (see LICENSE).
#pragma once

#include <cstdint>

namespace RitualHelper {

// Frames that skip a tracker for longer than this end what it was following: a button or key
// already held when the polling comes back is no new press. Shorter gaps are bridged: the overlay
// skips a few frames while the input focus passes between the game and the overlay window.
inline constexpr int64_t kPressGapMs = 400;

// A key that may start a deferral. The run clicks with the left button, a right click or Esc stops
// it, and Ctrl, Shift, Alt or a Windows key held down would change its clicks. 0 = no hotkey.
inline constexpr bool IsAllowedHotkey(int vk) {
    if (vk < 0 || vk > 0xFE) return false;
    switch (vk) {
        case 0x01: case 0x02:                        // left, right mouse button
        case 0x1B:                                   // Esc
        case 0x10: case 0x11: case 0x12:             // Shift, Ctrl, Alt
        case 0x5B: case 0x5C:                        // left, right Windows key
        case 0xA0: case 0xA1: case 0xA2: case 0xA3: case 0xA4: case 0xA5:  // the sided modifiers
            return false;
        default:
            return true;
    }
}

// A click on the DEFER button, read from the mouse itself: it counts however the press was routed
// (taken by the overlay, or passed on to the game before the overlay took the mouse).
class ButtonPress {
public:
    // Once per frame the button is on screen. `over`: the cursor is on the button; `overOrNear`: on it or
    // just beside it, which is enough for the release (the hand slips while clicking).
    bool Update(int64_t nowMs, bool down, bool over, bool overOrNear) {
        if (nowMs - m_seenMs > kPressGapMs) {
            m_armed = false;
            m_wasDown = down;
        }
        m_seenMs = nowMs;
        if (down && !m_wasDown) m_armed = over;
        const bool clicked = !down && m_armed && overOrNear;
        if (!down) m_armed = false;
        m_wasDown = down;
        return clicked;
    }
    // The press began on the button and the mouse button is still down.
    bool Held() const { return m_armed; }

private:
    int64_t m_seenMs = -kPressGapMs - 1;
    bool m_wasDown = false;
    bool m_armed = false;
};

// The hotkey: true on the frame it goes down.
class HotkeyPress {
public:
    // Every frame, also when nothing can be deferred: a key held since before is no press.
    // `blocked`: a key is being bound or text typed, so the key has to be released first.
    bool Update(int64_t nowMs, int vk, bool down, bool blocked) {
        const bool followed = vk == m_vk && nowMs - m_seenMs <= kPressGapMs;
        m_vk = vk;
        m_seenMs = nowMs;
        const bool pressed = vk != 0 && followed && !blocked && down && !m_wasDown;
        m_wasDown = down;
        return pressed;
    }

private:
    int64_t m_seenMs = -kPressGapMs - 1;
    int m_vk = 0;
    bool m_wasDown = false;
};

}  // namespace RitualHelper
