#include "apps/settings-shell/wallpaper/wallpaper_engine_page.h"

#include "platform/windows/local_settings_file_store.h"
#include "platform/windows/organizer/organizer_text.h"
#include "vendor/nlohmann/json.hpp"
#include <dwmapi.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <tlhelp32.h>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace lume::remake {
namespace {

using labels::Text;
using platform::windows::LocalSettingsFileStore;
using platform::windows::OrganizerUtf8;
using platform::windows::OrganizerWide;

constexpr Text TxtTitle{L"Wallpaper Engine", L"Wallpaper Engine", L"Wallpaper Engine"};
constexpr Text TxtStatusEmbedded{L"已嵌入", L"已嵌入", L"Embedded"};
constexpr Text TxtStatusLaunching{L"正在启动…", L"正在啟動…", L"Starting…"};
constexpr Text TxtStatusPopout{L"独立窗口", L"獨立視窗", L"Standalone"};
constexpr Text TxtStatusClosed{L"未打开", L"未開啟", L"Not open"};
constexpr Text TxtStatusMissing{L"未检测到安装路径", L"未偵測到安裝路徑", L"Not found"};

constexpr Text TxtPause{L"暂停壁纸", L"暫停桌布", L"Pause"};
constexpr Text TxtResume{L"继续壁纸", L"繼續桌布", L"Play"};
constexpr Text TxtPopout{L"独立窗口", L"獨立視窗", L"Pop out"};
constexpr Text TxtDockBack{L"嵌入窗口", L"嵌入視窗", L"Embed"};
constexpr Text TxtOpen{L"打开", L"開啟", L"Open"};
constexpr Text TxtRefresh{L"重连", L"重連", L"Reconnect"};
constexpr Text TxtBrowse{L"路径…", L"路徑…", L"Locate…"};

constexpr Text TxtCenterLaunching{
    L"正在唤醒 Wallpaper Engine 界面并嵌入到 Lume…",
    L"正在喚醒 Wallpaper Engine 介面並嵌入到 Lume…",
    L"Launching Wallpaper Engine UI inside Lume…"};
constexpr Text TxtCenterPopout{
    L"Wallpaper Engine 正在独立窗口中运行，点击上方「嵌入窗口」可收回此处。",
    L"Wallpaper Engine 正在獨立視窗中執行，點選上方「嵌入視窗」可收回此處。",
    L"Wallpaper Engine is open in a standalone window. Click Embed to dock it back here."};
constexpr Text TxtCenterClosed{
    L"点击下方按钮即可打开 Wallpaper Engine 壁纸库与设置界面。",
    L"點選下方按鈕即可開啟 Wallpaper Engine 桌布庫與設定介面。",
    L"Click below to open Wallpaper Engine's wallpaper library and settings."};
constexpr Text TxtCenterMissing{
    L"未自动找到 wallpaper64.exe，请点击「选择路径」指定 Wallpaper Engine 安装位置。",
    L"未自動找到 wallpaper64.exe，請點選「選擇路徑」指定 Wallpaper Engine 安裝位置。",
    L"Could not find wallpaper64.exe automatically. Click Locate to select it."};
constexpr Text TxtOpenBig{L"打开 Wallpaper Engine", L"開啟 Wallpaper Engine", L"Open Wallpaper Engine"};
constexpr Text TxtBrowseBig{L"选择 wallpaper64.exe…", L"選擇 wallpaper64.exe…", L"Locate wallpaper64.exe…"};

constexpr UINT PollIntervalMs = 180;
constexpr ULONGLONG LaunchTimeoutMs = 12000;

bool FileExists(const std::wstring& path) {
    if (path.empty()) return false;
    const DWORD attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY);
}

