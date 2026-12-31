#include "apps/settings-shell/sidebar/sidebar_controller.h"

#include "platform/windows/dock/dock_sources.h"
#include "platform/windows/local_settings_file_store.h"
#include "platform/windows/organizer/organizer_icon_client.h"
#include "platform/windows/organizer/organizer_text.h"
#include "platform/windows/sidebar/sidebar_window.h"
#include <shlobj.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <thread>
#include <utility>

namespace lume::remake {
namespace {

using platform::windows::LocalSettingsFileStore;
using platform::windows::OrganizerPathKey;
using platform::windows::OrganizerUtf8;
using platform::windows::OrganizerWide;

void LaunchAppAsync(const std::string& path) {
    const std::wstring wide = OrganizerWide(path);
    if (wide.empty()) return;
    std::thread([wide] {
        platform::windows::OpenDesktopApplication(wide);
    }).detach();
}

void RevealFileInExplorer(const std::string& path) {
    PIDLIST_ABSOLUTE item = ILCreateFromPathW(OrganizerWide(path).c_str());
    if (!item) return;
    SHOpenFolderAndSelectItems(item, 0, nullptr, 0);
    ILFree(item);
}

std::vector<std::string> ShowFilePicker(HWND owner, bool folders, std::string_view language) {
    std::vector<std::string> paths;
    IFileOpenDialog* dialog = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) {
        return paths;
    }
    FILEOPENDIALOGOPTIONS options = 0;
    dialog->GetOptions(&options);
    options |= FOS_FORCEFILESYSTEM | FOS_ALLOWMULTISELECT | FOS_PATHMUSTEXIST |
               (folders ? FOS_PICKFOLDERS : FOS_FILEMUSTEXIST);
    dialog->SetOptions(options);
    if (language == "en") {
        dialog->SetTitle(folders ? L"Add folders to Sidebar" : L"Add applications or files to Sidebar");
    } else if (language == "zh-TW") {
        dialog->SetTitle(folders ? L"新增資料夾到側邊欄" : L"新增應用程式或檔案到側邊欄");
    } else {
        dialog->SetTitle(folders ? L"添加文件夹到侧边栏" : L"添加应用或文件到侧边栏");
    }
    if (!folders) {
        static const COMDLG_FILTERSPEC filters[] = {
            {L"Applications & Shortcuts (*.exe;*.lnk;*.url;*.bat;*.cmd)", L"*.exe;*.lnk;*.url;*.bat;*.cmd"},
            {L"All Files (*.*)", L"*.*"}
        };
        dialog->SetFileTypes(2, filters);
        dialog->SetFileTypeIndex(1);
    }
    IShellItemArray* results = nullptr;
    if (SUCCEEDED(dialog->Show(owner)) && SUCCEEDED(dialog->GetResults(&results))) {
        DWORD count = 0;
        results->GetCount(&count);
        for (DWORD i = 0; i < count; ++i) {
            IShellItem* item = nullptr;
            PWSTR name = nullptr;
            if (SUCCEEDED(results->GetItemAt(i, &item)) &&
                SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &name)) && name) {
                if (const auto normalized = organizer::NormalizeLocalPath(OrganizerUtf8(name))) {
                    paths.push_back(*normalized);
                }
            }
            if (name) CoTaskMemFree(name);
            if (item) item->Release();
        }
        results->Release();
    }
    dialog->Release();
    return paths;
}

}  // namespace

SidebarController::SidebarController() = default;
SidebarController::~SidebarController() { Shutdown(); }

const sidebar::Preferences& SidebarController::Defaults() {
    static const sidebar::Preferences defaults{};
    return defaults;
}

bool SidebarController::Initialize(HINSTANCE instance, HWND ownerWindow, const std::string& preferencesPath,
                                   std::function<void()> changed, std::function<void()> openSettings,
                                   std::function<std::vector<std::string>()> dockPinnedPaths,
                                   std::string_view language) {
    Shutdown();
    instance_ = instance;
    ownerWindow_ = ownerWindow;
    preferencesPath_ = preferencesPath;
    changed_ = std::move(changed);
    openSettings_ = std::move(openSettings);
    dockPinnedPaths_ = std::move(dockPinnedPaths);
    language_ = std::string(language);
    error_.clear();
    RefreshMonitors();

    const bool loaded = Load();
    platform::windows::SidebarWindowPorts ports{};
    ports.launch = [](const std::string& path) { LaunchAppAsync(path); };
    ports.reveal = [](const std::string& path) { RevealFileInExplorer(path); };
    ports.addPaths = [this](const std::vector<std::string>& paths) { AddPaths(paths); };
    ports.removePath = [this](const std::string& path) { RemovePath(path); };
    ports.moveItem = [this](std::size_t from, std::size_t to) { MoveItem(from, to); };
    ports.chooseFiles = [this](bool folders) { ChooseAndAdd(folders); };
    ports.importFromDock = [this] { ImportFromDock(); };
    ports.importFromDesktop = [this] { ImportFromDesktop(); };
    ports.setMaterial = [this](sidebar::Material material) {
        auto next = saved_;
        next.material = material;
        Apply(next);
    };
    ports.openSettings = [this] {
        if (openSettings_) openSettings_();
    };

    window_ = std::make_unique<platform::windows::SidebarWindow>(instance_, std::move(ports));
    if (!window_->Start(saved_, language_)) {
        error_ = "runtime";
        return false;
    }
    return loaded;
}

