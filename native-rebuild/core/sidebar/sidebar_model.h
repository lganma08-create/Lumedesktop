#pragma once

#include "core/organizer/organizer_model.h"
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace lume::sidebar {

inline constexpr std::size_t MaxItems = 200;
inline constexpr std::size_t MaxPreferencesBytes = 512 * 1024;

inline constexpr int MinIconScale = 50, MaxIconScale = 120, DefaultIconScale = 100;
inline constexpr int MinIconSpacing = 4, MaxIconSpacing = 24, DefaultIconSpacing = 12;
inline constexpr int MinPanelWidth = 160, MaxPanelWidth = 520, DefaultPanelWidth = 320;
inline constexpr int MinTopMargin = 0, MaxTopMargin = 240, DefaultTopMargin = 56;
inline constexpr int MinBottomMargin = 0, MaxBottomMargin = 320, DefaultBottomMargin = 140;
inline constexpr int MinLeftMargin = 0, MaxLeftMargin = 64, DefaultLeftMargin = 10;
inline constexpr int MinTriggerDelayMs = 0, MaxTriggerDelayMs = 600, DefaultTriggerDelayMs = 120;

enum class Material { Liquid = 0, Frosted = 1, Acrylic = 2, None = 3 };

constexpr bool ValidMaterial(Material m) noexcept {
    return m >= Material::Liquid && m <= Material::None;
}

constexpr const char* MaterialName(Material m) noexcept {
    switch (m) {
    case Material::Frosted: return "frosted";
    case Material::Acrylic: return "acrylic";
    case Material::None: return "none";
    default: return "liquid";
    }
}

struct Preferences {
    bool enabled = true;
    Material material = Material::Liquid;
    int iconScale = DefaultIconScale;
    int iconSpacing = DefaultIconSpacing;
    int panelWidth = DefaultPanelWidth;
    int topMargin = DefaultTopMargin;
    int bottomMargin = DefaultBottomMargin;
    int leftMargin = DefaultLeftMargin;
    int triggerDelayMs = DefaultTriggerDelayMs;
    bool showNames = true;
    int screen = 0; // 0 = primary, -1 = all, >=1 = specific display index
    std::string screenIdentity;
    std::vector<std::string> items; // Normalized UTF-8 local paths
};

using TextKey = organizer::TextKey;

bool Valid(const Preferences& prefs, const TextKey& pathKey);
bool Encode(const Preferences& prefs, std::string& output);
bool Decode(const std::string& input, Preferences& output, const TextKey& pathKey);

std::string EntryName(std::string_view normalizedPath);

enum class Change { Invalid, Unchanged, Changed, Limit };

Change AddPaths(Preferences& prefs, const std::vector<std::string>& paths, const TextKey& pathKey);
Change RemovePath(Preferences& prefs, std::string_view path, const TextKey& pathKey);
Change MoveItem(Preferences& prefs, std::size_t from, std::size_t to);
Change ClearItems(Preferences& prefs);

}  // namespace lume::sidebar