std::wstring FindRunningWallpaperEngine() {
    const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return {};
    struct SnapCloser { HANDLE h; ~SnapCloser() { CloseHandle(h); } } closer{snap};
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    std::wstring fallback32;
    if (Process32FirstW(snap, &entry)) {
        do {
            const bool is64 = _wcsicmp(entry.szExeFile, L"wallpaper64.exe") == 0;
            const bool is32 = _wcsicmp(entry.szExeFile, L"wallpaper32.exe") == 0;
            if (!is64 && !is32) continue;
            const HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ProcessID);
            if (!proc) continue;
            wchar_t buf[MAX_PATH * 4]{};
            DWORD len = static_cast<DWORD>(std::size(buf));
            const bool ok = QueryFullProcessImageNameW(proc, 0, buf, &len) != FALSE && len > 0;
            CloseHandle(proc);
            if (ok && FileExists(buf)) {
                if (is64) return std::wstring(buf, len);
                if (fallback32.empty()) fallback32.assign(buf, len);
            }
        } while (Process32NextW(snap, &entry));
    }
    return fallback32;
}

std::wstring CheckSteamRoot(const std::filesystem::path& steamRoot) {
    const auto common = steamRoot / L"steamapps" / L"common" / L"wallpaper_engine";
    const auto exe64 = (common / L"wallpaper64.exe").wstring();
    if (FileExists(exe64)) return exe64;
    const auto exe32 = (common / L"wallpaper32.exe").wstring();
    if (FileExists(exe32)) return exe32;
    return {};
}

std::wstring FindSteamRegistryPath() {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", 0, KEY_READ, &key) != ERROR_SUCCESS) {
        return {};
    }
    wchar_t buf[MAX_PATH * 2]{};
    DWORD size = sizeof(buf);
    DWORD type = 0;
    const LONG res = RegQueryValueExW(key, L"SteamPath", nullptr, &type, reinterpret_cast<LPBYTE>(buf), &size);
    RegCloseKey(key);
    if (res != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ)) return {};
    std::wstring path(buf);
    for (wchar_t& ch : path) if (ch == L'/') ch = L'\\';
    return path;
}

std::wstring ScanLibraryFoldersVdf(const std::filesystem::path& steamRoot) {
    const auto vdf = steamRoot / L"steamapps" / L"libraryfolders.vdf";
    std::ifstream in(vdf);
    if (!in) return {};
    std::string line;
    while (std::getline(in, line)) {
        const auto keyPos = line.find("\"path\"");
        if (keyPos == std::string::npos) continue;
        const auto firstQuote = line.find('"', keyPos + 6);
        if (firstQuote == std::string::npos) continue;
        const auto secondQuote = line.find('"', firstQuote + 1);
        if (secondQuote == std::string::npos) continue;
        std::string raw = line.substr(firstQuote + 1, secondQuote - firstQuote - 1);
        std::string unescaped;
        unescaped.reserve(raw.size());
        for (std::size_t i = 0; i < raw.size(); ++i) {
            if (raw[i] == '\\' && i + 1 < raw.size() && raw[i + 1] == '\\') {
                unescaped.push_back('\\');
                ++i;
            } else {
                unescaped.push_back(raw[i]);
            }
        }
        const auto found = CheckSteamRoot(std::filesystem::path(OrganizerWide(unescaped)));
        if (!found.empty()) return found;
    }
    return {};
}

HWND FindWallpaperEngineUiWindow() {
    HWND found = FindWindowW(L"WPEUI", nullptr);
    if (found && IsWindow(found)) return found;
    return nullptr;
}

LONG DipToPx(float dip, UINT dpi) {
    return std::lround(dip * static_cast<float>(dpi) / 96.0f);
}

bool PtInRectF(const D2D1_RECT_F& r, float x, float y) {
    return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
}

}  // namespace

void WallpaperEnginePage::Configure(const std::string& configPath) {
    configPath_ = configPath;
    LoadSavedPath();
    if (!FileExists(exePath_)) exePath_ = DetectExecutable();
}