void SidebarController::Shutdown() {
    if (window_) {
        window_->Stop();
        window_.reset();
    }
}

void SidebarController::SetLanguage(std::string_view language) {
    language_ = std::string(language);
    if (window_) window_->SetLanguage(language_);
}

const sidebar::Preferences& SidebarController::Snapshot() const { return saved_; }

const std::vector<platform::windows::DisplayMonitor>& SidebarController::Monitors() const {
    return monitors_;
}

const std::string& SidebarController::Error() const { return error_; }
bool SidebarController::Enabled() const { return saved_.enabled; }
bool SidebarController::Running() const { return window_ && window_->Running(); }

void SidebarController::RefreshMonitors() {
    monitors_ = platform::windows::ConnectedDisplayMonitors();
}

void SidebarController::Notify() {
    if (changed_) changed_();
}

bool SidebarController::Load() {
    saved_ = Defaults();
    if (preferencesPath_.empty()) return true;
    LocalSettingsFileStore files;
    if (!files.Exists(preferencesPath_)) return true;
    std::string text;
    if (!files.ReadBounded(preferencesPath_, sidebar::MaxPreferencesBytes, text)) {
        error_ = "load";
        return false;
    }
    sidebar::Preferences decoded{};
    if (!sidebar::Decode(text, decoded, OrganizerPathKey)) {
        error_ = "load";
        return false;
    }
    saved_ = std::move(decoded);
    error_.clear();
    return true;
}

bool SidebarController::Save(const sidebar::Preferences& next) {
    if (!sidebar::Valid(next, OrganizerPathKey)) {
        error_ = "save";
        return false;
    }
    if (!preferencesPath_.empty()) {
        std::string encoded;
        if (!sidebar::Encode(next, encoded)) {
            error_ = "save";
            return false;
        }
        LocalSettingsFileStore files;
        const std::string tmp = preferencesPath_ + ".tmp";
        if (!files.Write(tmp, encoded) || !files.Rename(tmp, preferencesPath_)) {
            files.Remove(tmp);
            error_ = "save";
            return false;
        }
    }
    saved_ = next;
    error_.clear();
    return true;
}

bool SidebarController::Apply(const sidebar::Preferences& next) {
    RefreshMonitors();
    if (!Save(next)) return false;
    if (window_) window_->Update(saved_);
    Notify();
    return true;
}

bool SidebarController::SetEnabled(bool enabled) {
    auto next = saved_;
    next.enabled = enabled;
    return Apply(next);
}

bool SidebarController::AddPaths(const std::vector<std::string>& paths) {
    auto next = saved_;
    const auto res = sidebar::AddPaths(next, paths, OrganizerPathKey);
    if (res == sidebar::Change::Unchanged) return true;
    if (res != sidebar::Change::Changed) return false;
    return Apply(next);
}

bool SidebarController::RemovePath(const std::string& path) {
    auto next = saved_;
    const auto res = sidebar::RemovePath(next, path, OrganizerPathKey);
    if (res == sidebar::Change::Unchanged) return true;
    if (res != sidebar::Change::Changed) return false;
    return Apply(next);
}

bool SidebarController::MoveItem(std::size_t from, std::size_t to) {
    auto next = saved_;
    const auto res = sidebar::MoveItem(next, from, to);
    if (res == sidebar::Change::Unchanged) return true;
    if (res != sidebar::Change::Changed) return false;
    return Apply(next);
}

bool SidebarController::ClearItems() {
    auto next = saved_;
    const auto res = sidebar::ClearItems(next);
    if (res == sidebar::Change::Unchanged) return true;
    return Apply(next);
}

bool SidebarController::ChooseAndAdd(bool folders) {
    const auto picked = ShowFilePicker(ownerWindow_, folders, language_);
    if (picked.empty()) return true;
    return AddPaths(picked);
}

bool SidebarController::ImportFromDock() {
    if (!dockPinnedPaths_) return true;
    const auto pinned = dockPinnedPaths_();
    if (pinned.empty()) return true;
    return AddPaths(pinned);
}

bool SidebarController::ImportFromDesktop() {
    const auto desktop = platform::windows::dock_sources::DesktopPaths();
    if (desktop.empty()) return true;
    return AddPaths(desktop);
}

bool SidebarController::PreviewNow() {
    RefreshMonitors();
    if (!window_) return false;
    if (!saved_.enabled) {
        if (!SetEnabled(true)) return false;
    }
    window_->PreviewNow();
    return true;
}

}  // namespace lume::remake
