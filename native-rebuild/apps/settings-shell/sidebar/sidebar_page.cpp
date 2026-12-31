#include "apps/settings-shell/sidebar/sidebar_page.h"

#include "platform/windows/material/glass_scope.h"
#include "platform/windows/organizer/organizer_text.h"
#include "platform/windows/sidebar/sidebar_window.h"
#include "platform/windows/widget_ui/widget_corner.h"
#include <cmath>

namespace lume::remake {
namespace {

using labels::Text;
using Preferences = sidebar::Preferences;

constexpr Text SidebarTitle{L"侧边栏", L"側邊欄", L"Sidebar"};
constexpr Text Description{
    L"鼠标触碰桌面最左侧（未被其他窗口遮挡时）弹出浮窗，快速启动常用应用。",
    L"滑鼠觸碰桌面最左側（未被其他視窗遮擋時）彈出浮窗，快速啟動常用應用程式。",
    L"Show a floating launcher when touching an uncovered left desktop edge."};
constexpr Text Appearance{L"外观", L"外觀", L"Appearance"};
constexpr Text Material{L"材质", L"材質", L"Material"};
constexpr Text Liquid{L"液态玻璃", L"液態玻璃", L"Liquid glass"};
constexpr Text Frosted{L"磨砂玻璃", L"磨砂玻璃", L"Frosted glass"};
constexpr Text Acrylic{L"亚克力", L"壓克力", L"Acrylic"};
constexpr Text None{L"无", L"無", L"None"};
constexpr Text Corner{L"圆角", L"圓角", L"Corner radius"};
constexpr Text IconSize{L"图标大小", L"圖示大小", L"Icon size"};
constexpr Text IconSpacing{L"图标间距", L"圖示間距", L"Icon spacing"};
constexpr Text ShowNames{L"显示应用名称", L"顯示應用程式名稱", L"Show app names"};
constexpr Text Geometry{L"尺寸与位置", L"尺寸與位置", L"Size and position"};
constexpr Text PanelWidth{L"浮窗宽度", L"浮窗寬度", L"Panel width"};
constexpr Text TopMargin{L"距顶部边距", L"距頂部邊距", L"Top margin"};
constexpr Text BottomMargin{L"距底部边距", L"距底部邊距", L"Bottom margin"};
constexpr Text LeftMargin{L"距左边缘距离", L"距左邊緣距離", L"Distance from left edge"};
constexpr Text TriggerDelay{L"触碰触发延迟", L"觸碰觸發延遲", L"Edge trigger delay"};
constexpr Text Display{L"显示器", L"顯示器", L"Display"};
constexpr Text Primary{L"主显示器", L"主顯示器", L"Main display"};
constexpr Text All{L"所有显示器", L"所有顯示器", L"All displays"};
constexpr Text Offline{L"未连接（暂用主显示器）", L"未連接（暫用主顯示器）", L"Offline (using main display)"};
constexpr Text AppsGroup{L"应用管理", L"應用程式管理", L"Applications"};
constexpr Text AddApps{L"添加应用…", L"新增應用程式…", L"Add apps…"};
constexpr Text AddFolders{L"添加文件夹…", L"新增資料夾…", L"Add folders…"};
constexpr Text ImportDock{L"从 Dock 导入应用", L"從 Dock 匯入應用程式", L"Import from Dock"};
constexpr Text ImportDesktop{L"从桌面导入应用", L"從桌面匯入應用程式", L"Import from Desktop"};
constexpr Text PreviewSidebar{L"立即预览侧边栏", L"立即預覽側邊欄", L"Preview sidebar now"};
constexpr Text ClearApps{L"清空应用列表", L"清空應用程式清單", L"Clear app list"};
constexpr Text LoadError{
    L"侧边栏配置读取失败，尚未覆盖原文件。",
    L"側邊欄設定讀取失敗，尚未覆寫原檔案。",
    L"Could not read Sidebar settings. Existing file was preserved."};
constexpr Text RuntimeError{
    L"侧边栏启动失败，请重试。",
    L"側邊欄啟動失敗，請重試。",
    L"Could not start Sidebar. Please try again."};

std::wstring Percent(int value) { return std::to_wstring(value) + L"%"; }
std::wstring Pixels(int value) { return std::to_wstring(value) + L" DIP"; }
std::wstring Milliseconds(int value) { return std::to_wstring(value) + L" ms"; }

template <class... Fields>
bool ResetFields(Preferences& next, Fields... fields) {
    const auto& defaults = SidebarController::Defaults();
    if (((next.*fields == defaults.*fields) && ...)) return false;
    ((next.*fields = defaults.*fields), ...);
    return true;
}

}  // namespace

bool SidebarPage::Save(const Preferences& next) {
    const bool ok = sidebar_.Apply(next);
    RebuildAfterCommit();
    return ok;
}

labels::Text SidebarPage::Error() const {
    const auto& error = sidebar_.Error();
    if (error == "load") return LoadError;
    if (error == "runtime") return RuntimeError;
    if (!error.empty()) return labels::SettingsSaveFailed;
    return rows_.Error();
}

void SidebarPage::Build() {
    const auto tr = [this](Text text) { return text.For(language_); };

    rows_.Group(SidebarTitle, [this] {
        RebuildAfterCommit();
        return sidebar_.SetEnabled(SidebarController::Defaults().enabled);
    });
    rows_.Switch(SidebarTitle, sidebar_.Enabled(), [this](int on) {
        RebuildAfterCommit();
        return sidebar_.SetEnabled(on != 0);
    }, Description, true);

    if (!sidebar_.Enabled() && !guidePreview_) return;

    const auto edit = [this](auto assign) {
        return [this, assign](int value) {
            auto next = sidebar_.Snapshot();
            assign(next, value);
            return Save(next);
        };
    };
    const auto reset = [this](auto... fields) {
        return [this, fields...] {
            auto next = sidebar_.Snapshot();
            if (!ResetFields(next, fields...)) return true;
            return Save(next);
        };
    };
    const auto slider = [&](Text label, int Preferences::*field, int low, int high,
                            SettingsRows::Readout readout, int step = 1) {
        rows_.Slider(label, labels::Empty, labels::Empty, low, high, step,
                     sidebar_.Snapshot().*field, edit([field](Preferences& next, int value) {
                         next.*field = value;
                     }), readout);
    };

    const auto& p = sidebar_.Snapshot();
    constexpr auto scope = platform::windows::glass_scope::Sidebar;

    rows_.Group(Appearance, [this] {
        const auto previous = sidebar_.Snapshot();
        auto next = previous;
        const bool changed = ResetFields(next, &Preferences::material, &Preferences::iconScale,
                                         &Preferences::iconSpacing, &Preferences::showNames);
        if (changed && !sidebar_.Apply(next)) return false;
        constexpr auto s = platform::windows::glass_scope::Sidebar;
        if (materials_.CornerRadius(s, -1.0f) < 0.0f || materials_.SaveCornerRadius(s, std::nullopt)) {
            RebuildAfterCommit();
            return true;
        }
        if (changed) sidebar_.Apply(previous);
        return false;
    });

    rows_.Choice(Material, {tr(Liquid), tr(Frosted), tr(Acrylic), tr(None)},
                 static_cast<int>(p.material),
                 edit([](Preferences& next, int choice) {
                     next.material = static_cast<sidebar::Material>(choice);
                 }));

    namespace corner = platform::windows::widget_corner;
    rows_.Slider(Corner, labels::Empty, labels::Empty, static_cast<int>(corner::Minimum),
                 static_cast<int>(corner::Maximum), 1,
                 static_cast<int>(std::lround(materials_.CornerRadius(scope,
                     platform::windows::SidebarWindow::DefaultCornerRadius))),
                 [this](int value) {
                     return materials_.SaveCornerRadius(platform::windows::glass_scope::Sidebar,
                                                        static_cast<float>(value));
                 }, Pixels);

    slider(IconSize, &Preferences::iconScale, sidebar::MinIconScale, sidebar::MaxIconScale, Percent);
    slider(IconSpacing, &Preferences::iconSpacing, sidebar::MinIconSpacing, sidebar::MaxIconSpacing, Pixels);
    rows_.Switch(ShowNames, p.showNames, edit([](Preferences& next, int on) { next.showNames = on != 0; }));

    rows_.Group(Geometry, reset(&Preferences::panelWidth, &Preferences::topMargin, &Preferences::bottomMargin,
                                &Preferences::leftMargin, &Preferences::triggerDelayMs,
                                &Preferences::screen, &Preferences::screenIdentity));
    slider(PanelWidth, &Preferences::panelWidth, sidebar::MinPanelWidth, sidebar::MaxPanelWidth, Pixels, 10);
    slider(TopMargin, &Preferences::topMargin, sidebar::MinTopMargin, sidebar::MaxTopMargin, Pixels, 4);
    slider(BottomMargin, &Preferences::bottomMargin, sidebar::MinBottomMargin, sidebar::MaxBottomMargin, Pixels, 4);
    slider(LeftMargin, &Preferences::leftMargin, sidebar::MinLeftMargin, sidebar::MaxLeftMargin, Pixels, 2);
    slider(TriggerDelay, &Preferences::triggerDelayMs, sidebar::MinTriggerDelayMs, sidebar::MaxTriggerDelayMs,
           Milliseconds, 20);

    const auto& monitors = sidebar_.Monitors();
    std::vector<std::wstring> names{tr(Primary), tr(All)};
    for (std::size_t i = 0; i < monitors.size(); ++i) {
        const auto& monitor = monitors[i];
        names.push_back(std::to_wstring(i + 1) + L" · " +
                        (monitor.friendlyName.empty() ? monitor.device : monitor.friendlyName));
    }
    const int connected = platform::windows::DisplayMonitorSelection(
        monitors, p.screen, platform::windows::OrganizerWide(p.screenIdentity));
    int selected = p.screen <= 0 ? (p.screen == -1 ? 1 : 0) : connected + 1;
    if (p.screen > 0 && !connected) {
        selected = static_cast<int>(names.size());
        names.emplace_back(tr(Offline));
    }
    rows_.Choice(Display, std::move(names), selected, [this](int choice) {
        const auto& screens = sidebar_.Monitors();
        if (choice > static_cast<int>(screens.size()) + 1) return true;
        auto next = sidebar_.Snapshot();
        if (choice == 0) {
            next.screen = 0;
            next.screenIdentity.clear();
        } else if (choice == 1) {
            next.screen = -1;
            next.screenIdentity.clear();
        } else {
            next.screen = choice - 1;
            next.screenIdentity = platform::windows::OrganizerUtf8(
                platform::windows::DisplayMonitorIdentity(screens[static_cast<std::size_t>(choice - 2)]));
        }
        return Save(next);
    });

    rows_.Group(AppsGroup);
    rows_.Action(PreviewSidebar, [this](int) { return sidebar_.PreviewNow(); });
    rows_.Action(AddApps, [this](int) {
        const bool ok = sidebar_.ChooseAndAdd(false);
        RebuildAfterCommit();
        return ok;
    });
    rows_.Action(AddFolders, [this](int) {
        const bool ok = sidebar_.ChooseAndAdd(true);
        RebuildAfterCommit();
        return ok;
    });
    rows_.Action(ImportDock, [this](int) {
        const bool ok = sidebar_.ImportFromDock();
        RebuildAfterCommit();
        return ok;
    });
    rows_.Action(ImportDesktop, [this](int) {
        const bool ok = sidebar_.ImportFromDesktop();
        RebuildAfterCommit();
        return ok;
    });
    if (!p.items.empty()) {
        rows_.Action(ClearApps, [this](int) {
            const bool ok = sidebar_.ClearItems();
            RebuildAfterCommit();
            return ok;
        });
    }
}

}  // namespace lume::remake