void WallpaperEnginePage::LoadSavedPath() {
    if (configPath_.empty()) return;
    LocalSettingsFileStore files;
    if (!files.Exists(configPath_)) return;
    std::string text;
    if (!files.ReadBounded(configPath_, 16 * 1024, text)) return;
    const auto doc = nlohmann::json::parse(text, nullptr, false);
    if (doc.is_object() && doc.contains("executable") && doc["executable"].is_string()) {
        const std::wstring candidate = OrganizerWide(doc["executable"].get<std::string>());
        if (FileExists(candidate)) exePath_ = candidate;
    }
}

void WallpaperEnginePage::SaveCustomPath(const std::wstring& path) const {
    if (configPath_.empty()) return;
    nlohmann::json doc = nlohmann::json::object();
    doc["version"] = 1;
    doc["executable"] = OrganizerUtf8(path);
    LocalSettingsFileStore files;
    const std::string tmp = configPath_ + ".tmp";
    if (files.Write(tmp, doc.dump(2))) {
        if (!files.Rename(tmp, configPath_)) files.Remove(tmp);
    }
}

std::wstring WallpaperEnginePage::DetectExecutable() const {
    if (FileExists(exePath_)) return exePath_;
    if (const auto running = FindRunningWallpaperEngine(); !running.empty()) return running;
    if (const auto steam = FindSteamRegistryPath(); !steam.empty()) {
        if (const auto direct = CheckSteamRoot(steam); !direct.empty()) return direct;
        if (const auto lib = ScanLibraryFoldersVdf(steam); !lib.empty()) return lib;
    }
    const wchar_t* roots[] = {
        L"C:\\Program Files (x86)\\Steam",
        L"D:\\steam",
        L"D:\\Steam",
        L"D:\\SteamLibrary",
        L"E:\\SteamLibrary",
        L"E:\\Steam",
    };
    for (const wchar_t* root : roots) {
        if (const auto found = CheckSteamRoot(root); !found.empty()) return found;
    }
    return {};
}

void WallpaperEnginePage::LaunchUi() {
    if (!FileExists(exePath_)) exePath_ = DetectExecutable();
    if (!FileExists(exePath_)) return;
    const std::wstring workDir = std::filesystem::path(exePath_).parent_path().wstring();
    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.lpVerb = L"open";
    sei.lpFile = exePath_.c_str();
    sei.lpDirectory = workDir.empty() ? nullptr : workDir.c_str();
    sei.nShow = SW_SHOWNORMAL;
    if (ShellExecuteExW(&sei)) {
        launching_ = true;
        launchStartedAt_ = GetTickCount64();
    }
}

void WallpaperEnginePage::RunControlCommand(const wchar_t* verb) const {
    if (!FileExists(exePath_) || !verb) return;
    const std::wstring params = std::wstring(L"-control ") + verb;
    const std::wstring workDir = std::filesystem::path(exePath_).parent_path().wstring();
    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.lpVerb = L"open";
    sei.lpFile = exePath_.c_str();
    sei.lpParameters = params.c_str();
    sei.lpDirectory = workDir.empty() ? nullptr : workDir.c_str();
    sei.nShow = SW_HIDE;
    ShellExecuteExW(&sei);
}

void WallpaperEnginePage::AttachWindow(HWND wpe, HWND owner) {
    if (!wpe || !IsWindow(wpe) || !owner || !IsWindow(owner)) return;
    if (wpe_ != wpe) {
        wpe_ = wpe;
        origStyle_ = GetWindowLongPtrW(wpe_, GWL_STYLE);
        origExStyle_ = GetWindowLongPtrW(wpe_, GWL_EXSTYLE);
        hasOrigStyle_ = true;
        lastDockedRect_ = {};
    }
    LONG_PTR style = origStyle_;
    style &= ~(WS_CAPTION | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU | WS_BORDER | WS_DLGFRAME);
    style |= WS_POPUP | WS_CLIPSIBLINGS;
    SetWindowLongPtrW(wpe_, GWL_STYLE, style);

    LONG_PTR ex = origExStyle_;
    ex &= ~WS_EX_APPWINDOW;
    ex |= WS_EX_TOOLWINDOW;
    SetWindowLongPtrW(wpe_, GWL_EXSTYLE, ex);

    SetWindowLongPtrW(wpe_, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(owner));

    const DWORD cornerPref = DWMWCP_ROUND;
    DwmSetWindowAttribute(wpe_, DWMWA_WINDOW_CORNER_PREFERENCE, &cornerPref, sizeof(cornerPref));

    embedded_ = true;
    popout_ = false;
    launching_ = false;
}

