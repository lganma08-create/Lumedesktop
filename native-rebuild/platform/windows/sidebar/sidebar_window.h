#pragma once

#include "core/sidebar/sidebar_model.h"
#include "platform/windows/display_monitors.h"
#include "platform/windows/widget_ui/widget_canvas.h"
#include <windows.h>
#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace lume::platform::windows {

struct SidebarWindowPorts {
    std::function<void(const std::string& path)> launch;
    std::function<void(const std::string& path)> reveal;
    std::function<void(const std::vector<std::string>& paths)> addPaths;
    std::function<void(const std::string& path)> removePath;
    std::function<void(std::size_t from, std::size_t to)> moveItem;
    std::function<void(bool folders)> chooseFiles;
    std::function<void()> importFromDock;
    std::function<void()> importFromDesktop;
    std::function<void(sidebar::Material)> setMaterial;
    std::function<void()> openSettings;
};

class SidebarWindow final {
public:
    static constexpr float DefaultCornerRadius = 24.0f;

    SidebarWindow(HINSTANCE instance, SidebarWindowPorts ports);
    ~SidebarWindow();
    SidebarWindow(const SidebarWindow&) = delete;
    SidebarWindow& operator=(const SidebarWindow&) = delete;

    bool Start(const sidebar::Preferences& prefs, std::string_view language);
    void Update(const sidebar::Preferences& prefs);
    void SetLanguage(std::string_view language);
    void PreviewNow();
    void HideNow();
    void Stop();
    bool Running() const;
    bool Visible() const;
    HWND Handle() const;

    // Exposed for verification: true when an ordinary application window covers
    // the leftmost edge of `monitor` at `cursorY`.
    static bool IsLeftEdgeOccluded(const DisplayMonitor& monitor, LONG cursorY, HWND ignoreWindow = nullptr);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace lume::platform::windows
