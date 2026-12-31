#include "platform/windows/sidebar/sidebar_window.h"

#include "platform/windows/lume_window_ids.h"
#include "platform/windows/material/acrylic_background.h"
#include "platform/windows/material/glass_scope.h"
#include "platform/windows/material/widget_material_runtime.h"
#include "platform/windows/organizer/organizer_drop_target.h"
#include "platform/windows/organizer/organizer_icons.h"
#include "platform/windows/organizer/organizer_text.h"
#include "platform/windows/widget_ui/LumeWidgetMenu.h"
#include "platform/windows/widget_ui/desktop_level.h"
#include "platform/windows/widget_ui/layered_surface.h"
#include "platform/windows/widget_ui/text_fit.h"
#include "platform/windows/widget_ui/widget_corner.h"
#include <dwmapi.h>
#include <shellscalingapi.h>
#include <windowsx.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

namespace lume::platform::windows {
namespace {

constexpr UINT IconsReadyMessage = WM_APP + 0x7e1;
constexpr UINT_PTR EdgePollTimer = 0x7e2;
constexpr UINT_PTR AnimTimer = 0x7e3;
constexpr UINT EdgePollMs = 50;
constexpr UINT AnimStepMs = 16;
constexpr ULONGLONG OpenDurationMs = 180;
constexpr ULONGLONG CloseDurationMs = 160;
constexpr ULONGLONG LeaveGraceMs = 180;
constexpr ULONGLONG ClickPulseMs = 140;
constexpr float HeaderHeight = 42.0f;
constexpr float OuterPad = 14.0f;
constexpr float SlideDistanceDip = 26.0f;
constexpr int DragStartThresholdPx = 6;

enum MenuCommand : UINT {
    CmdOpen = 1001,
    CmdReveal = 1002,
    CmdRemove = 1003,
    CmdAddFiles = 1010,
    CmdAddFolders = 1011,
    CmdImportDock = 1012,
    CmdImportDesktop = 1013,
    CmdMatLiquid = 1020,
    CmdMatFrosted = 1021,
    CmdMatAcrylic = 1022,
    CmdMatNone = 1023,
    CmdSettings = 1030,
};

struct TrText {
    const wchar_t* zh;
    const wchar_t* tw;
    const wchar_t* en;
    const wchar_t* For(std::string_view lang) const {
        if (lang == "en") return en;
        if (lang == "zh-TW") return tw;
        return zh;
    }
};

constexpr TrText TxtTitle{L"侧边栏", L"側邊欄", L"Sidebar"};
constexpr TrText TxtEmptyTitle{L"暂无应用", L"尚無應用程式", L"No apps yet"};
constexpr TrText TxtEmptyHint{L"拖入应用或点击 + 添加", L"拖入應用程式或按 + 新增", L"Drop apps here or click +"};
constexpr TrText TxtOpen{L"打开", L"開啟", L"Open"};
constexpr TrText TxtReveal{L"打开所在位置", L"開啟所在位置", L"Open file location"};
constexpr TrText TxtRemove{L"从侧边栏移除", L"從側邊欄移除", L"Remove from sidebar"};
constexpr TrText TxtAddFiles{L"添加应用…", L"新增應用程式…", L"Add apps…"};
constexpr TrText TxtAddFolders{L"添加文件夹…", L"新增資料夾…", L"Add folders…"};
constexpr TrText TxtImportDock{L"从 Dock 导入应用", L"從 Dock 匯入應用程式", L"Import from Dock"};
constexpr TrText TxtImportDesktop{L"从桌面导入应用", L"從桌面匯入應用程式", L"Import from Desktop"};
constexpr TrText TxtMatLiquid{L"材质：液态玻璃", L"材質：液態玻璃", L"Material: Liquid Glass"};
constexpr TrText TxtMatFrosted{L"材质：磨砂玻璃", L"材質：磨砂玻璃", L"Material: Frosted Glass"};
constexpr TrText TxtMatAcrylic{L"材质：亚克力", L"材質：壓克力", L"Material: Acrylic"};
constexpr TrText TxtMatNone{L"材质：无", L"材質：無", L"Material: None"};
constexpr TrText TxtSettings{L"侧边栏设置…", L"側邊欄設定…", L"Sidebar settings…"};

unsigned MonitorDpiAt(const DisplayMonitor& monitor) {
    const POINT center{(monitor.bounds.left + monitor.bounds.right) / 2,
                       (monitor.bounds.top + monitor.bounds.bottom) / 2};
    const HMONITOR hm = MonitorFromPoint(center, MONITOR_DEFAULTTONEAREST);
    UINT dpiX = 96, dpiY = 96;
    if (hm && SUCCEEDED(GetDpiForMonitor(hm, MDT_EFFECTIVE_DPI, &dpiX, &dpiY)) && dpiX >= 72) {
        return dpiX;
    }
    return 96;
}

bool ReducedMotionEnabled() {
    BOOL enabled = TRUE;
    if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &enabled, 0)) {
        return !enabled;
    }
    return false;
}

float EaseOutCubic(float t) {
    const float u = 1.0f - std::clamp(t, 0.0f, 1.0f);
    return 1.0f - u * u * u;
}

bool IsShellDesktopWindow(HWND hwnd) {
    if (desktop_level::HostsDesktopIcons(hwnd) || hwnd == GetShellWindow()) return true;
    DWORD shellPid = 0, pid = 0;
    if (const HWND shell = GetShellWindow()) GetWindowThreadProcessId(shell, &shellPid);
    GetWindowThreadProcessId(hwnd, &pid);
    if (shellPid && pid == shellPid) {
        wchar_t cls[32]{};
        if (GetClassNameW(hwnd, cls, 32) && (wcscmp(cls, L"Progman") == 0 || wcscmp(cls, L"WorkerW") == 0)) {
            return true;
        }
    }
    return false;
}

RECT VisualWindowRect(HWND hwnd) {
    RECT rect{};
    if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &rect, sizeof(rect))) &&
        !IsRectEmpty(&rect)) {
        return rect;
    }
    GetWindowRect(hwnd, &rect);
    return rect;
}