void WallpaperEnginePage::DetachWindow(bool closeWindow, bool restoreShow) {
    if (wpe_ && IsWindow(wpe_)) {
        SetWindowLongPtrW(wpe_, GWLP_HWNDPARENT, 0);
        if (hasOrigStyle_) {
            SetWindowLongPtrW(wpe_, GWL_STYLE, origStyle_);
            SetWindowLongPtrW(wpe_, GWL_EXSTYLE, origExStyle_);
        }
        if (closeWindow) {
            PostMessageW(wpe_, WM_CLOSE, 0, 0);
        } else if (restoreShow) {
            SetWindowPos(wpe_, HWND_TOP, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_FRAMECHANGED | SWP_SHOWWINDOW | SWP_ASYNCWINDOWPOS);
        }
    }
    embedded_ = false;
    lastDockedRect_ = {};
    if (closeWindow) {
        wpe_ = nullptr;
        hasOrigStyle_ = false;
    }
}

void WallpaperEnginePage::ApplyDockedBounds(HWND owner, float sidebarDip, UINT dpi, bool forceShow) {
    if (!embedded_ || !wpe_ || !IsWindow(wpe_) || !owner || !IsWindow(owner)) return;
    if (!active_ || !IsWindowVisible(owner) || IsIconic(owner)) return;

    RECT client{};
    if (!GetClientRect(owner, &client)) return;
    POINT topLeft{0, 0};
    ClientToScreen(owner, &topLeft);

    const LONG leftInset = DipToPx(sidebarDip + 1.0f, dpi);
    const LONG topInset = DipToPx(HeaderHeightDip, dpi);
    const LONG edgeInset = DipToPx(6.0f, dpi);

    const LONG left = topLeft.x + leftInset;
    const LONG top = topLeft.y + topInset;
    const LONG width = std::max(160L, (client.right - leftInset) - edgeInset);
    const LONG height = std::max(160L, (client.bottom - topInset) - edgeInset);
    const RECT desired{left, top, left + width, top + height};

    const bool rectChanged = !EqualRect(&desired, &lastDockedRect_);
    const bool visibleNow = IsWindowVisible(wpe_) != FALSE;
    if (!rectChanged && visibleNow && !forceShow) return;

    UINT flags = SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS | SWP_NOZORDER;
    if (forceShow || !visibleNow) {
        flags = (flags & ~SWP_NOZORDER) | SWP_SHOWWINDOW | SWP_FRAMECHANGED;
    }
    SetWindowPos(wpe_, HWND_TOP, desired.left, desired.top, width, height, flags);
    lastDockedRect_ = desired;
}

void WallpaperEnginePage::Show(HWND owner, float sidebarDip, UINT dpi) {
    owner_ = owner;
    lastSidebarDip_ = sidebarDip;
    lastDpi_ = dpi;
    active_ = true;

    if (!FileExists(exePath_)) exePath_ = DetectExecutable();

    if (owner_ && IsWindow(owner_)) {
        SetTimer(owner_, PollTimer, PollIntervalMs, nullptr);
    }

    if (popout_) return;

    HWND wpe = (wpe_ && IsWindow(wpe_)) ? wpe_ : FindWallpaperEngineUiWindow();
    if (wpe) {
        AttachWindow(wpe, owner_);
        ApplyDockedBounds(owner_, sidebarDip, dpi, true);
    } else if (!launching_ && FileExists(exePath_)) {
        LaunchUi();
    }
}

