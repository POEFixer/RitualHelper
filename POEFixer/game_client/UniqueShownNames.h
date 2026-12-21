#pragma once
// UniqueShownNames.h - the English name the game shows for a unique whose internal name is another
// one. Words.dat keeps both for every unique: `Text` (internal, English in every game language, the
// one GameData::ModHelper::ReadUniqueName reads) and `Text2` (shown, translated). The prices know
// the English shown name, and the two differ for a few uniques ("Sekhema's Resolve Cold" is
// Eshtera's Path), so without this no plugin finds their price once they are identified.
// Rows: tools/gen_unique_shown_names.py (--check after a game patch).
// Gate: tools/inventory_reader_test (TestUniqueShownNames).

#include <algorithm>
#include <iterator>
#include <string_view>

namespace GameData::UniqueShownNames {

struct Row {
    std::string_view internal;   // Words.Text, UTF-8
    std::string_view shown;      // the English table's Words.Text2, UTF-8
};

inline constexpr Row kRows[] = {
#include "UniqueShownNames.generated.h"
};

inline constexpr bool ByInternal(const Row& a, const Row& b) { return a.internal < b.internal; }
static_assert(std::is_sorted(std::begin(kRows), std::end(kRows), ByInternal), "Of searches the rows by internal name");

// The shown name of a unique's internal name; `internal` itself when the game shows it as it is.
inline std::string_view Of(std::string_view internal) {
    const auto row = std::lower_bound(std::begin(kRows), std::end(kRows), Row{internal, {}}, ByInternal);
    return row != std::end(kRows) && row->internal == internal ? row->shown : internal;
}

}  // namespace GameData::UniqueShownNames
