// Ritual Helper - decides which rewards of the open Favours window to defer.
// Pure logic: prices arrive through a callback, so the rules can be tested alone.
// Copyright (C) Omer Faruk ARPA and POEFixer contributors. Licensed under GPL-3.0 (see LICENSE).
#pragma once

#include "RitualTypes.h"
#include "Text.h"
#include "ValueUnit.h"

#include <algorithm>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace RitualHelper {

// One price answer for a name (per single item, not per stack).
struct PriceInfo : ItemValue {
    bool found = false;
    bool uniqueCategory = false;  // the price belongs to a unique item
};

struct DeferRules {
    const std::unordered_set<std::string>* selectedKeys = nullptr;  // NameKey()s
    double    minValue = 0.0;  // 0 = value rule off
    ValueUnit unit = kDefaultValueUnit;
};

// An orb's own price wobbles around 1 of its currency (a Chaos Orb is 0.9996 to 1.0006 chaos), so
// a stack of ten counts for a minimum value of 10 all the same.
inline constexpr double kPriceNoise = 0.001;

struct DeferMatch {
    size_t reward = 0;          // index into RitualWindow::rewards
    bool   selected = false;    // ticked in the item list
    bool   byValue = false;     // reached the minimum value
    bool   priced = false;
    ItemValue total;            // the whole stack
};

// The base item of an unrevealed reward ("Hidden Item"): the same path in every game language.
inline constexpr std::string_view kHiddenItemPathPrefix = "Metadata/Items/MicrotransactionCurrency/HiddenItem";

// Unrevealed rewards cannot be identified; spending tribute on them blindly is the
// player's call, so they are never deferred automatically. The English name is the fallback
// for a reward read without a path.
inline bool IsHiddenReward(const RitualReward& r) {
    if (r.path.rfind(kHiddenItemPathPrefix, 0) == 0) return true;
    return r.name.empty() || r.name == "Hidden Item";
}

// Whether the player ticked this reward (`keys`: NameKey()s of the ticked names): under its
// English identity name, the item list's, or under the name the game shows (a tick made in the
// open Favours window by 1.5.8, which stored the game's name on a non-English client).
inline bool IsRewardTicked(const RitualReward& r, const std::unordered_set<std::string>& keys) {
    if (keys.count(NameKey(IdentityName(r))) != 0) return true;
    return !r.englishName.empty() && keys.count(NameKey(r.name)) != 0;
}

// A price usable for this reward: a unique-item price only for a unique reward (the price
// service answers a base type with the price of a unique on that base).
inline PriceInfo UsablePrice(const RitualReward& r, const PriceInfo& p) {
    if (!p.found) return {};
    if (p.uniqueCategory && !r.unique) return {};
    return p;
}

// The same for a name alone, a tick in the item list: a unique-item price only for a name the list
// has under a unique section (`uniqueKeys`: their NameKey()s).
inline PriceInfo UsablePrice(const std::string& name, const std::unordered_set<std::string>& uniqueKeys, const PriceInfo& p) {
    if (!p.found) return {};
    if (p.uniqueCategory && uniqueKeys.count(NameKey(name)) == 0) return {};
    return p;
}

template <class PriceFn>
std::vector<DeferMatch> MatchDeferItems(const RitualWindow& win, const DeferRules& rules, PriceFn&& priceOf) {
    std::vector<DeferMatch> out;
    for (size_t i = 0; i < win.rewards.size(); ++i) {
        const RitualReward& r = win.rewards[i];
        if (IsHiddenReward(r)) continue;

        DeferMatch m;
        m.reward = i;
        const std::string& identity = IdentityName(r);
        m.selected = rules.selectedKeys && IsRewardTicked(r, *rules.selectedKeys);

        const PriceInfo p = UsablePrice(r, priceOf(identity));
        const double stack = r.stack > 1 ? static_cast<double>(r.stack) : 1.0;
        if (p.found) {
            m.priced = true;
            m.total = p.Times(stack);
        }
        if (rules.minValue > 0.0 && m.priced) {
            const double v = m.total.In(rules.unit);
            m.byValue = v > 0.0 && v >= rules.minValue * (1.0 - kPriceNoise);
        }
        if (m.selected || m.byValue) out.push_back(m);
    }
    return out;
}

// The order a run selects the rewards in. The game takes each reward's fee from the Tribute as it is
// selected and refuses the ones the rest does not cover, so the most valuable come first: ticked ones
// without a price (nothing else says what they are worth), then by the price of the stack; equal ones
// as they lie in the grid, row by row.
inline void SortForDefer(std::vector<DeferMatch>& matches, const RitualWindow& win) {
    std::sort(matches.begin(), matches.end(), [&](const DeferMatch& a, const DeferMatch& b) {
        if (a.priced != b.priced) return !a.priced;
        if (a.total.chaos != b.total.chaos) return a.total.chaos > b.total.chaos;
        const RitualReward& ra = win.rewards[a.reward];
        const RitualReward& rb = win.rewards[b.reward];
        return ra.slotY != rb.slotY ? ra.slotY < rb.slotY : ra.slotX < rb.slotX;
    });
}

}  // namespace RitualHelper