void WallpaperEnginePage::Hide() {
    active_ = false;
    launching_ = false;
    if (owner_ && IsWindow(owner_)) {
        KillTimer(owner_, PollTimer);
    }
    if (embedded_ && wpe_ && IsWindow(wpe_)) {
        ShowWindowAsync(wpe_, SW_HIDE);
    }
}

void WallpaperEnginePage::SyncBounds(HWND owner, float sidebarDip, UINT dpi) {
    owner_ = owner;
    lastSidebarDip_ = sidebarDip;
    lastDpi_ = dpi;
    if (!active_ || popout_) return;
    if (!IsWindowVisible(owner) || IsIconic(owner)) {
        if (embedded_ && wpe_ && IsWindow(wpe_)) ShowWindowAsync(wpe_, SW_HIDE);
        return;
    }
    if (embedded_ && wpe_ && IsWindow(wpe_)) {
        ApplyDockedBounds(owner, sidebarDip, dpi, false);
    }
}

void WallpaperEnginePage::Tick(HWND owner, float sidebarDip, UINT dpi) {
    owner_ = owner;
    lastSidebarDip_ = sidebarDip;
    lastDpi_ = dpi;
    if (!active_) {
        if (owner && IsWindow(owner)) KillTimer(owner, PollTimer);
        return;
    }
    if (popout_) {
        if (wpe_ && !IsWindow(wpe_)) {
            wpe_ = nullptr;
            hasOrigStyle_ = false;
            popout_ = false;
            InvalidateRect(owner, nullptr, FALSE);
        }
        return;
    }

    if (embedded_) {
        if (!wpe_ || !IsWindow(wpe_)) {
            wpe_ = nullptr;
            embedded_ = false;
            hasOrigStyle_ = false;
            lastDockedRect_ = {};
            InvalidateRect(owner, nullptr, FALSE);
            return;
        }
        // Re-assert style if Wallpaper Engine reset its frame on internal navigation.
        const LONG_PTR curStyle = GetWindowLongPtrW(wpe_, GWL_STYLE);
        if (curStyle & (WS_CAPTION | WS_THICKFRAME)) {
            AttachWindow(wpe_, owner);
            ApplyDockedBounds(owner, sidebarDip, dpi, true);
        } else {
            ApplyDockedBounds(owner, sidebarDip, dpi, false);
        }
        return;
    }

    // Not yet embedded: watch for WPEUI window to appear.
    HWND found = FindWallpaperEngineUiWindow();
    if (found) {
        AttachWindow(found, owner);
        ApplyDockedBounds(owner, sidebarDip, dpi, true);
        InvalidateRect(owner, nullptr, FALSE);
        return;
    }

    if (launching_ && GetTickCount64() - launchStartedAt_ >= LaunchTimeoutMs) {
        launching_ = false;
        InvalidateRect(owner, nullptr, FALSE);
    }
}

void WallpaperEnginePage::Shutdown() {
    if (owner_ && IsWindow(owner_)) {
        KillTimer(owner_, PollTimer);
    }
    active_ = false;
    launching_ = false;
    DetachWindow(true, false);
}

void WallpaperEnginePage::ChooseExecutable(HWND owner) {
    IFileOpenDialog* dialog = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) {
        return;
    }
    FILEOPENDIALOGOPTIONS options = 0;
    dialog->GetOptions(&options);
    dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST);
    dialog->SetTitle(TxtBrowseBig.For(language_));
    static const COMDLG_FILTERSPEC filters[] = {
        {L"Wallpaper Engine (wallpaper64.exe;wallpaper32.exe)", L"wallpaper64.exe;wallpaper32.exe"},
        {L"Executable (*.exe)", L"*.exe"},
    };
    dialog->SetFileTypes(2, filters);
    dialog->SetFileTypeIndex(1);

    IShellItem* item = nullptr;
    if (SUCCEEDED(dialog->Show(owner)) && SUCCEEDED(dialog->GetResult(&item))) {
        PWSTR picked = nullptr;
        if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &picked)) && picked) {
            if (FileExists(picked)) {
                exePath_ = picked;
                SaveCustomPath(exePath_);
            }
            CoTaskMemFree(picked);
        }
        item->Release();
    }
    dialog->Release();
}

