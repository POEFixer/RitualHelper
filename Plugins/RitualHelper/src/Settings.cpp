// Ritual Helper - settings file.
// Copyright (C) Omer Faruk ARPA and POEFixer contributors. Licensed under GPL-3.0 (see LICENSE).
#include "Settings.h"

#include "data/ItemCatalog.h"
#include "game/Text.h"
#include "input/PressTrackers.h"

#include "../lib/nlohmann/json.hpp"
#include "../../../POEFixer/core/FileIO.h"
#include "../../../POEFixer/game_client/UniqueShownNames.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <system_error>
#include <unordered_set>

namespace RitualHelper {

namespace {

using json = nlohmann::json;

constexpr int kSettingsVersion = 3;   // below 3 the default currency was Exalted, now it is Chaos (Load)

// A tick saved under a name the item list no longer has, because the game renamed the unique
// ("Kingsguard" is The Biting Gale since Path of Exile 2 1.0): its name now. A name the list has
// stays as it is, also when a renamed unique shares it (the fragment "Deadly Fate").
std::string CurrentTickName(std::string name) {
    const std::string_view shown = GameData::UniqueShownNames::Of(name);
    if (shown == name) return name;
    for (const CatalogEntry& entry : kItemCatalog)
        if (name == entry.name) return name;
    return std::string(shown);
}

// Type-checked reads: json::value() throws on a type mismatch, these never do.
bool ReadBool(const json& j, const char* key, bool& out) {
    auto it = j.find(key);
    if (it == j.end() || !it->is_boolean()) return false;
    out = it->get<bool>();
    return true;
}

bool ReadNumber(const json& j, const char* key, double& out) {
    auto it = j.find(key);
    if (it == j.end() || !it->is_number()) return false;
    const double v = it->get<double>();
    if (!std::isfinite(v)) return false;
    out = v;
    return true;
}

void ReadInt(const json& j, const char* key, int& out, int lo, int hi) {
    double v = 0.0;
    if (ReadNumber(j, key, v)) out = std::clamp(static_cast<int>(std::lround(std::clamp(v, -1e9, 1e9))), lo, hi);
}

// A number that names no currency leaves `out` as it is.
void ReadUnit(const json& j, const char* key, ValueUnit& out) {
    double v = 0.0;
    if (!ReadNumber(j, key, v)) return;
    for (const ValueUnit unit : kValueUnits)
        if (v == static_cast<int>(unit)) out = unit;
}

// Renames the file that could not be read to settings.json.unreadable, so a new one replaces nothing. False while it
// is still there: then nothing may be written.
bool MoveAside(const std::filesystem::path& file) {
    std::filesystem::path aside = file;
    aside += L".unreadable";
    if (::MoveFileExW(file.c_str(), aside.c_str(), MOVEFILE_REPLACE_EXISTING)) return true;
    const DWORD error = ::GetLastError();
    return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
}

}  // namespace

std::filesystem::path Settings::FilePath(const std::filesystem::path& pluginDir) {
    return pluginDir / L"config" / L"settings.json";
}

LoadResult Settings::Load(const std::filesystem::path& pluginDir) {
    LoadResult result = LoadResult::Missing;
    m_failedReads = 0;
    try {
        const auto path = FilePath(pluginDir);
        // The defaults count as already written, so Save() writes nothing until a setting changes.
        const auto unreadable = [&] {
            m_failedReads = 1;
            m_lastWritten = ToText();
            return LoadResult::Unreadable;
        };
        std::error_code ec;
        if (!std::filesystem::exists(path, ec)) {
            // Missing is a first start; an error asking (no access) may hide a real file.
            return ec ? unreadable() : result;
        }
        std::ifstream in(path, std::ios::binary);
        if (!in.is_open()) return unreadable();   // locked by another program, no access
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        const bool readOk = !in.bad();
        in.close();
        if (!readOk) return unreadable();
        const json j = json::parse(text, nullptr, false);
        if (j.is_discarded() || !j.is_object()) {
            result = LoadResult::Unparsable;
            KeepUnusableFile(path);
            return result;
        }
        result = LoadResult::Loaded;

        ReadBool(j, "show_overlay", showOverlay);
        ReadBool(j, "show_values", showValues);
        if (auto it = j.find("highlight_color"); it != j.end() && it->is_array() && it->size() == 4) {
            float c[4] = {};
            bool ok = true;
            for (size_t i = 0; i < 4 && ok; ++i) {
                ok = (*it)[i].is_number();
                if (ok) c[i] = std::clamp((*it)[i].get<float>(), 0.0f, 1.0f);
            }
            if (ok) std::copy(std::begin(c), std::end(c), highlight);
        }
        ReadInt(j, "scan_interval_ms", scanIntervalMs, kScanIntervalMinMs, kScanIntervalMaxMs);

        // A file below version 3 that names no currency means Exalted.
        double version = 0.0;
        const bool exaltedDefault = !ReadNumber(j, "settings_version", version) || version < 3;
        if (exaltedDefault) minValueUnit = priceDisplayUnit = ValueUnit::Exalted;
        double mv = 0.0;
        if (ReadNumber(j, "min_value", mv) || ReadNumber(j, "min_value_exalted", mv))  // 1.0 spelling
            minValue = std::clamp(mv, 0.0, kMinValueMax);
        ReadUnit(j, "min_value_unit", minValueUnit);
        ReadUnit(j, "price_display_unit", priceDisplayUnit);
        // Value settings nobody touched follow the new default; a minimum value or a currency the
        // player set stays ("5 Exalted" must not become "5 Chaos").
        if (exaltedDefault && minValue == 0.0 && minValueUnit == ValueUnit::Exalted && priceDisplayUnit == ValueUnit::Exalted)
            minValueUnit = priceDisplayUnit = kDefaultValueUnit;
        ReadInt(j, "click_pause_ms", clickPauseMs, kClickPauseMinMs, kClickPauseMaxMs);
        double key = 0.0;
        if (ReadNumber(j, "defer_key", key) && key >= 0.0 && key <= 255.0 && IsAllowedHotkey(static_cast<int>(key)))
            deferKey = static_cast<int>(key);
        ReadBool(j, "auto_defer", autoDefer);

        ReadBool(j, "dry_run", dryRun);
        if (!ReadBool(j, "show_scan_status", showScanStatus))
            ReadBool(j, "debug_mode", showScanStatus);  // 1.5.4 "Debug mode" drew the status line

        if (auto it = j.find("selected_items"); it != j.end() && it->is_array()) {
            selectedItems.clear();
            std::unordered_set<std::string> seen;
            for (const auto& e : *it) {
                if (!e.is_string()) continue;
                std::string s = CurrentTickName(e.get<std::string>());
                if (s.empty() || s.size() > kMaxNameBytes || selectedItems.size() >= kMaxSelected) continue;
                if (seen.insert(NameKey(s)).second) selectedItems.push_back(std::move(s));
            }
        }
        // The 1.5.4 keys "enabled", "league" and "price_refresh_minutes" are ignored: the plugin
        // switch, the Settings > Prices league and its refresh stand for them.
    } catch (...) {
        // Keep whatever was read; defaults for the rest.
    }
    return result;
}

LoadResult Settings::ReadAgain(const std::filesystem::path& pluginDir) {
    Settings again;
    const LoadResult result = again.Load(pluginDir);
    if (result == LoadResult::Loaded) *this = std::move(again);
    else m_failedReads = result == LoadResult::Unreadable ? m_failedReads + 1 : 0;   // gone, or no JSON and copied
    return result;
}

// The file is no JSON: keep a copy for the player and count the defaults as already
// written, so Save() leaves the file alone until a setting changes.
void Settings::KeepUnusableFile(const std::filesystem::path& path) {
    try {
        std::error_code ec;
        auto corrupt = path;
        corrupt += L".corrupt";
        std::filesystem::copy_file(path, corrupt, std::filesystem::copy_options::overwrite_existing, ec);
        m_lastWritten = ToText();
    } catch (...) {
    }
}

std::string Settings::ToText() const {
    json j;
    j["settings_version"] = kSettingsVersion;
    j["show_overlay"] = showOverlay;
    j["show_values"] = showValues;
    j["highlight_color"] = {highlight[0], highlight[1], highlight[2], highlight[3]};
    j["scan_interval_ms"] = scanIntervalMs;
    j["selected_items"] = selectedItems;
    j["min_value"] = minValue;
    j["min_value_unit"] = static_cast<int>(minValueUnit);
    j["price_display_unit"] = static_cast<int>(priceDisplayUnit);
    j["click_pause_ms"] = clickPauseMs;
    j["defer_key"] = deferKey;
    j["auto_defer"] = autoDefer;
    j["dry_run"] = dryRun;
    j["show_scan_status"] = showScanStatus;
    return j.dump(2, ' ', false, json::error_handler_t::replace);
}

bool Settings::Save(const std::filesystem::path& pluginDir) {
    try {
        const std::string text = ToText();
        if (text == m_lastWritten) return true;

        std::error_code ec;
        const auto path = FilePath(pluginDir);
        if (FileUnread() && (!MayWrite() || !MoveAside(path))) return false;
        std::filesystem::create_directories(path.parent_path(), ec);
        if (!FileIO::AtomicWrite(path, text)) return false;
        m_lastWritten = text;
        m_failedReads = 0;
        return true;
    } catch (...) {
        return false;
    }
}

void Settings::Select(const std::string& name, bool on) {
    const std::string key = NameKey(name);
    if (key.empty() || name.size() > kMaxNameBytes) return;
    auto it = std::find_if(selectedItems.begin(), selectedItems.end(),
                           [&](const std::string& s) { return NameKey(s) == key; });
    if (on && it == selectedItems.end() && selectedItems.size() < kMaxSelected) selectedItems.push_back(name);
    if (!on && it != selectedItems.end()) selectedItems.erase(it);
}

void Settings::SelectReward(const std::string& english, const std::string& shown, bool on) {
    Select(english, on);
    if (!on) Select(shown, false);
}

}  // namespace RitualHelper