void DrawFallbackAppGlyph(WidgetCanvas& canvas, WidgetRect r) {
    const float radius = std::max(6.0f, r.width * 0.22f);
    canvas.Rounded(r, radius, 0x3b4858, 0.82f);
    canvas.OutlineRounded(r, radius, 0xffffff, 1.0f, 0.20f);
    const float inner = r.width * 0.36f;
    const float cx = r.x + (r.width - inner) * 0.5f;
    const float cy = r.y + (r.height - inner) * 0.5f;
    canvas.Rounded({cx, cy, inner, inner}, inner * 0.26f, 0xffffff, 0.72f);
}

}  // namespace

bool SidebarWindow::IsLeftEdgeOccluded(const DisplayMonitor& monitor, LONG cursorY, HWND ignoreWindow) {
    struct Probe {
        POINT p0, p1, p2;
        HWND ignore;
        bool occluded;
    } probe{
        {monitor.bounds.left, cursorY},
        {monitor.bounds.left + 2, cursorY},
        {monitor.bounds.left + 6, cursorY},
        ignoreWindow,
        false
    };

    EnumWindows([](HWND hwnd, LPARAM lparam) -> BOOL {
        auto& p = *reinterpret_cast<Probe*>(lparam);
        if (p.ignore && (hwnd == p.ignore || desktop_level::SurfaceOwner(hwnd) == p.ignore)) {
            return TRUE;
        }
        // Stop once we reach Explorer's desktop host; windows below it sit behind the desktop.
        if (desktop_level::HostsDesktopIcons(hwnd) || hwnd == GetShellWindow()) {
            return FALSE;
        }
        if (!IsWindowVisible(hwnd) || IsIconic(hwnd)) return TRUE;
        if (IsShellDesktopWindow(hwnd)) return TRUE;
        if (desktop_level::NotificationSink(hwnd) || desktop_level::InDesktopLayer(hwnd)) return TRUE;

        DWORD cloaked = 0;
        if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked) {
            return TRUE;
        }

        const LONG_PTR ex = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
        if (ex & WS_EX_LAYERED) {
            BYTE alpha = 255;
            DWORD flags = 0;
            if (GetLayeredWindowAttributes(hwnd, nullptr, &alpha, &flags) && (flags & LWA_ALPHA) && alpha == 0) {
                return TRUE;
            }
        }
        // Skip transparent click-through overlays (e.g., cursor pets or HUDs).
        if ((ex & WS_EX_TRANSPARENT) && (ex & WS_EX_LAYERED)) {
            return TRUE;
        }

        const RECT rect = VisualWindowRect(hwnd);
        if (IsRectEmpty(&rect)) return TRUE;

        if (PtInRect(&rect, p.p0) || PtInRect(&rect, p.p1) || PtInRect(&rect, p.p2)) {
            p.occluded = true;
            return FALSE;
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&probe));

    return probe.occluded;
}

struct SidebarWindow::Impl {
    static constexpr std::size_t None = static_cast<std::size_t>(-1);

    struct Cell {
        std::size_t index = 0;
        WidgetRect tile{};
        WidgetRect icon{};
        WidgetRect label{};
    };

    HINSTANCE instance = nullptr;
    SidebarWindowPorts ports;
    sidebar::Preferences prefs{};
    std::string language = "zh-CN";

    HWND poller = nullptr;
    HWND panel = nullptr;
    bool running = false;
    bool open = false;
    bool closing = false;
    bool previewPinned = false;
    bool menuOpen = false;
    bool dropHover = false;

    DisplayMonitor activeMonitor{};
    bool hasActiveMonitor = false;
    unsigned dpi = 96;
    RECT targetRect{};
    float widthDip = 320.0f;
    float heightDip = 600.0f;

    float animProgress = 0.0f;
    float animFrom = 0.0f;
    float animTo = 0.0f;
    ULONGLONG animStart = 0;
    ULONGLONG animDuration = OpenDurationMs;
    bool animating = false;

    bool edgeDwelling = false;
    ULONGLONG edgeDwellStart = 0;
    DisplayMonitor edgeDwellMonitor{};
    ULONGLONG leaveStart = 0;

    float scrollDip = 0.0f;
    float maxScrollDip = 0.0f;
    std::vector<Cell> cells;
    WidgetRect addButtonRect{};
    WidgetRect gridViewport{};

    std::size_t hoverIndex = None;
    bool hoverAddButton = false;
    std::size_t pressedIndex = None;
    bool pressedAddButton = false;
    POINT pressPoint{};
    bool draggingItem = false;
    std::size_t dragSourceIndex = None;
    std::size_t dragDropIndex = None;

    std::size_t clickPulseIndex = None;
    ULONGLONG clickPulseStart = 0;

    std::unique_ptr<WidgetCanvas> canvas;
    LayeredSurface surface;
    WidgetMaterialRuntime material;
    LumeMaterialParameters lastMaterial{};
    OrganizerDropTarget dropTarget;
    OrganizerIconCache icons;

    Impl(HINSTANCE inst, SidebarWindowPorts p)
        : instance(inst), ports(std::move(p)), icons({}, true) {}

    ~Impl() { Stop(); }

    float Scale() const { return static_cast<float>(dpi) / 96.0f; }

    float CornerRadiusDip() const {
        const float resolved = widget_corner::Resolve(glass_scope::Sidebar, DefaultCornerRadius);
        return std::clamp(resolved, 0.0f, std::min(widthDip, heightDip) * 0.5f);
    }

    bool Start(const sidebar::Preferences& initial, std::string_view lang) {
        prefs = initial;
        language = std::string(lang);
        if (!RegisterClasses()) return false;
        if (!poller) {
            poller = CreateWindowExW(0, L"LumeSidebarPoller", L"", 0, 0, 0, 0, 0,
                                     HWND_MESSAGE, nullptr, instance, this);
            if (!poller) return false;
        }
        running = true;
        RefreshIcons();
        SyncTimers();
        return true;
    }

