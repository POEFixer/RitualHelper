// Ritual Helper - background scanner.
// Copyright (C) Omer Faruk ARPA and POEFixer contributors. Licensed under GPL-3.0 (see LICENSE).
#include "RitualScanner.h"

#include "Text.h"
#include "UiLocator.h"

#include "../../../../POEFixer/core/FileIO.h"
#include "../../../../POEFixer/game_client/UniqueShownNames.h"

#include <Windows.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <exception>
#include <system_error>
#include <utility>

namespace RitualHelper {

namespace {

int64_t NowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now().time_since_epoch()).count();
}

constexpr int kInventoryReadDelayMs = 60;   // one host worker cycle after the scan request
constexpr int kIdleInventoryMs = 1000;      // while no Favours window is open
constexpr int kFastInventoryMs = 250;       // while the click sequence runs
constexpr int kFastLoopMs = 70;
constexpr int kMaxRewards = 240;
constexpr int kFullWalkBudget = 15000;
constexpr int kPanelWalkBudget = 4000;
constexpr int kMaxDepth = 40;
// Searches by control name (host 365+): the buttons are children of the Favours window.
constexpr int kNameMatches = 4;
constexpr int kNamePanelDepth = 2;    // below the remembered window
constexpr int kNameTreeDepth = 12;    // below the game's UI root

std::string PathToUtf8(const std::filesystem::path& p) {
    const std::wstring& w = p.native();
    if (w.empty()) return {};
    const int n = ::WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string out(static_cast<size_t>(n), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), out.data(), n, nullptr, nullptr);
    return out;
}

}  // namespace