void WallpaperEnginePage::Paint(SettingsCanvas& canvas, PageBounds bounds, bool) {
    const Palette palette{};
    const float w = bounds.right - bounds.left;
    const float h = bounds.height;
    buttons_.clear();

    // Base background for top header bar and fallback body
    canvas.FillRect(0.0f, 0.0f, w, h, palette.page);
    canvas.Divider(0.0f, HeaderHeightDip - 1.0f, w);

    // Title
    const wchar_t* title = TxtTitle.For(language_);
    canvas.Text(title, canvas.title.Get(), 18.0f, 10.0f, 220.0f, HeaderHeightDip - 6.0f, palette.text);

    // Status pill next to title
    const bool hasExe = FileExists(exePath_);
    const Text statusText = embedded_ ? TxtStatusEmbedded :
                            popout_ ? TxtStatusPopout :
                            launching_ ? TxtStatusLaunching :
                            hasExe ? TxtStatusClosed : TxtStatusMissing;
    const D2D1_COLOR_F pillBg = embedded_ ? D2D1::ColorF(0xE8F5EC) :
                                launching_ ? D2D1::ColorF(0xE9F1FE) :
                                D2D1::ColorF(0xEFEFF2);
    const D2D1_COLOR_F pillFg = embedded_ ? D2D1::ColorF(0x1E7E43) :
                                launching_ ? palette.selected :
                                palette.secondary;
    const float titleW = canvas.TextWidth(title, canvas.title.Get());
    const float statusW = canvas.TextWidth(statusText.For(language_), canvas.detail.Get()) + 18.0f;
    const float pillLeft = 18.0f + titleW + 10.0f;
    if (pillLeft + statusW < w - 260.0f) {
        canvas.FillRoundRect(pillLeft, 13.0f, pillLeft + statusW, 35.0f, 11.0f, pillBg);
        canvas.Text(statusText.For(language_), canvas.centered.Get(),
                    pillLeft, 13.0f, pillLeft + statusW, 35.0f, pillFg);
    }

    // Header action buttons (laid out right-to-left)
    float rightCursor = w - 16.0f;
    auto addHeaderButton = [&](Action action, const wchar_t* label, bool primary) {
        const float btnW = std::max(58.0f, canvas.TextWidth(label, canvas.button.Get()) + 22.0f);
        const D2D1_RECT_F rect{rightCursor - btnW, 10.0f, rightCursor, 38.0f};
        if (rect.left < pillLeft + 8.0f) return;
        canvas.FillRoundRect(rect.left, rect.top, rect.right, rect.bottom, 7.0f,
                             primary ? palette.selected : palette.card);
        if (!primary) {
            canvas.DrawRoundRect(rect.left, rect.top, rect.right, rect.bottom, 7.0f, palette.divider, 1.0f);
        }
        canvas.Text(label, canvas.button.Get(), rect.left, rect.top, rect.right, rect.bottom,
                    primary ? palette.white : palette.text);
        buttons_.push_back({action, rect});
        rightCursor = rect.left - 8.0f;
    };

    addHeaderButton(Action::BrowseExe, TxtBrowse.For(language_), false);
    addHeaderButton(Action::OpenOrRefresh, (embedded_ ? TxtRefresh : TxtOpen).For(language_), !embedded_ && !popout_);
    if (embedded_ || popout_) {
        addHeaderButton(Action::TogglePopout, (popout_ ? TxtDockBack : TxtPopout).For(language_), false);
    }
    if (hasExe) {
        addHeaderButton(Action::TogglePause, (paused_ ? TxtResume : TxtPause).For(language_), false);
    }

    // Body area: when embedded, WPEUI sits seamlessly over this rect; otherwise draw a clean status card.
    const float bodyTop = HeaderHeightDip;
    const float bodyH = std::max(120.0f, h - bodyTop);
    if (embedded_) {
        canvas.FillRect(0.0f, bodyTop, w, h, D2D1::ColorF(0x14171D));
        return;
    }

    const float cx = w * 0.5f;
    const float cy = bodyTop + bodyH * 0.44f;
    const wchar_t* desc = launching_ ? TxtCenterLaunching.For(language_) :
                          popout_ ? TxtCenterPopout.For(language_) :
                          hasExe ? TxtCenterClosed.For(language_) :
                          TxtCenterMissing.For(language_);
    canvas.Text(desc, canvas.noteCentered.Get(), 40.0f, cy - 34.0f, w - 40.0f, cy + 16.0f, palette.secondary);

    if (!launching_) {
        const wchar_t* mainLabel = popout_ ? TxtDockBack.For(language_) :
                                   hasExe ? TxtOpenBig.For(language_) :
                                   TxtBrowseBig.For(language_);
        const Action mainAction = popout_ ? Action::TogglePopout :
                                  hasExe ? Action::OpenOrRefresh :
                                  Action::BrowseExe;
        const float bw = std::max(176.0f, canvas.TextWidth(mainLabel, canvas.button.Get()) + 36.0f);
        const D2D1_RECT_F rect{cx - bw * 0.5f, cy + 22.0f, cx + bw * 0.5f, cy + 56.0f};
        canvas.FillRoundRect(rect.left, rect.top, rect.right, rect.bottom, 8.0f, palette.selected);
        canvas.Text(mainLabel, canvas.button.Get(), rect.left, rect.top, rect.right, rect.bottom, palette.white);
        buttons_.push_back({mainAction, rect});
    }
}

