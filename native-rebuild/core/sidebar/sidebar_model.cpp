#include "core/sidebar/sidebar_model.h"
#include "vendor/nlohmann/json.hpp"
#include <algorithm>
#include <cctype>
#include <set>

namespace lume::sidebar {
namespace {

using Json = nlohmann::json;

bool InRange(int value, int low, int high) noexcept {
    return value >= low && value <= high;
}

std::string LowerAscii(std::string_view text) {
    std::string out(text);
    for (char& ch : out) {
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
    }
    return out;
}

bool ParseMaterial(const std::string& value, Material& out) noexcept {
    if (value == "liquid") { out = Material::Liquid; return true; }
    if (value == "frosted") { out = Material::Frosted; return true; }
    if (value == "acrylic") { out = Material::Acrylic; return true; }
    if (value == "none") { out = Material::None; return true; }
    return false;
}

}  // namespace

std::string EntryName(std::string_view normalizedPath) {
    std::string_view trimmed = normalizedPath;
    while (trimmed.size() > 3 && (trimmed.back() == '\\' || trimmed.back() == '/')) {
        trimmed.remove_suffix(1);
    }
    const auto slash = trimmed.find_last_of("\\/");
    std::string_view base = slash == std::string_view::npos ? trimmed : trimmed.substr(slash + 1);
    if (base.empty()) return std::string(normalizedPath);
    const auto dot = base.find_last_of('.');
    if (dot != std::string_view::npos && dot > 0) {
        const std::string ext = LowerAscii(base.substr(dot));
        if (ext == ".lnk" || ext == ".exe" || ext == ".url" || ext == ".bat" || ext == ".cmd") {
            base = base.substr(0, dot);
        }
    }
    return std::string(base);
}

bool Valid(const Preferences& prefs, const TextKey& pathKey) {
    if (!ValidMaterial(prefs.material)) return false;
    if (!InRange(prefs.iconScale, MinIconScale, MaxIconScale)) return false;
    if (!InRange(prefs.iconSpacing, MinIconSpacing, MaxIconSpacing)) return false;
    if (!InRange(prefs.panelWidth, MinPanelWidth, MaxPanelWidth)) return false;
    if (!InRange(prefs.topMargin, MinTopMargin, MaxTopMargin)) return false;
    if (!InRange(prefs.bottomMargin, MinBottomMargin, MaxBottomMargin)) return false;
    if (!InRange(prefs.leftMargin, MinLeftMargin, MaxLeftMargin)) return false;
    if (!InRange(prefs.triggerDelayMs, MinTriggerDelayMs, MaxTriggerDelayMs)) return false;
    if (prefs.screen < -1 || prefs.screen > 64) return false;
    if (prefs.items.size() > MaxItems) return false;
    std::set<std::string> seen;
    for (const auto& item : prefs.items) {
        const auto norm = organizer::NormalizeLocalPath(item);
        if (!norm || *norm != item) return false;
        const std::string key = pathKey ? pathKey(item) : LowerAscii(item);
        if (!seen.insert(key).second) return false;
    }
    return true;
}

bool Encode(const Preferences& prefs, std::string& output) {
    Json doc = Json::object();
    doc["version"] = 1;
    doc["enabled"] = prefs.enabled;
    doc["material"] = MaterialName(prefs.material);
    doc["iconScale"] = prefs.iconScale;
    doc["iconSpacing"] = prefs.iconSpacing;
    doc["panelWidth"] = prefs.panelWidth;
    doc["topMargin"] = prefs.topMargin;
    doc["bottomMargin"] = prefs.bottomMargin;
    doc["leftMargin"] = prefs.leftMargin;
    doc["triggerDelayMs"] = prefs.triggerDelayMs;
    doc["showNames"] = prefs.showNames;
    doc["screen"] = prefs.screen;
    doc["screenIdentity"] = prefs.screenIdentity;
    doc["items"] = prefs.items;
    output = doc.dump(2);
    return output.size() <= MaxPreferencesBytes;
}

bool Decode(const std::string& input, Preferences& output, const TextKey& pathKey) {
    if (input.size() > MaxPreferencesBytes) return false;
    const auto doc = Json::parse(input, nullptr, false);
    if (!doc.is_object()) return false;
    if (doc.contains("version") && (!doc["version"].is_number_integer() || doc["version"].get<int>() != 1)) {
        return false;
    }

    Preferences parsed{};
    auto readBool = [&](const char* key, bool& target) {
        if (!doc.contains(key)) return true;
        if (!doc[key].is_boolean()) return false;
        target = doc[key].get<bool>();
        return true;
    };
    auto readInt = [&](const char* key, int& target, int low, int high) {
        if (!doc.contains(key)) return true;
        if (!doc[key].is_number_integer()) return false;
        const int v = doc[key].get<int>();
        if (!InRange(v, low, high)) return false;
        target = v;
        return true;
    };

    if (!readBool("enabled", parsed.enabled)) return false;
    if (doc.contains("material")) {
        if (!doc["material"].is_string() || !ParseMaterial(doc["material"].get<std::string>(), parsed.material)) {
            return false;
        }
    }
    if (!readInt("iconScale", parsed.iconScale, MinIconScale, MaxIconScale)) return false;
    if (!readInt("iconSpacing", parsed.iconSpacing, MinIconSpacing, MaxIconSpacing)) return false;
    if (!readInt("panelWidth", parsed.panelWidth, MinPanelWidth, MaxPanelWidth)) return false;
    if (!readInt("topMargin", parsed.topMargin, MinTopMargin, MaxTopMargin)) return false;
    if (!readInt("bottomMargin", parsed.bottomMargin, MinBottomMargin, MaxBottomMargin)) return false;
    if (!readInt("leftMargin", parsed.leftMargin, MinLeftMargin, MaxLeftMargin)) return false;
    if (!readInt("triggerDelayMs", parsed.triggerDelayMs, MinTriggerDelayMs, MaxTriggerDelayMs)) return false;
    if (!readBool("showNames", parsed.showNames)) return false;
    if (!readInt("screen", parsed.screen, -1, 64)) return false;
    if (doc.contains("screenIdentity")) {
        if (!doc["screenIdentity"].is_string()) return false;
        parsed.screenIdentity = doc["screenIdentity"].get<std::string>();
    }
    if (doc.contains("items")) {
        if (!doc["items"].is_array()) return false;
        std::set<std::string> seen;
        for (const auto& entry : doc["items"]) {
            if (!entry.is_string()) return false;
            if (parsed.items.size() >= MaxItems) break;
            const auto norm = organizer::NormalizeLocalPath(entry.get<std::string>());
            if (!norm) continue;
            const std::string key = pathKey ? pathKey(*norm) : LowerAscii(*norm);
            if (seen.insert(key).second) parsed.items.push_back(*norm);
        }
    }
    output = std::move(parsed);
    return true;
}

Change AddPaths(Preferences& prefs, const std::vector<std::string>& paths, const TextKey& pathKey) {
    if (paths.empty()) return Change::Unchanged;
    std::set<std::string> seen;
    for (const auto& existing : prefs.items) {
        seen.insert(pathKey ? pathKey(existing) : LowerAscii(existing));
    }
    bool changed = false;
    bool hitLimit = false;
    for (const auto& raw : paths) {
        const auto norm = organizer::NormalizeLocalPath(raw);
        if (!norm) continue;
        const std::string key = pathKey ? pathKey(*norm) : LowerAscii(*norm);
        if (seen.count(key)) continue;
        if (prefs.items.size() >= MaxItems) {
            hitLimit = true;
            break;
        }
        seen.insert(key);
        prefs.items.push_back(*norm);
        changed = true;
    }
    if (changed) return Change::Changed;
    return hitLimit ? Change::Limit : Change::Unchanged;
}

Change RemovePath(Preferences& prefs, std::string_view path, const TextKey& pathKey) {
    const auto norm = organizer::NormalizeLocalPath(path);
    if (!norm) return Change::Invalid;
    const std::string targetKey = pathKey ? pathKey(*norm) : LowerAscii(*norm);
    const auto before = prefs.items.size();
    prefs.items.erase(std::remove_if(prefs.items.begin(), prefs.items.end(), [&](const std::string& existing) {
        return (pathKey ? pathKey(existing) : LowerAscii(existing)) == targetKey;
    }), prefs.items.end());
    return prefs.items.size() != before ? Change::Changed : Change::Unchanged;
}

Change MoveItem(Preferences& prefs, std::size_t from, std::size_t to) {
    if (from >= prefs.items.size() || to >= prefs.items.size()) return Change::Invalid;
    if (from == to) return Change::Unchanged;
    std::string moved = std::move(prefs.items[from]);
    prefs.items.erase(prefs.items.begin() + static_cast<std::ptrdiff_t>(from));
    prefs.items.insert(prefs.items.begin() + static_cast<std::ptrdiff_t>(to), std::move(moved));
    return Change::Changed;
}

Change ClearItems(Preferences& prefs) {
    if (prefs.items.empty()) return Change::Unchanged;
    prefs.items.clear();
    return Change::Changed;
}

}  // namespace lume::sidebar