// SEH guard around one iteration: a bad game read must never take the overlay down.
// No C++ objects with destructors live in this frame (MSVC rule for __try).
int RitualScannerGuardedIteration(RitualScanner* self) noexcept {
    __try {
        self->Iteration();
        return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

void RitualScanner::Start(const PluginSDK::Context* ctx) {
    Stop();
    m_ctx = ctx;
    m_stop = false;
    m_cached = {};
    m_work = {};
    m_wasOpen = false;
    m_lastInventoryAt = 0;
    m_lastWalkAt = 0;
    m_lastSearchAt = 0;
    m_windowStamp = 0;
    m_windowStampSeenAt = 0;
    m_englishNames.Clear();
    {
        std::lock_guard<std::mutex> lk(m_pubMutex);
        m_latest = std::make_shared<const ScanSnapshot>();
        m_dumpRequest.clear();
        m_dumpResult = {};
    }
    m_thread = std::thread([this] { Loop(); });
}

void RitualScanner::Stop() {
    {
        std::lock_guard<std::mutex> lk(m_cvMutex);
        m_stop = true;
    }
    m_cv.notify_all();
    if (m_thread.joinable()) m_thread.join();
}

void RitualScanner::SetFastPoll(bool fast) {
    const bool was = m_fast.exchange(fast, std::memory_order_relaxed);
    if (fast && !was) RequestScanNow();
}

void RitualScanner::RequestScanNow() {
    {
        std::lock_guard<std::mutex> lk(m_cvMutex);
        m_wake = true;
    }
    m_cv.notify_all();
}

void RitualScanner::RequestDump(const std::filesystem::path& file) {
    {
        std::lock_guard<std::mutex> lk(m_pubMutex);
        m_dumpRequest = file;
        m_dumpResult = Loc::Key("dump_writing");
    }
    RequestScanNow();
}

std::shared_ptr<const ScanSnapshot> RitualScanner::Latest() const {
    std::lock_guard<std::mutex> lk(m_pubMutex);
    return m_latest;
}

std::shared_ptr<const CatalogPrices> RitualScanner::Catalog() const {
    std::lock_guard<std::mutex> lk(m_pubMutex);
    return m_catalog;
}

LocText RitualScanner::DumpResult() const {
    std::lock_guard<std::mutex> lk(m_pubMutex);
    return m_dumpResult;
}

bool RitualScanner::SleepFor(int ms) {
    std::unique_lock<std::mutex> lk(m_cvMutex);
    m_cv.wait_for(lk, std::chrono::milliseconds(ms), [this] { return m_stop.load() || m_wake.load(); });
    m_wake = false;
    return !m_stop.load();
}

// Sleeps `ms` whatever wakes arrive meanwhile (they stay pending for the loop); false when stopping.
bool RitualScanner::SleepFull(int ms) {
    const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
    std::unique_lock<std::mutex> lk(m_cvMutex);
    bool woke = false;
    while (!m_stop.load()) {
        if (m_cv.wait_until(lk, until, [this] { return m_stop.load() || m_wake.load(); })) {
            if (m_stop.load()) break;
            woke = true;
            m_wake = false;  // taken while waiting, given back below
            continue;
        }
        break;  // the delay is over
    }
    if (woke) m_wake = true;
    return !m_stop.load();
}

void RitualScanner::Loop() {
    int failures = 0;
    while (!m_stop.load()) {
        if (RitualScannerGuardedIteration(this) == 0) {
            // Repeated faults: back off instead of spinning on a broken read.
            failures = std::min(failures + 1, 20);
            m_cached = {};
        } else {
            failures = 0;
        }
        int wait = 250;
        if (m_fast.load()) wait = kFastLoopMs;
        else if (m_active.load()) wait = std::clamp(m_intervalMs.load(), 100, 250);
        if (failures > 0) wait = std::max(wait, failures * 250);
        if (!SleepFor(wait)) break;
    }
}

void RitualScanner::Iteration() {
    try {
        if (!m_ctx) return;
        std::filesystem::path dump;
        {
            std::lock_guard<std::mutex> lk(m_pubMutex);
            dump.swap(m_dumpRequest);
        }
        if (!dump.empty()) WriteDumpNow(dump);

        const bool fast = m_fast.load();
        if (!fast) MaybeRebuildCatalog();

        const uint64_t area = m_ctx->Game.GetAreaChangeCounter();
        if (area != m_areaCounter) {
            // UI elements of the previous area are gone: never reuse their addresses.
            m_areaCounter = area;
            m_cached = {};
        }

        const int64_t now = NowMs();
        if (!m_active.load() && !fast) {
            if (m_wasOpen || m_work.windowOpen) {
                m_wasOpen = false;
                ScanSnapshot cleared;
                cleared.walks = m_walkCount;
                m_work = std::move(cleared);
                Publish(m_work);
            }
            return;
        }
        RefreshDeferText();

        const int interval = std::clamp(m_intervalMs.load(), 100, 5000);
        const int64_t every = fast ? kFastInventoryMs : (m_wasOpen ? interval : std::max(interval, kIdleInventoryMs));
        if (now - m_lastInventoryAt >= every) {
            m_lastInventoryAt = now;
            const int64_t t0 = NowMs();
            m_ctx->Inventory.Scan(kRitualShopInventoryId);
            // The whole delay, also when a wake arrives (DEFER pressed): a read cut short returns
            // the host's previous publication, which windowReadMs would date after the press.
            if (!SleepFull(kInventoryReadDelayMs)) return;
            RitualWindow w;
            uint64_t stamp = 0;
            bool tokens = false;
            const int64_t readAt = NowMs();
            const bool open = ReadWindow(w, &stamp, &tokens);
            m_work.lastInventoryMs = static_cast<float>(NowMs() - t0 - kInventoryReadDelayMs);
            // How recent the list is (windowReadMs). A host without scan tokens: the request
            // time. With tokens, a list is new only when its token moved, and it is dated by the
            // last read that still saw the previous token (it was published after that read; any
            // requester's scan, ours or another plugin's, can be the one that moved it). A scan
            // the host has not served yet, suppressed, or could not certify keeps the older date.
            int64_t listDate = m_work.windowReadMs;
            if (!tokens) listDate = t0;
            else if (stamp != 0 && stamp != m_windowStamp) listDate = m_windowStampSeenAt;
            if (stamp != 0) {
                m_windowStamp = stamp;
                m_windowStampSeenAt = readAt;
            }
            if (!open) {
                const bool changed = m_wasOpen || m_work.windowOpen;
                m_wasOpen = false;
                m_work.windowOpen = false;
                m_work.window = {};
                m_work.bottomFound = false;
                m_work.bottom = BottomMode::None;
                m_work.bottomText.clear();
                m_work.toggleFound = false;
                m_work.note = Loc::Key("note_no_window");
                m_englishNames.Clear();
                if (changed || m_work.seq == 0) Publish(m_work);
                return;
            }
            if (!m_wasOpen) {
                m_walkBackoffMs = 1500;
                m_lastWalkAt = 0;
            }
            m_wasOpen = true;
            m_work.windowOpen = true;
            m_work.window = std::move(w);
            m_work.windowReadMs = listDate;
        }
        if (!m_wasOpen) return;

        PollCached(m_work.window, m_work);
        const int64_t polledAt = NowMs();
        // A lost bottom button inside a known panel is looked up again at once (a small
        // walk): the game may swap the button when defer mode toggles. A button known only
        // by its place is looked up again too (PlanButtonSearch). Whole-tree searches stay
        // rate-limited.
        const ButtonSearch plan =
            PlanButtonSearch(m_work.bottomFound, m_cached.bottomByPlace, m_work.toggleFound, m_cached.panel != 0,
                             polledAt - m_lastWalkAt >= m_walkBackoffMs, fast, polledAt - m_lastSearchAt);
        if (plan.search) {
            Locate(m_work.window, m_work, plan.allowFull);
            m_lastSearchAt = NowMs();
            if (plan.allowFull) {
                m_lastWalkAt = m_lastSearchAt;
                // Nothing recognisable (for example a non-English client): look less often.
                m_walkBackoffMs = m_work.bottomFound ? 1500 : std::min(m_walkBackoffMs * 2, 12000);
            }
        }
        if (m_work.bottomFound && m_work.toggleFound) m_work.note = {};
        Publish(m_work);
    } catch (const std::exception&) {
        m_cached = {};
    } catch (...) {
        m_cached = {};
    }
}

bool RitualScanner::ReadWindow(RitualWindow& out, uint64_t* scanStamp, bool* hasTokens) {
    // One host publication for the grid, its items and the scan's token where the host can
    // give that (ReadSnapshot), else the separate reads (token 0: none, or not certified).
    PluginSDK::Inventory inv;
    if (scanStamp) *scanStamp = 0;
    PluginSDK::InventorySnapshot snap = m_ctx->Inventory.ReadSnapshot(kRitualShopInventoryId);
    if (hasTokens) *hasTokens = snap.Supported;
    if (snap.Ready) {
        inv = std::move(snap.Value);
        if (scanStamp) *scanStamp = snap.ScanStamp;
    } else {
        inv = m_ctx->Inventory.Get(kRitualShopInventoryId);
    }
    if (inv.InventoryId != kRitualShopInventoryId || !inv.Grid.Valid) return false;
    const float cell = inv.Grid.CellSize;
    if (!(cell > 1.0f) || cell > 1000.0f) return false;
    if (inv.TotalBoxesX < 1 || inv.TotalBoxesX > 64 || inv.TotalBoxesY < 1 || inv.TotalBoxesY > 64) return false;

    const float dw = m_displayW.load(), dh = m_displayH.load();
    const float gx = inv.Grid.GridScreenX, gy = inv.Grid.GridScreenY;
    if (dw > 0.f && dh > 0.f && (gx < -4.f || gy < -4.f || gx >= dw || gy >= dh)) return false;

    out.boxesX = inv.TotalBoxesX;
    out.boxesY = inv.TotalBoxesY;
    out.gridX = gx;
    out.gridY = gy;
    out.cellSize = cell;
    out.rewards.clear();
    out.rewards.reserve(std::min<size_t>(inv.Items.size(), kMaxRewards));
    for (const auto& it : inv.Items) {
        if (out.rewards.size() >= static_cast<size_t>(kMaxRewards)) break;
        if (it.SlotX < 0 || it.SlotY < 0 || it.SlotX >= out.boxesX || it.SlotY >= out.boxesY) continue;
        const int iw = std::clamp(it.Width, 1, out.boxesX - it.SlotX);
        const int ih = std::clamp(it.Height, 1, out.boxesY - it.SlotY);
        RitualReward r;
        r.name = !it.UniqueName.empty() ? it.UniqueName : it.BaseTypeName;
        r.path = it.Path;
        r.englishName = EnglishNameOf(it, r.name);
        r.unique = IsNamedUnique(it, r.englishName);
        if (r.unique) {
            // POEFixer 417 and older name some uniques by an internal name ("Kingsguard" for The
            // Biting Gale); the prices and the item list know the one the game shows.
            r.name = std::string(GameData::UniqueShownNames::Of(r.name));
            r.englishName = std::string(GameData::UniqueShownNames::Of(r.englishName));
        }
        r.stack = std::max(1, it.StackCount);
        r.slotX = it.SlotX;
        r.slotY = it.SlotY;
        const bool screenOk = it.ScreenValid && it.ScreenW > 0.f && it.ScreenH > 0.f &&
                              (dw <= 0.f || (it.ScreenX + it.ScreenW * 0.5f >= 0.f && it.ScreenX + it.ScreenW * 0.5f < dw &&
                                             it.ScreenY + it.ScreenH * 0.5f >= 0.f && it.ScreenY + it.ScreenH * 0.5f < dh));
        if (screenOk) r.rect = {it.ScreenX, it.ScreenY, it.ScreenW, it.ScreenH};
        else r.rect = {gx + it.SlotX * cell, gy + it.SlotY * cell, iw * cell, ih * cell};
        out.rewards.push_back(std::move(r));
    }
    return true;
}

namespace {

// Visible only when the element and every ancestor are visible: a closed panel keeps
// its children's own flags set.
bool VisibleChain(const PluginSDK::Context* ctx, uintptr_t addr) {
    for (int i = 0; i < 48 && addr; ++i) {
        const PluginSDK::UiElement e = ctx->Ui.Read(addr);
        if (!e.Valid || !e.IsVisible) return false;
        addr = e.ParentAddress;
    }
    return true;
}

bool RectOf(const PluginSDK::Context* ctx, uintptr_t addr, ScreenRect& r) {
    float x = 0, y = 0, w = 0, h = 0;
    if (!ctx->Ui.ComputeScreenRect(addr, x, y, w, h)) return false;
    r = {x, y, w, h};
    return w > 0.f && h > 0.f;
}

}  // namespace

void RitualScanner::PollCached(const RitualWindow& w, ScanSnapshot& s) {
    const int64_t now = NowMs();
    bool bottomOk = false;
    if (m_cached.bottom) {
        const PluginSDK::UiElement el = m_ctx->Ui.Read(m_cached.bottom);
        const bool windowShown = el.Valid && VisibleChain(m_ctx, el.ParentAddress);
        if (windowShown && el.IsVisible) {
            std::string text = LabelOf(m_cached.bottom);
            const BottomMode mode = ClassifyPlacedBottomText(text, m_deferText);
            ScreenRect r;
            if (mode != BottomMode::None && RectOf(m_ctx, m_cached.bottom, r) && BottomButtonPlausible(r, w)) {
                bottomOk = true;
                // A text recognised on the button proves the pick, from now on.
                if (ClassifyBottomText(text, m_deferText) != BottomMode::None) m_cached.bottomByPlace = false;
                s.bottom = mode;
                s.bottomText = std::move(text);
                s.bottomRect = r;
            }
        } else if (windowShown && m_cached.bottomByName &&
                   m_ctx->Ui.GetControlName(m_cached.bottom) == kBottomButtonName) {
            // The game hides the button inside its shown window: defer mode is off (PoE2 1.0
            // shows it only in defer mode in some Favours windows). Never a place to click.
            bottomOk = true;
            s.bottom = BottomMode::Hidden;
            s.bottomText.clear();
            s.bottomRect = {};
        }
    }
    if (!bottomOk) {
        m_cached.bottom = 0;
        m_cached.bottomByPlace = false;
        m_cached.bottomByName = false;
    }
    s.bottomFound = bottomOk;
    if (!bottomOk) {
        s.bottom = BottomMode::None;
        s.bottomText.clear();
    }
    s.buttonPollSeq = ++m_buttonSeq;
    s.buttonPolledMs = now;

    bool toggleOk = false;
    if (m_cached.toggle && VisibleChain(m_ctx, m_cached.toggle)) {
        UiCandidate c;
        c.addr = m_cached.toggle;
        c.childCount = m_ctx->Ui.Read(m_cached.toggle).ChildCount;
        // One found by name keeps its name (an element at a reused address would not).
        if (RectOf(m_ctx, m_cached.toggle, c.rect) &&
            (m_cached.toggleByName
                 ? NamedTogglePlausible(c.rect, w) && m_ctx->Ui.GetControlName(m_cached.toggle) == kDeferToggleName
                 : DeferTogglePlausible(c, w))) {
            toggleOk = true;
            s.toggleRect = c.rect;
        }
    }
    if (!toggleOk) {
        m_cached.toggle = 0;
        m_cached.toggleByName = false;
    }
    s.toggleFound = toggleOk;
}

void RitualScanner::Walk(uintptr_t root, int budget, bool leaves, std::vector<UiCandidate>& out, int& visited) {
    if (!root) return;
    std::vector<std::pair<uintptr_t, int>> stack;
    stack.reserve(256);
    stack.push_back({root, 0});
    while (!stack.empty() && visited < budget && !m_stop.load()) {
        const auto [addr, depth] = stack.back();
        stack.pop_back();
        ++visited;
        if (!addr || depth > kMaxDepth || !m_ctx->Ui.IsVisible(addr)) continue;
        const std::vector<uintptr_t> children = m_ctx->Ui.GetChildren(addr);
        std::string text = m_ctx->Ui.GetText(addr);
        const bool texted = !text.empty() && text.size() < 160;
        if (texted || (leaves && children.empty())) {
            UiCandidate c;
            c.addr = addr;
            if (texted) c.text = std::move(text);
            c.childCount = static_cast<int>(children.size());
            out.push_back(std::move(c));
        }
        for (auto it = children.rbegin(); it != children.rend(); ++it)
            if (*it) stack.push_back({*it, depth + 1});
    }
}

void RitualScanner::FillRects(std::vector<UiCandidate>& items) {
    if (items.empty()) return;
    std::vector<uintptr_t> addrs;
    addrs.reserve(items.size());
    for (const auto& c : items) addrs.push_back(c.addr);
    const auto rects = m_ctx->Ui.ComputeScreenRects(addrs);
    for (size_t i = 0; i < items.size(); ++i) {
        if (i < rects.size() && rects[i].ok) items[i].rect = {rects[i].x, rects[i].y, rects[i].w, rects[i].h};
        else RectOf(m_ctx, items[i].addr, items[i].rect);
    }
}

uintptr_t RitualScanner::FindPanel(uintptr_t from, const RitualWindow& w) {
    const float c = w.cellSize;
    uintptr_t a = m_ctx->Ui.Read(from).ParentAddress;
    uintptr_t third = 0;  // fallback: the third ancestor of the button
    for (int i = 0; i < 14 && a; ++i) {
        if (i == 2) third = a;
        ScreenRect r;
        if (RectOf(m_ctx, a, r) && r.x <= w.gridX + 0.25f * c && r.Right() >= w.gridX + w.GridW() - 0.25f * c &&
            r.y <= w.gridY + 0.25f * c && r.Bottom() >= w.gridY + w.GridH() - 0.25f * c)
            return a;
        a = m_ctx->Ui.Read(a).ParentAddress;
    }
    return third;
}

// The text a button shows: its own, else its first child label's. PoE2 1.0's tribute_button
// holds none itself; its child label reads "Offer Tribute to the King" / "Defer Item".
std::string RitualScanner::LabelOf(uintptr_t button) {
    std::string own = m_ctx->Ui.GetText(button);
    if (!own.empty()) return own;
    std::vector<std::string> texts;
    const std::vector<uintptr_t> kids = m_ctx->Ui.GetChildren(button);
    for (size_t i = 0; i < kids.size() && i < 4; ++i)
        if (kids[i]) texts.push_back(m_ctx->Ui.GetText(kids[i]));
    return ButtonLabel(std::move(own), texts);
}

// Host 365+: the bottom button by the game's control name (kBottomButtonName), the same in
// every client language: in the remembered window first, else (allowFull) the whole UI tree.
// Its label (LabelOf) still says whether defer mode is on; a name-found button is never
// provisional.
bool RitualScanner::LocateByName(const RitualWindow& w, ScanSnapshot& s, bool allowFull) {
    if (!m_ctx->Ui.HasFindElements()) return false;
    auto search = [&](uintptr_t root, int depth) {
        const std::vector<uintptr_t> found = m_ctx->Ui.FindElements(
            root, kBottomButtonName, PluginSDK::UiMatchKind::ControlName, depth, true, kNameMatches);
        for (const uintptr_t addr : found) {
            ScreenRect r;
            if (!RectOf(m_ctx, addr, r) || !BottomButtonPlausible(r, w)) continue;  // another window's
            std::string text = LabelOf(addr);
            const BottomMode mode = NamedBottomMode(true, text, m_deferText);
            if (mode == BottomMode::None) continue;
            m_cached.bottom = addr;
            m_cached.bottomByPlace = false;
            m_cached.bottomByName = true;
            m_cached.panel = m_ctx->Ui.Read(addr).ParentAddress;  // the Favours window
            s.bottomFound = true;
            s.bottom = mode;
            s.bottomText = std::move(text);
            s.bottomRect = r;
            s.buttonPollSeq = ++m_buttonSeq;
            s.buttonPolledMs = NowMs();
            return true;
        }
        return false;
    };
    if (m_cached.panel && search(m_cached.panel, kNamePanelDepth)) return true;
    return allowFull && search(0, kNameTreeDepth);
}

// Host 365+: the bottom button the game hides inside the shown Favours window (outside defer
// mode in some PoE2 1.0 windows, live 2026-12-16: only the hourglass is shown, wearing a
// padlock). A visible search never sees it, so the window is taken from the remembered panel or
// the hourglass found by its name, and the button is looked for there with hidden elements
// included. Found: BottomMode::Hidden (defer mode off), which the click sequence answers by
// switching defer mode on, as for Offer Tribute.
bool RitualScanner::LocateHidden(const RitualWindow& w, ScanSnapshot& s, bool allowFull) {
    if (!m_ctx->Ui.HasFindElements()) return false;
    uintptr_t window = m_cached.panel && VisibleChain(m_ctx, m_cached.panel) ? m_cached.panel : 0;
    if (!window && allowFull) {
        const std::vector<uintptr_t> toggles = m_ctx->Ui.FindElements(
            0, kDeferToggleName, PluginSDK::UiMatchKind::ControlName, kNameTreeDepth, true, kNameMatches);
        for (const uintptr_t addr : toggles) {
            ScreenRect r;
            if (!RectOf(m_ctx, addr, r) || !NamedTogglePlausible(r, w)) continue;  // another window's
            window = m_ctx->Ui.Read(addr).ParentAddress;
            m_cached.toggle = addr;
            m_cached.toggleByName = true;
            s.toggleFound = true;
            s.toggleRect = r;
            break;
        }
    }
    if (!window) return false;
    const std::vector<uintptr_t> named = m_ctx->Ui.FindElements(
        window, kBottomButtonName, PluginSDK::UiMatchKind::ControlName, kNamePanelDepth, false, kNameMatches);
    for (const uintptr_t addr : named) {
        const PluginSDK::UiElement el = m_ctx->Ui.Read(addr);
        // A shown one is LocateByName's; one whose own window is hidden is no open window's.
        if (!el.Valid || el.IsVisible || !VisibleChain(m_ctx, el.ParentAddress)) continue;
        m_cached.bottom = addr;
        m_cached.bottomByPlace = false;
        m_cached.bottomByName = true;
        m_cached.panel = el.ParentAddress;  // the Favours window
        s.bottomFound = true;
        s.bottom = NamedBottomMode(false, {}, m_deferText);
        s.bottomText.clear();
        s.bottomRect = {};
        s.buttonPollSeq = ++m_buttonSeq;
        s.buttonPolledMs = NowMs();
        return true;
    }
    return false;
}

// Host 365+: the hourglass by the game's control name (kDeferToggleName) in the Favours window.
bool RitualScanner::FindToggleByName(uintptr_t window, const RitualWindow& w, ScanSnapshot& s) {
    if (!window || !m_ctx->Ui.HasFindElements()) return false;
    const std::vector<uintptr_t> found = m_ctx->Ui.FindElements(
        window, kDeferToggleName, PluginSDK::UiMatchKind::ControlName, kNamePanelDepth, true, kNameMatches);
    for (const uintptr_t addr : found) {
        ScreenRect r;
        if (!RectOf(m_ctx, addr, r) || !NamedTogglePlausible(r, w)) continue;
        m_cached.toggle = addr;
        m_cached.toggleByName = true;
        s.toggleFound = true;
        s.toggleRect = r;
        return true;
    }
    return false;
}

// The hourglass by its shape: a textless icon around the panel. Searches `level` (the panel that
// holds the grid), then up to two levels above it, and remembers the level it was in.
void RitualScanner::FindToggleByShape(uintptr_t level, const RitualWindow& w, ScanSnapshot& s, int& visited) {
    for (int up = 0; up < 3 && level && !s.toggleFound; ++up) {
        std::vector<UiCandidate> leaves;
        int v = 0;
        Walk(level, kPanelWalkBudget, true, leaves, v);
        visited += v;
        leaves.erase(std::remove_if(leaves.begin(), leaves.end(),
                                    [](const UiCandidate& c) { return !c.text.empty() || c.childCount != 0; }),
                     leaves.end());
        FillRects(leaves);
        if (auto t = PickDeferToggle(leaves, w)) {
            m_cached.toggle = t->addr;
            m_cached.toggleByName = false;
            m_cached.panel = level;
            s.toggleFound = true;
            s.toggleRect = t->rect;
            return;
        }
        level = m_ctx->Ui.Read(level).ParentAddress;
    }
}

void RitualScanner::Locate(const RitualWindow& w, ScanSnapshot& s, bool allowFull) {
    const int64_t t0 = NowMs();
    int visited = 0;
    std::vector<UiCandidate> cands;

    // 1. The bottom button: by its control name when the host can search by it; else by its
    //    text, inside the remembered panel when there is one, else the whole UI tree (once per
    //    opening of the window, then the panel is remembered).
    const bool panelOk = m_cached.panel && VisibleChain(m_ctx, m_cached.panel);
    if (!panelOk) m_cached.panel = 0;
    auto findBottom = [&](uintptr_t root, int budget) {
        cands.clear();
        Walk(root, budget, false, cands, visited);
        std::vector<UiCandidate> texted;
        for (const auto& c : cands)
            if (!c.text.empty() && (!m_deferText.empty() || ClassifyBottomText(c.text) != BottomMode::None))
                texted.push_back(c);
        FillRects(texted);
        return PickBottomButton(texted, w, m_deferText);
    };
    bool found = LocateByName(w, s, allowFull) || LocateHidden(w, s, allowFull);
    if (!found) {
        // The texts are read during the walks: the read is as old as their start.
        const int64_t readAt = NowMs();
        BottomPick bottom;
        if (m_cached.panel) bottom = findBottom(m_cached.panel, kPanelWalkBudget);
        if (!bottom.element) {
            // The remembered panel no longer holds the button: forget it, so the quick
            // panel lookup runs once per loss and the next search covers the whole tree.
            m_cached.panel = 0;
            if (allowFull) bottom = findBottom(m_ctx->Ui.GetGameUiRoot(), kFullWalkBudget);
        }
        if (bottom.element) {
            found = true;
            m_cached.bottom = bottom.element->addr;
            m_cached.bottomByPlace = bottom.byPlace;
            m_cached.bottomByName = false;  // a label found by its text
            if (!m_cached.panel) m_cached.panel = FindPanel(bottom.element->addr, w);
            s.bottomFound = true;
            s.bottom = bottom.mode;
            s.bottomText = bottom.element->text;
            s.bottomRect = bottom.element->rect;
            s.buttonPollSeq = ++m_buttonSeq;
            s.buttonPolledMs = readAt;
        }
    }

    if (found) {
        // 2. The hourglass: by its control name in the window, else by its shape.
        if (!s.toggleFound && !FindToggleByName(m_cached.panel, w, s)) FindToggleByShape(m_cached.panel, w, s, visited);
        s.note = s.toggleFound ? LocText() : LocText(Loc::Key("note_no_hourglass"));
    } else {
        s.bottomFound = false;
        s.bottom = BottomMode::None;
        s.bottomText.clear();
        s.note = Loc::Key("note_buttons_unknown");
    }
    s.lastWalkNodes = visited;
    s.lastWalkMs = static_cast<float>(NowMs() - t0);
    s.walks = ++m_walkCount;
}

void RitualScanner::Publish(ScanSnapshot s) {
    s.seq = ++m_seq;
    s.takenMs = NowMs();
    auto p = std::make_shared<const ScanSnapshot>(std::move(s));
    std::lock_guard<std::mutex> lk(m_pubMutex);
    m_latest = std::move(p);
}

void RitualScanner::RefreshDeferText() {
    const uint64_t revision = m_ctx->Lang.GameLanguage().revision;
    if (revision == m_deferTextRevision && !m_deferText.empty()) return;
    m_deferTextRevision = revision;
    m_deferText = m_ctx->Lang.GameString("RitualRewardWindowPrepayButton");
}

std::string RitualScanner::EnglishNameOf(const PluginSDK::InventoryItem& item, const std::string& shown) {
    if (!item.Address || !m_ctx->Prices.CanLookupByItem()) return {};
    if (const std::string* known = m_englishNames.Find(item.Address, item.Path, shown)) return *known;
    std::string english;
    m_ctx->Prices.LookupPriceByItem(item.Address, &english);
    // "" (the host could not name it yet) is not kept: the next read asks again.
    m_englishNames.Store(item.Address, item.Path, shown, english);
    return english;
}

// Whether the item is a unique with a name of its own, which alone may take a unique item's price.
// The snapshot's Rarity is always 0 and its UniqueName is no proof: an identified rare has one too
// (its random two-word name).
bool RitualScanner::IsNamedUnique(const PluginSDK::InventoryItem& item, const std::string& englishName) const {
    // Without a name of its own it could only take its base's price, which is the dearest unique's
    // on that base: a guess no tribute is spent on.
    if (item.UniqueName.empty()) return false;
    // The host names a unique by its own name and any other item by its base type.
    if (!englishName.empty()) return NameKey(englishName) == NameKey(item.UniqueName);
    // An older host, or an item it could not name yet: the rarity on the item. 0 (it could not be
    // read) is no unique for now; the next read asks again.
    return item.Address != 0 && m_ctx->Inventory.ReadItemRarity(item.Address) == 3;
}

void RitualScanner::MaybeRebuildCatalog() {
    const uint64_t fp = PricesFingerprint(m_ctx);
    {
        std::lock_guard<std::mutex> lk(m_pubMutex);
        if (m_catalog && m_catalog->fingerprint == fp) return;
    }
    auto built = CatalogPrices::Build(m_ctx, fp);
    std::lock_guard<std::mutex> lk(m_pubMutex);
    m_catalog = std::move(built);
}

void RitualScanner::WriteDumpNow(const std::filesystem::path& file) {
    std::string s = "Ritual Helper discovery dump\r\n\r\n";
    char line[512];

    s += "=== Favours window (inventory 10001) ===\r\n";
    const PluginSDK::Inventory inv = m_ctx->Inventory.Get(kRitualShopInventoryId);
    std::snprintf(line, sizeof(line), "id=%d boxes=%dx%d gridValid=%d grid=%.0f,%.0f cell=%.1f items=%zu\r\n",
                  inv.InventoryId, inv.TotalBoxesX, inv.TotalBoxesY, inv.Grid.Valid ? 1 : 0, inv.Grid.GridScreenX,
                  inv.Grid.GridScreenY, inv.Grid.CellSize, inv.Items.size());
    s += line;
    int n = 0;
    for (const auto& it : inv.Items) {
        if (++n > 120) { s += "  ...\r\n"; break; }
        std::snprintf(line, sizeof(line), "  slot=%d,%d size=%dx%d stack=%d rarity=%d base='%s' unique='%s' screen=%s\r\n",
                      it.SlotX, it.SlotY, it.Width, it.Height, it.StackCount, it.Rarity, it.BaseTypeName.c_str(),
                      it.UniqueName.c_str(), it.ScreenValid ? "ok" : "none");
        s += line;
    }

    RitualWindow w;
    const bool open = ReadWindow(w);
    std::vector<UiCandidate> all;
    int visited = 0;
    Walk(m_ctx->Ui.GetGameUiRoot(), kFullWalkBudget, true, all, visited);
    std::snprintf(line, sizeof(line), "\r\n=== UI walk: %d nodes visited, %zu kept ===\r\n", visited, all.size());
    s += line;

    static const char* const kWords[] = {"ritual", "tribute", "defer", "reroll", "favour", "favor", "offer"};
    std::vector<UiCandidate> hits;
    for (const auto& c : all) {
        for (const char* k : kWords)
            if (ContainsCI(c.text, k)) { hits.push_back(c); break; }
    }
    FillRects(hits);
    s += "--- elements with ritual words ---\r\n";
    for (size_t i = 0; i < hits.size() && i < 120; ++i) {
        const auto& c = hits[i];
        const std::string name = m_ctx->Ui.GetControlName(c.addr);
        std::snprintf(line, sizeof(line), "kids=%d rect=%.0f,%.0f %.0fx%.0f name='%s' text='%s'\r\n", c.childCount,
                      c.rect.x, c.rect.y, c.rect.w, c.rect.h, name.c_str(), c.text.c_str());
        s += line;
    }
    if (hits.empty()) s += "(none)\r\n";

    s += "\r\n--- the window's buttons by control name ---\r\n";
    if (!m_ctx->Ui.HasFindElements()) {
        s += "(this POEFixer cannot search by control name)\r\n";
    } else {
        for (const char* wanted : {kBottomButtonName, kDeferToggleName}) {
            const std::vector<uintptr_t> named = m_ctx->Ui.FindElements(
                0, wanted, PluginSDK::UiMatchKind::ControlName, kNameTreeDepth, true, kNameMatches);
            if (named.empty()) {
                std::snprintf(line, sizeof(line), "%s: not found\r\n", wanted);
                s += line;
            }
            for (const uintptr_t addr : named) {
                ScreenRect r;
                RectOf(m_ctx, addr, r);
                const std::string text = LabelOf(addr);
                std::snprintf(line, sizeof(line), "%s: kids=%d rect=%.0f,%.0f %.0fx%.0f label='%s'\r\n", wanted,
                              m_ctx->Ui.Read(addr).ChildCount, r.x, r.y, r.w, r.h, text.c_str());
                s += line;
            }
        }
        // A bottom button the game hides (outside defer mode in some 1.0 windows) is not in the
        // visible search above: the hourglass's window, hidden elements included.
        for (const uintptr_t toggle : m_ctx->Ui.FindElements(0, kDeferToggleName, PluginSDK::UiMatchKind::ControlName,
                                                             kNameTreeDepth, true, kNameMatches)) {
            const uintptr_t window = m_ctx->Ui.Read(toggle).ParentAddress;
            const std::vector<uintptr_t> inWindow = m_ctx->Ui.FindElements(
                window, kBottomButtonName, PluginSDK::UiMatchKind::ControlName, kNamePanelDepth, false, kNameMatches);
            for (const uintptr_t addr : inWindow) {
                std::snprintf(line, sizeof(line), "%s in the hourglass's window (hidden ones included): shown=%d label='%s'\r\n",
                              kBottomButtonName, m_ctx->Ui.Read(addr).IsVisible ? 1 : 0, LabelOf(addr).c_str());
                s += line;
            }
        }
    }

    if (open) {
        const float c = w.cellSize;
        const ScreenRect region{w.gridX - 3.f * c, w.gridY - 7.f * c, w.GridW() + 6.f * c, w.GridH() + 14.f * c};
        std::vector<UiCandidate> around;
        for (const auto& e : all)
            if (e.text.empty() || e.childCount == 0) around.push_back(e);
        FillRects(around);
        s += "\r\n--- elements around the reward grid ---\r\n";
        int shown = 0;
        for (const auto& e : around) {
            if (e.rect.w <= 0.f || e.rect.h <= 0.f || !region.Contains(e.rect.CenterX(), e.rect.CenterY())) continue;
            if (++shown > 300) { s += "(more truncated)\r\n"; break; }
            const bool toggleLike = DeferTogglePlausible(e, w);
            const std::string name = m_ctx->Ui.GetControlName(e.addr);
            std::snprintf(line, sizeof(line), "kids=%d rect=%.0f,%.0f %.0fx%.0f%s name='%s' text='%s'\r\n",
                          e.childCount, e.rect.x, e.rect.y, e.rect.w, e.rect.h, toggleLike ? " [hourglass?]" : "",
                          name.c_str(), e.text.c_str());
            s += line;
        }
        if (shown == 0) s += "(none)\r\n";
    }

    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    const std::string where = PathToUtf8(file);
    const bool saved = FileIO::AtomicWrite(file, s);
    // The log stays English; the settings tab shows the outcome in the program language.
    if (m_ctx) m_ctx->Log.Info(((saved ? "[Ritual Helper] Saved to " : "[Ritual Helper] Could not write ") + where).c_str());
    LocText result(saved ? Loc::Key("dump_saved") : Loc::Key("dump_failed"), { { "path", where } });
    std::lock_guard<std::mutex> lk(m_pubMutex);
    m_dumpResult = std::move(result);
}

}  // namespace RitualHelper