    void Update(const sidebar::Preferences& next) {
        const bool itemsChanged = (prefs.items != next.items);
        const bool scaleChanged = (prefs.iconScale != next.iconScale);
        const bool materialChanged = (prefs.material != next.material);
        prefs = next;
        if (!running) return;
        if (!prefs.enabled) {
            HideNow();
            SyncTimers();
            return;
        }
        if (itemsChanged || scaleChanged) RefreshIcons();
        if (materialChanged && panel) {
            if (prefs.material == sidebar::Material::Acrylic || prefs.material == sidebar::Material::None) {
                material.Detach();
                lastMaterial = {};
            }
        }
        if (open && hasActiveMonitor) {
            if (previewPinned) leaveStart = 0;
            ComputeBounds(activeMonitor);
            LayoutGrid();
            PresentCurrent();
        }
        SyncTimers();
    }

    void SetLanguage(std::string_view lang) {
        language = std::string(lang);
        if (open && panel) PresentCurrent();
    }

    void Stop() {
        running = false;
        HideNow();
        icons.Stop();
        if (panel) {
            dropTarget.Detach();
            ForgetAcrylicWindow(panel);
            DestroyWindow(panel);
            panel = nullptr;
        }
        if (poller) {
            KillTimer(poller, EdgePollTimer);
            KillTimer(poller, AnimTimer);
            DestroyWindow(poller);
            poller = nullptr;
        }
        canvas.reset();
        surface.Release();
    }

