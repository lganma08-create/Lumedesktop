#pragma once

#include "apps/settings-shell/ui/settings_page.h"
#include <windows.h>
#include <cstdint>
#include <string>
#include <vector>

namespace lume::remake {

class WallpaperEnginePage final : public SettingsPage {
public:
    static constexpr UINT_PTR PollTimer = 0x746b;
    static constexpr float HeaderHeightDip = 48.0f;

    WallpaperEnginePage() = default;
    ~WallpaperEnginePage() override { Shutdown(); }

    void Configure(const std::string& configPath);
    void Show(HWND owner, float sidebarDip, UINT dpi);
    void Hide();
    void SyncBounds(HWND owner, float sidebarDip, UINT dpi);
    void Tick(HWND owner, float sidebarDip, UINT dpi);
    void Shutdown();
    bool Active() const { return active_; }

    void Paint(SettingsCanvas& canvas, PageBounds bounds, bool focused) override;
    float Bottom(PageBounds bounds) const override;
    bool Hit(PageBounds bounds, float x, float y) const override;
    bool Click(HWND hwnd, PageBounds bounds, float x, float y) override;
    void Cancel(HWND hwnd) override;

private:
    enum class Action { None, TogglePause, TogglePopout, OpenOrRefresh, BrowseExe };
    struct ButtonRect {
        Action action = Action::None;
        D2D1_RECT_F rect{};
    };

    void Build() override {}
    std::wstring DetectExecutable() const;
    void LoadSavedPath();
    void SaveCustomPath(const std::wstring& path) const;
    void LaunchUi();
    void RunControlCommand(const wchar_t* verb) const;
    void AttachWindow(HWND wpe, HWND owner);
    void DetachWindow(bool closeWindow, bool restoreShow);
    void ApplyDockedBounds(HWND owner, float sidebarDip, UINT dpi, bool forceShow);
    void ChooseExecutable(HWND owner);

    std::string configPath_;
    std::wstring exePath_;
    HWND owner_ = nullptr;
    HWND wpe_ = nullptr;
    LONG_PTR origStyle_ = 0;
    LONG_PTR origExStyle_ = 0;
    bool hasOrigStyle_ = false;
    bool active_ = false;
    bool embedded_ = false;
    bool popout_ = false;
    bool launching_ = false;
    bool paused_ = false;
    ULONGLONG launchStartedAt_ = 0;
    RECT lastDockedRect_{};
    float lastSidebarDip_ = 231.0f;
    UINT lastDpi_ = 96;
    mutable std::vector<ButtonRect> buttons_;
};

}  // namespace lume::remake
