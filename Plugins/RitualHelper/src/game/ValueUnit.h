// Ritual Helper - the currencies a price is compared and shown in.
// Pure logic, no plugin or ImGui dependency.
// Copyright (C) Omer Faruk ARPA and POEFixer contributors. Licensed under GPL-3.0 (see LICENSE).
#pragma once

#include <cstdio>
#include <string>

namespace RitualHelper {

// The numbers are saved in config/settings.json: a new currency gets the next one.
enum class ValueUnit : int { Exalted = 0, Divine = 1, Chaos = 2 };

inline constexpr ValueUnit kDefaultValueUnit = ValueUnit::Chaos;
inline constexpr ValueUnit kValueUnits[] = {ValueUnit::Chaos, ValueUnit::Exalted, ValueUnit::Divine};  // as listed

// One price in every currency. The price service keeps prices in chaos and converts them; without a
// rate for a currency its amount is 0.
struct ItemValue {
    double chaos = 0.0;
    double exalt = 0.0;
    double divine = 0.0;

    double In(ValueUnit unit) const {
        switch (unit) {
            case ValueUnit::Exalted: return exalt;
            case ValueUnit::Divine:  return divine;
            case ValueUnit::Chaos:   break;
        }
        return chaos;
    }

    ItemValue Times(double count) const { return {chaos * count, exalt * count, divine * count}; }

    // The currency to show it in: `wanted`, or the first one it has an amount in. A price too small
    // for Divine is shown in Chaos, not as "0.00".
    ValueUnit ShownIn(ValueUnit wanted) const {
        if (wanted == ValueUnit::Divine && divine < 0.005 && chaos > 0.0) return ValueUnit::Chaos;
        if (In(wanted) > 0.0) return wanted;
        for (const ValueUnit unit : kValueUnits)
            if (In(unit) > 0.0) return unit;
        return wanted;
    }
};

// The currency that says how much an amount in `unit`, worth `divine` Divine Orbs, is: Divine from
// one up, the other small currency below that.
inline ValueUnit EquivalentUnit(ValueUnit unit, double divine) {
    if (unit == ValueUnit::Divine) return ValueUnit::Exalted;
    if (divine >= 1.0) return ValueUnit::Divine;
    return unit == ValueUnit::Chaos ? ValueUnit::Exalted : ValueUnit::Chaos;
}

// The amount as a label writes it: as many digits as the currency's worth calls for (an Exalted
// Orb is a small fraction of a Chaos Orb).
inline std::string AmountText(ValueUnit unit, double amount) {
    int digits = 2;
    if (unit == ValueUnit::Exalted) digits = amount >= 10.0 ? 0 : (amount >= 1.0 ? 1 : 2);
    else if (amount >= 10.0) digits = amount >= 100.0 ? 0 : 1;
    else if (unit == ValueUnit::Chaos && amount < 0.1) digits = 3;
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.*f", digits, amount);
    return buf;
}

}  // namespace RitualHelper