float WallpaperEnginePage::Bottom(PageBounds bounds) const {
    return bounds.height;
}

bool WallpaperEnginePage::Hit(PageBounds, float x, float y) const {
    for (const auto& btn : buttons_) {
        if (PtInRectF(btn.rect, x, y)) return true;
    }
    return false;
}

bool WallpaperEnginePage::Click(HWND hwnd, PageBounds, float x, float y) {
    for (const auto& btn : buttons_) {
        if (!PtInRectF(btn.rect, x, y)) continue;
        switch (btn.action) {
        case Action::TogglePause:
            paused_ = !paused_;
            RunControlCommand(paused_ ? L"pause" : L"play");
            return true;
        case Action::TogglePopout:
            if (popout_) {
                popout_ = false;
                HWND wpe = (wpe_ && IsWindow(wpe_)) ? wpe_ : FindWallpaperEngineUiWindow();
                if (wpe) {
                    AttachWindow(wpe, hwnd);
                    ApplyDockedBounds(hwnd, lastSidebarDip_, lastDpi_, true);
                } else {
                    LaunchUi();
                }
            } else {
                popout_ = true;
                DetachWindow(false, true);
            }
            return true;
        case Action::OpenOrRefresh: {
            popout_ = false;
            HWND wpe = (wpe_ && IsWindow(wpe_)) ? wpe_ : FindWallpaperEngineUiWindow();
            if (wpe) {
                AttachWindow(wpe, hwnd);
                ApplyDockedBounds(hwnd, lastSidebarDip_, lastDpi_, true);
            } else {
                LaunchUi();
            }
            return true;
        }
        case Action::BrowseExe:
            if (embedded_ && wpe_ && IsWindow(wpe_)) ShowWindowAsync(wpe_, SW_HIDE);
            ChooseExecutable(hwnd);
            if (active_ && !popout_) {
                HWND wpe = (wpe_ && IsWindow(wpe_)) ? wpe_ : FindWallpaperEngineUiWindow();
                if (wpe) {
                    AttachWindow(wpe, hwnd);
                    ApplyDockedBounds(hwnd, lastSidebarDip_, lastDpi_, true);
                } else if (FileExists(exePath_)) {
                    LaunchUi();
                }
            }
            return true;
        default:
            break;
        }
    }
    return false;
}

void WallpaperEnginePage::Cancel(HWND) {}

}  // namespace lume::remake
