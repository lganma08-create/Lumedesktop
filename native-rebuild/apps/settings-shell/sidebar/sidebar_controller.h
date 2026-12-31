#pragma once

#include "core/sidebar/sidebar_model.h"
#include "platform/windows/display_monitors.h"
#include <windows.h>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace lume::platform::windows {
class SidebarWindow;
}

namespace lume::remake {

class SidebarController final {
public:
    SidebarController();
    ~SidebarController();
    SidebarController(const SidebarController&) = delete;
    SidebarController& operator=(const SidebarController&) = delete;

    bool Initialize(HINSTANCE instance, HWND ownerWindow, const std::string& preferencesPath,
                    std::function<void()> changed, std::function<void()> openSettings,
                    std::function<std::vector<std::string>()> dockPinnedPaths,
                    std::string_view language = "zh-CN");
    void Shutdown();
    void SetLanguage(std::string_view language);

    static const sidebar::Preferences& Defaults();
    const sidebar::Preferences& Snapshot() const;
    const std::vector<platform::windows::DisplayMonitor>& Monitors() const;
    const std::string& Error() const;
    bool Enabled() const;
    bool Running() const;

    bool Apply(const sidebar::Preferences& next);
    bool SetEnabled(bool enabled);
    bool AddPaths(const std::vector<std::string>& paths);
    bool RemovePath(const std::string& path);
    bool MoveItem(std::size_t from, std::size_t to);
    bool ClearItems();
    bool ChooseAndAdd(bool folders);
    bool ImportFromDock();
    bool ImportFromDesktop();
    bool PreviewNow();

private:
    bool Load();
    bool Save(const sidebar::Preferences& next);
    void RefreshMonitors();
    void Notify();

    HINSTANCE instance_ = nullptr;
    HWND ownerWindow_ = nullptr;
    std::string preferencesPath_;
    std::string language_ = "zh-CN";
    std::string error_;
    std::function<void()> changed_;
    std::function<void()> openSettings_;
    std::function<std::vector<std::string>()> dockPinnedPaths_;
    sidebar::Preferences saved_;
    std::vector<platform::windows::DisplayMonitor> monitors_;
    std::unique_ptr<platform::windows::SidebarWindow> window_;
};

}  // namespace lume::remake