    bool RegisterClasses() const {
        WNDCLASSEXW pollWc{};
        pollWc.cbSize = sizeof(pollWc);
        pollWc.hInstance = instance;
        pollWc.lpfnWndProc = PollerProc;
        pollWc.lpszClassName = L"LumeSidebarPoller";
        if (!RegisterClassExW(&pollWc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;

        WNDCLASSEXW panelWc{};
        panelWc.cbSize = sizeof(panelWc);
        panelWc.hInstance = instance;
        panelWc.lpfnWndProc = PanelProc;
        panelWc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        panelWc.lpszClassName = window_ids::SidebarClass;
        if (!RegisterClassExW(&panelWc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return false;
        return true;
    }

    bool EnsurePanelWindow() {
        if (panel) return true;
        panel = CreateWindowExW(
            WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_NOACTIVATE,
            window_ids::SidebarClass, L"Lume Sidebar", WS_POPUP,
            0, 0, 1, 1, nullptr, nullptr, instance, this);
        if (!panel) return false;
        SetPropW(panel, window_ids::FileDropProp, reinterpret_cast<HANDLE>(1));
        if (!canvas) canvas = std::make_unique<WidgetCanvas>();
        dropTarget.Attach(
            panel,
            [this](const OrganizerDropFeedback& fb) {
                const bool nextHover = (fb.phase == OrganizerDropFeedback::Phase::Enter ||
                                        fb.phase == OrganizerDropFeedback::Phase::Over) && fb.supported;
                if (dropHover != nextHover) {
                    dropHover = nextHover;
                    if (open) PresentCurrent();
                }
            },
            [this](const std::vector<std::string>& dropped, POINT) -> bool {
                dropHover = false;
                if (!dropped.empty() && ports.addPaths) {
                    ports.addPaths(dropped);
                    return true;
                }
                if (open) PresentCurrent();
                return false;
            },
            true);
        return true;
    }

    void SyncTimers() {
        if (!poller) return;
        if (running && prefs.enabled) {
            SetTimer(poller, EdgePollTimer, EdgePollMs, nullptr);
        } else {
            KillTimer(poller, EdgePollTimer);
        }
    }

    std::vector<DisplayMonitor> AllowedMonitors() const {
        const auto all = ConnectedDisplayMonitors();
        if (all.empty()) return {};
        if (prefs.screen == -1) return all;
        if (prefs.screen == 0) {
            for (const auto& m : all) {
                if (m.primary) return {m};
            }
            return {all.front()};
        }
        const int sel = DisplayMonitorSelection(all, prefs.screen, OrganizerWide(prefs.screenIdentity));
        if (sel > 0 && static_cast<std::size_t>(sel) <= all.size()) {
            return {all[static_cast<std::size_t>(sel - 1)]};
        }
        for (const auto& m : all) {
            if (m.primary) return {m};
        }
        return {all.front()};
    }

    void ComputeBounds(const DisplayMonitor& monitor) {
        activeMonitor = monitor;
        hasActiveMonitor = true;
        dpi = MonitorDpiAt(monitor);
        const float s = Scale();

        const LONG monW = monitor.bounds.right - monitor.bounds.left;
        const LONG monH = monitor.bounds.bottom - monitor.bounds.top;
        const LONG widthPx = std::clamp(std::lround(static_cast<float>(prefs.panelWidth) * s),
                                        std::lround(140.0f * s), std::max(140L, monW / 2));
        const LONG topInsetPx = std::lround(static_cast<float>(prefs.topMargin) * s);
        const LONG bottomInsetPx = std::lround(static_cast<float>(prefs.bottomMargin) * s);
        const LONG leftInsetPx = std::lround(static_cast<float>(prefs.leftMargin) * s);

        LONG top = monitor.bounds.top + topInsetPx;
        LONG bottom = monitor.bounds.bottom - bottomInsetPx;
        const LONG minHeightPx = std::min(monH, std::lround(200.0f * s));
        if (bottom - top < minHeightPx) {
            top = monitor.bounds.top + std::max(0L, (monH - minHeightPx) / 2);
            bottom = top + minHeightPx;
        }
        const LONG left = monitor.bounds.left + leftInsetPx;

        targetRect = {left, top, left + widthPx, bottom};
        widthDip = static_cast<float>(widthPx) / s;
        heightDip = static_cast<float>(bottom - top) / s;
    }

    void RefreshIcons() {
        std::vector<std::wstring> paths;
        paths.reserve(prefs.items.size());
        for (const auto& p : prefs.items) paths.push_back(OrganizerWide(p));
        const unsigned px = OrganizerIconPixelsForDpi(
            static_cast<unsigned>(std::lround(static_cast<float>(dpi) * static_cast<float>(prefs.iconScale) / 100.0f)));
        HWND notifyTarget = poller;
        icons.SetPaths(paths, [notifyTarget] {
            if (notifyTarget && IsWindow(notifyTarget)) {
                PostMessageW(notifyTarget, IconsReadyMessage, 0, 0);
            }
        }, px);
    }

    void LayoutGrid() {
        cells.clear();
        addButtonRect = {widthDip - OuterPad - 26.0f, (HeaderHeight - 26.0f) * 0.5f, 26.0f, 26.0f};
        gridViewport = {OuterPad, HeaderHeight + 8.0f, std::max(1.0f, widthDip - OuterPad * 2.0f),
                        std::max(1.0f, heightDip - HeaderHeight - OuterPad - 8.0f)};

        const float iconSize = 48.0f * static_cast<float>(prefs.iconScale) / 100.0f;
        const float gap = static_cast<float>(prefs.iconSpacing);
        const float tileW = iconSize + 24.0f;
        const float labelH = prefs.showNames ? 20.0f : 0.0f;
        const float tileH = iconSize + (prefs.showNames ? 32.0f : 18.0f);

        const int cols = std::max(1, static_cast<int>(std::floor((gridViewport.width + gap) / (tileW + gap))));
        const float rowWidth = static_cast<float>(cols) * tileW + static_cast<float>(cols - 1) * gap;
        const float startX = gridViewport.x + std::max(0.0f, (gridViewport.width - rowWidth) * 0.5f);

        const std::size_t count = prefs.items.size();
        const std::size_t rows = count == 0 ? 0 : (count + static_cast<std::size_t>(cols) - 1) / static_cast<std::size_t>(cols);
        const float totalH = rows == 0 ? 0.0f : static_cast<float>(rows) * tileH + static_cast<float>(rows - 1) * gap;
        maxScrollDip = std::max(0.0f, totalH - gridViewport.height);
        scrollDip = std::clamp(scrollDip, 0.0f, maxScrollDip);

        cells.reserve(count);
        for (std::size_t i = 0; i < count; ++i) {
            const int col = static_cast<int>(i % static_cast<std::size_t>(cols));
            const int row = static_cast<int>(i / static_cast<std::size_t>(cols));
            const float tx = startX + static_cast<float>(col) * (tileW + gap);
            const float ty = gridViewport.y + static_cast<float>(row) * (tileH + gap) - scrollDip;
            Cell c{};
            c.index = i;
            c.tile = {tx, ty, tileW, tileH};
            c.icon = {tx + (tileW - iconSize) * 0.5f, ty + (prefs.showNames ? 8.0f : (tileH - iconSize) * 0.5f),
                      iconSize, iconSize};
            c.label = {tx + 3.0f, c.icon.y + iconSize + 5.0f, tileW - 6.0f, labelH};
            cells.push_back(c);
        }
    }

    void OpenOn(const DisplayMonitor& monitor, bool fromPreview) {
        if (!EnsurePanelWindow()) return;
        ComputeBounds(monitor);
        RefreshIcons();
        LayoutGrid();

        open = true;
        closing = false;
        previewPinned = fromPreview;
        leaveStart = 0;
        edgeDwelling = false;

        if (ReducedMotionEnabled()) {
            animProgress = 1.0f;
            animating = false;
            KillTimer(poller, AnimTimer);
        } else {
            animFrom = animProgress;
            animTo = 1.0f;
            animStart = GetTickCount64();
            animDuration = OpenDurationMs;
            animating = true;
            SetTimer(poller, AnimTimer, AnimStepMs, nullptr);
        }
        ShowWindow(panel, SW_SHOWNOACTIVATE);
        SetWindowPos(panel, HWND_TOPMOST, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        PresentCurrent();
    }

    void BeginClose() {
        if (!open || closing) return;
        closing = true;
        previewPinned = false;
        hoverIndex = None;
        hoverAddButton = false;
        draggingItem = false;
        dragSourceIndex = None;
        dragDropIndex = None;

        if (ReducedMotionEnabled()) {
            FinishClose();
            return;
        }
        animFrom = animProgress;
        animTo = 0.0f;
        animStart = GetTickCount64();
        animDuration = CloseDurationMs;
        animating = true;
        SetTimer(poller, AnimTimer, AnimStepMs, nullptr);
    }

    void FinishClose() {
        open = false;
        closing = false;
        animating = false;
        animProgress = 0.0f;
        previewPinned = false;
        leaveStart = 0;
        if (poller) KillTimer(poller, AnimTimer);
        material.Detach();
        lastMaterial = {};
        if (panel) {
            ForgetAcrylicWindow(panel);
            ShowWindow(panel, SW_HIDE);
        }
    }

    void HideNow() {
        FinishClose();
    }

    void PreviewNow() {
        const auto monitors = AllowedMonitors();
        if (monitors.empty()) return;
        OpenOn(monitors.front(), true);
    }

    void StepAnimation() {
        if (!animating) return;
        const ULONGLONG now = GetTickCount64();
        const float elapsed = static_cast<float>(now - animStart);
        const float rawT = animDuration > 0 ? std::clamp(elapsed / static_cast<float>(animDuration), 0.0f, 1.0f) : 1.0f;
        const float eased = EaseOutCubic(rawT);
        animProgress = animFrom + (animTo - animFrom) * eased;

        if (rawT >= 1.0f) {
            animProgress = animTo;
            animating = false;
            if (closing) {
                FinishClose();
                return;
            }
            if (clickPulseIndex == None) KillTimer(poller, AnimTimer);
        }
        PresentCurrent();
    }

    void PresentCurrent() {
        if (!open || !panel || !canvas) return;
        const float s = Scale();
        const float eased = std::clamp(animProgress, 0.0f, 1.0f);
        const LONG slidePx = std::lround((1.0f - eased) * SlideDistanceDip * s);
        const POINT origin{targetRect.left - slidePx, targetRect.top};
        const BYTE alpha = static_cast<BYTE>(std::clamp(std::lround(eased * 255.0f), 1L, 255L));

        const WidgetRect body{0.0f, 0.0f, widthDip, heightDip};
        const float radius = CornerRadiusDip();

        if (!canvas->Begin(widthDip, heightDip, dpi)) return;

        // Background surface / hit-test base
        if (prefs.material == sidebar::Material::Acrylic) {
            const unsigned rasterLimit = static_cast<unsigned>(std::clamp(
                std::ceil(static_cast<double>(std::max(targetRect.right - targetRect.left, targetRect.bottom - targetRect.top))),
                1.0, 8192.0));
            PaintAcrylic(*canvas, panel, glass_scope::Sidebar, body, radius, &origin, 0.0f, dpi, rasterLimit);
            canvas->OutlineRounded(body, radius, 0xffffff, 1.0f, 0.14f);
        } else if (prefs.material == sidebar::Material::None) {
            ForgetAcrylicWindow(panel);
            // 1/255 alpha keeps layered hit-testing active without visible backdrop.
            canvas->Rounded(body, radius, 0xffffff, 1.0f / 255.0f);
        } else {
            ForgetAcrylicWindow(panel);
            const auto state = material.State();
            if (state == WidgetMaterialState::TransparentFallback) {
                canvas->Rounded(body, radius, 0x1a1e24, 0.68f);
                canvas->OutlineRounded(body, radius, 0xffffff, 1.0f, 0.14f);
            } else {
                canvas->Rounded(body, radius, 0xffffff, 1.0f / 255.0f);
            }
        }

        // Drop highlight outline when dragging external files over the sidebar
        if (dropHover) {
            canvas->Rounded(body, radius, 0x6ec3ff, 0.12f);
            canvas->OutlineRounded({1.5f, 1.5f, widthDip - 3.0f, heightDip - 3.0f},
                                   std::max(0.0f, radius - 1.5f), 0x8cd2ff, 2.0f, 0.78f);
        }

        // Header
        canvas->Text(TxtTitle.For(language),
                     {OuterPad + 2.0f, 0.0f, widthDip - OuterPad * 2.0f - 34.0f, HeaderHeight},
                     14.0f, 0xffffff, 0.94f, WidgetTextWeight::Semibold, WidgetTextAlign::Left);

        // '+' Add button
        const float addBgAlpha = pressedAddButton ? 0.28f : hoverAddButton ? 0.20f : 0.10f;
        canvas->Rounded(addButtonRect, 8.0f, 0xffffff, addBgAlpha);
        const float cx = addButtonRect.x + addButtonRect.width * 0.5f;
        const float cy = addButtonRect.y + addButtonRect.height * 0.5f;
        canvas->Line(cx - 5.0f, cy, cx + 5.0f, cy, 0xffffff, 0.92f, 1.6f);
        canvas->Line(cx, cy - 5.0f, cx, cy + 5.0f, 0xffffff, 0.92f, 1.6f);

        // Subtle header divider
        canvas->Line(OuterPad, HeaderHeight, widthDip - OuterPad, HeaderHeight, 0xffffff, 0.12f, 1.0f);

        // Content grid
        if (prefs.items.empty()) {
            const float midY = gridViewport.y + gridViewport.height * 0.42f;
            canvas->Rounded({widthDip * 0.5f - 24.0f, midY - 28.0f, 48.0f, 48.0f}, 14.0f, 0xffffff, 0.10f);
            canvas->Line(widthDip * 0.5f - 8.0f, midY - 4.0f, widthDip * 0.5f + 8.0f, midY - 4.0f, 0xffffff, 0.85f, 2.0f);
            canvas->Line(widthDip * 0.5f, midY - 12.0f, widthDip * 0.5f, midY + 4.0f, 0xffffff, 0.85f, 2.0f);
            canvas->Text(TxtEmptyTitle.For(language),
                         {OuterPad, midY + 28.0f, widthDip - OuterPad * 2.0f, 22.0f},
                         13.5f, 0xffffff, 0.90f, WidgetTextWeight::Medium, WidgetTextAlign::Center);
            canvas->Text(TxtEmptyHint.For(language),
                         {OuterPad, midY + 52.0f, widthDip - OuterPad * 2.0f, 20.0f},
                         11.5f, 0xffffff, 0.65f, WidgetTextWeight::Normal, WidgetTextAlign::Center);
        } else {
            const ULONGLONG now = GetTickCount64();
            bool pulseAlive = false;
            if (canvas->PushClip(gridViewport)) {
                for (const auto& cell : cells) {
                    if (cell.tile.y + cell.tile.height < gridViewport.y - 4.0f ||
                        cell.tile.y > gridViewport.y + gridViewport.height + 4.0f) {
                        continue;
                    }
                    const bool isHover = (cell.index == hoverIndex);
                    const bool isDragTarget = (draggingItem && cell.index == dragDropIndex && cell.index != dragSourceIndex);
                    const bool isDragSource = (draggingItem && cell.index == dragSourceIndex);

                    if (isDragTarget) {
                        canvas->Rounded(cell.tile, 14.0f, 0x7ac8ff, 0.24f);
                        canvas->OutlineRounded(cell.tile, 14.0f, 0x9bd7ff, 1.4f, 0.70f);
                    } else if (isHover) {
                        canvas->Rounded(cell.tile, 14.0f, 0xffffff, 0.14f);
                        canvas->OutlineRounded(cell.tile, 14.0f, 0xffffff, 1.0f, 0.14f);
                    } else if (prefs.material == sidebar::Material::None) {
                        canvas->Rounded(cell.tile, 14.0f, 0x161a20, 0.28f);
                    }

                    float iconZoom = isHover ? 1.07f : 1.0f;
                    if (cell.index == clickPulseIndex) {
                        const ULONGLONG dt = now - clickPulseStart;
                        if (dt < ClickPulseMs) {
                            const float p = static_cast<float>(dt) / static_cast<float>(ClickPulseMs);
                            iconZoom = 0.90f + 0.17f * p;
                            pulseAlive = true;
                        } else {
                            clickPulseIndex = None;
                        }
                    }

                    WidgetRect drawIcon = cell.icon;
                    if (std::abs(iconZoom - 1.0f) > 0.001f) {
                        const float nw = drawIcon.width * iconZoom;
                        const float nh = drawIcon.height * iconZoom;
                        drawIcon.x -= (nw - drawIcon.width) * 0.5f;
                        drawIcon.y -= (nh - drawIcon.height) * 0.5f;
                        drawIcon.width = nw;
                        drawIcon.height = nh;
                    }

                    const float itemAlpha = isDragSource ? 0.45f : 1.0f;
                    const std::wstring wpath = OrganizerWide(prefs.items[cell.index]);
                    const auto bmp = icons.Find(wpath);
                    if (bmp) {
                        canvas->ImageBitmap(bmp, drawIcon, itemAlpha, drawIcon.width * 0.16f, false);
                    } else {
                        DrawFallbackAppGlyph(*canvas, drawIcon);
                    }

                    if (prefs.showNames) {
                        const std::wstring name = OrganizerWide(sidebar::EntryName(prefs.items[cell.index]));
                        const std::wstring fitted = FitText(*canvas, name, cell.label.width, 11.5f);
                        // Subtle shadow for crisp legibility on bright wallpapers
                        canvas->Text(fitted, {cell.label.x, cell.label.y + 0.8f, cell.label.width, cell.label.height},
                                     11.5f, 0x000000, 0.45f * itemAlpha, WidgetTextWeight::Medium, WidgetTextAlign::Center);
                        canvas->Text(fitted, cell.label,
                                     11.5f, 0xffffff, 0.94f * itemAlpha, WidgetTextWeight::Medium, WidgetTextAlign::Center);
                    }
                }
                canvas->PopClip();
            }

            // Thin scrollbar thumb when scrollable
            if (maxScrollDip > 0.5f) {
                const float ratio = gridViewport.height / (gridViewport.height + maxScrollDip);
                const float thumbH = std::max(28.0f, gridViewport.height * ratio);
                const float trackH = gridViewport.height - thumbH;
                const float thumbY = gridViewport.y + (maxScrollDip > 0.0f ? (scrollDip / maxScrollDip) * trackH : 0.0f);
                canvas->Rounded({widthDip - 6.0f, thumbY, 3.0f, thumbH}, 1.5f, 0xffffff, 0.32f);
            }

            if (pulseAlive && !animating && poller) {
                SetTimer(poller, AnimTimer, AnimStepMs, nullptr);
            }
        }

        if (canvas->Finish(surface)) {
            surface.PresentFrame(panel, &origin, alpha);
        }

        // Attach/update native Liquid or Frosted glass
        if (prefs.material == sidebar::Material::Liquid || prefs.material == sidebar::Material::Frosted) {
            LumeMaterialParameters mp{};
            mp.size = sizeof(mp);
            mp.owner = panel;
            mp.frosted = (prefs.material == sidebar::Material::Frosted) ? 1u : 0u;
            mp.opticalProfile = (prefs.material == sidebar::Material::Frosted) ? 3u : 0u;
            mp.lightForeground = 1u;
            mp.studioScope = glass_scope::Sidebar;
            mp.cornerRadius = std::max(0.001f, radius);
            mp.reducedMotion = ReducedMotionEnabled() ? 1u : 0u;
            mp.opacityEnabled = 1u;
            mp.opacity = eased;
            if (mp.frosted && lastMaterial.size) {
                mp.contactX = lastMaterial.contactX;
                mp.contactY = lastMaterial.contactY;
            } else {
                MaterialContact(panel, widthDip, heightDip, dpi, mp.contactX, mp.contactY);
            }
            SubmitMaterial(material, mp, lastMaterial);
        } else if (material.State() != WidgetMaterialState::Detached) {
            material.Detach();
            lastMaterial = {};
        }
    }

    void PollCursor() {
        if (!running || !prefs.enabled) return;
        POINT pt{};
        if (!GetCursorPos(&pt)) return;

        if (open && !closing) {
            if (menuOpen || dropHover || draggingItem) {
                leaveStart = 0;
                return;
            }
            const float s = Scale();
            const LONG pad = std::lround(16.0f * s);
            RECT keep{
                activeMonitor.bounds.left,
                targetRect.top - pad,
                targetRect.right + pad,
                targetRect.bottom + pad
            };
            if (PtInRect(&keep, pt)) {
                previewPinned = false;
                leaveStart = 0;
                return;
            }
            if (previewPinned) {
                // Keep preview visible until the pointer moves into the sidebar or after a short grace?
                // Let preview stay until user clicks away or hovers & leaves, capped at 6s if untouched.
                if (leaveStart == 0) leaveStart = GetTickCount64();
                if (GetTickCount64() - leaveStart >= 4500) {
                    BeginClose();
                }
                return;
            }
            if (leaveStart == 0) {
                leaveStart = GetTickCount64();
            } else if (GetTickCount64() - leaveStart >= LeaveGraceMs) {
                BeginClose();
            }
            return;
        }

        // Currently hidden (or closing): check if cursor touches uncovered left edge of any allowed monitor
        const auto monitors = AllowedMonitors();
        for (const auto& mon : monitors) {
            if (!PtInRect(&mon.bounds, pt)) continue;
            const bool atLeftEdge = (pt.x <= mon.bounds.left + 2);
            if (!atLeftEdge) {
                edgeDwelling = false;
                return;
            }
            const unsigned monDpi = MonitorDpiAt(mon);
            const float s = static_cast<float>(monDpi) / 96.0f;
            const LONG minY = mon.bounds.top + std::lround(static_cast<float>(prefs.topMargin) * s);
            const LONG maxY = mon.bounds.bottom - std::lround(static_cast<float>(prefs.bottomMargin) * s);
            if (pt.y < minY || pt.y > maxY) {
                edgeDwelling = false;
                return;
            }
            if (IsLeftEdgeOccluded(mon, pt.y, panel)) {
                edgeDwelling = false;
                return;
            }
            if (!edgeDwelling || !(edgeDwellMonitor == mon)) {
                edgeDwelling = true;
                edgeDwellStart = GetTickCount64();
                edgeDwellMonitor = mon;
            }
            if (GetTickCount64() - edgeDwellStart >= static_cast<ULONGLONG>(prefs.triggerDelayMs)) {
                OpenOn(mon, false);
            }
            return;
        }
        edgeDwelling = false;
    }

    static bool HitRect(const WidgetRect& r, float x, float y) {
        return x >= r.x && x < r.x + r.width && y >= r.y && y < r.y + r.height;
    }

    std::size_t HitCell(float x, float y) const {
        if (!HitRect(gridViewport, x, y)) return None;
        for (const auto& cell : cells) {
            if (HitRect(cell.tile, x, y)) return cell.index;
        }
        return None;
    }

    void ShowContextMenu(POINT screenPt, std::size_t hitIndex) {
        menuOpen = true;
        std::vector<LumeWidgetMenu::Action> actions;
        if (hitIndex != None && hitIndex < prefs.items.size()) {
            actions.push_back({TxtOpen.For(language), CmdOpen, true});
            if (!IsManagedShellLocationShortcut(prefs.items[hitIndex])) {
                actions.push_back({TxtReveal.For(language), CmdReveal, true});
            }
            actions.push_back({TxtRemove.For(language), CmdRemove, true});
        }
        actions.push_back({TxtAddFiles.For(language), CmdAddFiles, true});
        actions.push_back({TxtAddFolders.For(language), CmdAddFolders, true});
        actions.push_back({TxtImportDock.For(language), CmdImportDock, true});
        actions.push_back({TxtImportDesktop.For(language), CmdImportDesktop, true});
        if (hitIndex == None) {
            actions.push_back({TxtMatLiquid.For(language), CmdMatLiquid, true});
            actions.push_back({TxtMatFrosted.For(language), CmdMatFrosted, true});
            actions.push_back({TxtMatAcrylic.For(language), CmdMatAcrylic, true});
            actions.push_back({TxtMatNone.For(language), CmdMatNone, true});
        }
        actions.push_back({TxtSettings.For(language), CmdSettings, true});

        const UINT cmd = LumeWidgetMenu::ShowItems(panel, screenPt, actions, true, LumeWidgetMenu::Scope::Application);
        menuOpen = false;
        leaveStart = 0;

        switch (cmd) {
        case CmdOpen:
            if (hitIndex < prefs.items.size() && ports.launch) ports.launch(prefs.items[hitIndex]);
            break;
        case CmdReveal:
            if (hitIndex < prefs.items.size() && ports.reveal) ports.reveal(prefs.items[hitIndex]);
            break;
        case CmdRemove:
            if (hitIndex < prefs.items.size() && ports.removePath) ports.removePath(prefs.items[hitIndex]);
            break;
        case CmdAddFiles:
            if (ports.chooseFiles) ports.chooseFiles(false);
            break;
        case CmdAddFolders:
            if (ports.chooseFiles) ports.chooseFiles(true);
            break;
        case CmdImportDock:
            if (ports.importFromDock) ports.importFromDock();
            break;
        case CmdImportDesktop:
            if (ports.importFromDesktop) ports.importFromDesktop();
            break;
        case CmdMatLiquid:
            if (ports.setMaterial) ports.setMaterial(sidebar::Material::Liquid);
            break;
        case CmdMatFrosted:
            if (ports.setMaterial) ports.setMaterial(sidebar::Material::Frosted);
            break;
        case CmdMatAcrylic:
            if (ports.setMaterial) ports.setMaterial(sidebar::Material::Acrylic);
            break;
        case CmdMatNone:
            if (ports.setMaterial) ports.setMaterial(sidebar::Material::None);
            break;
        case CmdSettings:
            if (ports.openSettings) ports.openSettings();
            break;
        default:
            break;
        }
    }

    LRESULT HandlePoller(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
        if (msg == WM_TIMER) {
            if (w == EdgePollTimer) {
                PollCursor();
                return 0;
            }
            if (w == AnimTimer) {
                if (animating) {
                    StepAnimation();
                } else if (clickPulseIndex != None) {
                    PresentCurrent();
                    if (clickPulseIndex == None) KillTimer(poller, AnimTimer);
                } else {
                    KillTimer(poller, AnimTimer);
                }
                return 0;
            }
        }
        if (msg == IconsReadyMessage) {
            if (open) PresentCurrent();
            return 0;
        }
        return DefWindowProcW(hwnd, msg, w, l);
    }

    LRESULT HandlePanel(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
        if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
        if (msg == widget_corner::Message() || msg == LumeMaterialStatusChangedMessage ||
            msg == LumeAcrylicChangedMessage) {
            if (open) PresentCurrent();
            return 0;
        }
        if (msg == WM_DISPLAYCHANGE || msg == WM_DPICHANGED) {
            if (open && hasActiveMonitor) {
                const auto monitors = AllowedMonitors();
                if (!monitors.empty()) {
                    ComputeBounds(monitors.front());
                    RefreshIcons();
                    LayoutGrid();
                    PresentCurrent();
                }
            }
            return 0;
        }
        if (msg == WM_MOUSEMOVE) {
            const float x = static_cast<float>(GET_X_LPARAM(l)) / Scale();
            const float y = static_cast<float>(GET_Y_LPARAM(l)) / Scale();
            bool needPaint = false;

            if (pressedIndex != None && !draggingItem) {
                const int dx = GET_X_LPARAM(l) - pressPoint.x;
                const int dy = GET_Y_LPARAM(l) - pressPoint.y;
                if (std::abs(dx) >= DragStartThresholdPx || std::abs(dy) >= DragStartThresholdPx) {
                    draggingItem = true;
                    dragSourceIndex = pressedIndex;
                    dragDropIndex = pressedIndex;
                    SetCapture(hwnd);
                    needPaint = true;
                }
            }

            if (draggingItem) {
                const std::size_t over = HitCell(x, y);
                if (over != None && over != dragDropIndex) {
                    dragDropIndex = over;
                    needPaint = true;
                }
            } else {
                const bool nextAdd = HitRect(addButtonRect, x, y);
                const std::size_t nextHover = nextAdd ? None : HitCell(x, y);
                if (nextAdd != hoverAddButton || nextHover != hoverIndex) {
                    hoverAddButton = nextAdd;
                    hoverIndex = nextHover;
                    needPaint = true;
                }
            }
            if (needPaint || prefs.material == sidebar::Material::Liquid) PresentCurrent();
            return 0;
        }
        if (msg == WM_LBUTTONDOWN) {
            const float x = static_cast<float>(GET_X_LPARAM(l)) / Scale();
            const float y = static_cast<float>(GET_Y_LPARAM(l)) / Scale();
            pressPoint = {GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            pressedAddButton = HitRect(addButtonRect, x, y);
            pressedIndex = pressedAddButton ? None : HitCell(x, y);
            draggingItem = false;
            PresentCurrent();
            return 0;
        }
        if (msg == WM_LBUTTONUP) {
            const float x = static_cast<float>(GET_X_LPARAM(l)) / Scale();
            const float y = static_cast<float>(GET_Y_LPARAM(l)) / Scale();
            if (draggingItem) {
                ReleaseCapture();
                const std::size_t src = dragSourceIndex;
                const std::size_t dst = dragDropIndex;
                draggingItem = false;
                dragSourceIndex = None;
                dragDropIndex = None;
                pressedIndex = None;
                if (src != None && dst != None && src != dst && ports.moveItem) {
                    ports.moveItem(src, dst);
                } else {
                    PresentCurrent();
                }
                return 0;
            }

            const bool wasAdd = pressedAddButton;
            const std::size_t wasItem = pressedIndex;
            pressedAddButton = false;
            pressedIndex = None;

            if (wasAdd && HitRect(addButtonRect, x, y)) {
                menuOpen = true;
                if (ports.chooseFiles) ports.chooseFiles(false);
                menuOpen = false;
                leaveStart = 0;
                PresentCurrent();
                return 0;
            }
            if (prefs.items.empty() && HitRect(gridViewport, x, y)) {
                menuOpen = true;
                if (ports.chooseFiles) ports.chooseFiles(false);
                menuOpen = false;
                leaveStart = 0;
                PresentCurrent();
                return 0;
            }
            if (wasItem != None && wasItem == HitCell(x, y) && wasItem < prefs.items.size()) {
                clickPulseIndex = wasItem;
                clickPulseStart = GetTickCount64();
                if (poller) SetTimer(poller, AnimTimer, AnimStepMs, nullptr);
                // Keep sidebar open after launching an app (user closes by moving pointer away).
                if (ports.launch) ports.launch(prefs.items[wasItem]);
                PresentCurrent();
                return 0;
            }
            PresentCurrent();
            return 0;
        }
        if (msg == WM_RBUTTONUP) {
            const float x = static_cast<float>(GET_X_LPARAM(l)) / Scale();
            const float y = static_cast<float>(GET_Y_LPARAM(l)) / Scale();
            POINT screenPt{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            ClientToScreen(hwnd, &screenPt);
            const std::size_t hit = HitCell(x, y);
            ShowContextMenu(screenPt, hit);
            return 0;
        }
        if (msg == WM_MOUSEWHEEL) {
            if (maxScrollDip > 0.0f) {
                const short delta = GET_WHEEL_DELTA_WPARAM(w);
                scrollDip = std::clamp(scrollDip - static_cast<float>(delta) * 0.45f, 0.0f, maxScrollDip);
                LayoutGrid();
                PresentCurrent();
            }
            return 0;
        }
        if (msg == WM_CAPTURECHANGED) {
            draggingItem = false;
            dragSourceIndex = None;
            dragDropIndex = None;
            pressedIndex = None;
            pressedAddButton = false;
            if (open) PresentCurrent();
            return 0;
        }
        return DefWindowProcW(hwnd, msg, w, l);
    }

    static LRESULT CALLBACK PollerProc(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
        auto* self = reinterpret_cast<Impl*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (msg == WM_NCCREATE) {
            self = static_cast<Impl*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        return self ? self->HandlePoller(hwnd, msg, w, l) : DefWindowProcW(hwnd, msg, w, l);
    }

    static LRESULT CALLBACK PanelProc(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
        auto* self = reinterpret_cast<Impl*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (msg == WM_NCCREATE) {
            self = static_cast<Impl*>(reinterpret_cast<CREATESTRUCTW*>(l)->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        return self ? self->HandlePanel(hwnd, msg, w, l) : DefWindowProcW(hwnd, msg, w, l);
    }
};

SidebarWindow::SidebarWindow(HINSTANCE instance, SidebarWindowPorts ports)
    : impl_(std::make_unique<Impl>(instance, std::move(ports))) {}

SidebarWindow::~SidebarWindow() = default;

bool SidebarWindow::Start(const sidebar::Preferences& prefs, std::string_view language) {
    return impl_->Start(prefs, language);
}

void SidebarWindow::Update(const sidebar::Preferences& prefs) {
    impl_->Update(prefs);
}

void SidebarWindow::SetLanguage(std::string_view language) {
    impl_->SetLanguage(language);
}

void SidebarWindow::PreviewNow() {
    impl_->PreviewNow();
}

void SidebarWindow::HideNow() {
    impl_->HideNow();
}

void SidebarWindow::Stop() {
    impl_->Stop();
}

bool SidebarWindow::Running() const {
    return impl_->running;
}

bool SidebarWindow::Visible() const {
    return impl_->open;
}

HWND SidebarWindow::Handle() const {
    return impl_->panel;
}

}  // namespace lume::platform::windows
