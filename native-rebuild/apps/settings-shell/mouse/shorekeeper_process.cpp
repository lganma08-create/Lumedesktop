#include "apps/settings-shell/mouse/shorekeeper_process.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <sstream>
#include <utility>

namespace lume::remake::mouse {
namespace {

constexpr UINT ReloadSettingsMessage = 0x8055; // WM_APP + 0x55
constexpr UINT RecenterMessage = 0x8056;       // WM_APP + 0x56
constexpr wchar_t OverlayWindowTitle[] = L"守岸人光标 (Shorekeeper Cursor)";

bool FileExists(const std::filesystem::path& path) {
    if (path.empty()) return false;
    const DWORD attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_DIRECTORY);
}

std::filesystem::path ExecutableDir() {
    wchar_t buf[32768]{};
    const DWORD len = GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(std::size(buf)));
    if (!len || len >= std::size(buf)) return {};
    return std::filesystem::path(std::wstring(buf, len)).parent_path();
}

std::string Trim(std::string s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r' || s.front() == '\n'))
        s.erase(s.begin());
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n'))
        s.pop_back();
    return s;
}

bool ParseBool(const std::string& value, bool& out) {
    if (value == "True" || value == "true" || value == "1") { out = true; return true; }
    if (value == "False" || value == "false" || value == "0") { out = false; return true; }
    return false;
}

bool ParseInt(const std::string& value, int& out) {
    if (value.empty()) return false;
    try {
        std::size_t idx = 0;
        const int parsed = std::stoi(value, &idx);
        if (idx != value.size()) return false;
        out = parsed;
        return true;
    } catch (...) {
        return false;
    }
}

} // namespace

ShorekeeperProcess::~ShorekeeperProcess() {
    Stop();
}

std::filesystem::path ShorekeeperProcess::FindExecutable() const {
    if (FileExists(resolvedExe_)) return resolvedExe_;
    const std::filesystem::path candidates[] = {
        ExecutableDir() / L"shorekeeper-cursor" / L"ShorekeeperCursor.exe",
        std::filesystem::path(L"D:\\01_个人资料与项目\\shorekeeper-cursor\\ShorekeeperCursor.exe"),
        ExecutableDir() / L"ShorekeeperCursor.exe",
    };
    for (const auto& candidate : candidates) {
        if (FileExists(candidate)) {
            resolvedExe_ = candidate;
            return resolvedExe_;
        }
    }
    return {};
}

std::filesystem::path ShorekeeperProcess::SettingsIniPath() const {
    const auto exe = FindExecutable();
    return exe.empty() ? std::filesystem::path{} : exe.parent_path() / L"settings.ini";
}

bool ShorekeeperProcess::Available() const {
    return !FindExecutable().empty();
}

HWND ShorekeeperProcess::FindOverlayWindow() const {
    HWND hwnd = nullptr;
    while ((hwnd = FindWindowExW(nullptr, hwnd, nullptr, OverlayWindowTitle)) != nullptr) {
        if (!pid_) return hwnd;
        DWORD owner = 0;
        GetWindowThreadProcessId(hwnd, &owner);
        if (owner == pid_) return hwnd;
    }
    return FindWindowW(nullptr, OverlayWindowTitle);
}

ShorekeeperOptions ShorekeeperProcess::LoadOptions() const {
    ShorekeeperOptions opts{};
    const auto ini = SettingsIniPath();
    if (ini.empty()) return opts;
    std::ifstream in(ini);
    if (!in) return opts;
    std::string line;
    while (std::getline(in, line)) {
        const auto eq = line.find('=');
        if (eq == std::string::npos || eq == 0) continue;
        const std::string key = Trim(line.substr(0, eq));
        const std::string val = Trim(line.substr(eq + 1));
        int iv = 0;
        bool bv = false;
        if (key == "ModelScalePct" && ParseInt(val, iv))
            opts.modelScalePct = std::clamp(iv, 1, 200);
        else if (key == "OccludeEnabled" && ParseBool(val, bv))
            opts.occludeEnabled = bv;
        else if (key == "OccludeOpacityPct" && ParseInt(val, iv))
            opts.occludeOpacityPct = std::clamp(iv, 5, 100);
        else if (key == "HideOsArrow" && ParseBool(val, bv))
            opts.hideOsArrow = bv;
        else if (key == "ShowButterflyCursor" && ParseBool(val, bv))
            opts.showButterflyCursor = bv;
        else if (key == "ShowTrail" && ParseBool(val, bv))
            opts.showTrail = bv;
        else if (key == "EyeMode")
            opts.eyeLookCamera = (val == "cam");
    }
    return opts;
}

bool ShorekeeperProcess::Configure(const ShorekeeperOptions& options) {
    if (!options.Valid()) return false;
    const auto ini = SettingsIniPath();
    if (ini.empty()) return false;
    std::ofstream out(ini, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out << "ModelScalePct=" << options.modelScalePct << "\r\n"
        << "OccludeEnabled=" << (options.occludeEnabled ? "True" : "False") << "\r\n"
        << "OccludeOpacityPct=" << options.occludeOpacityPct << "\r\n"
        << "HideOsArrow=" << (options.hideOsArrow ? "True" : "False") << "\r\n"
        << "ShowButterflyCursor=" << (options.showButterflyCursor ? "True" : "False") << "\r\n"
        << "ShowTrail=" << (options.showTrail ? "True" : "False") << "\r\n"
        << "EyeMode=" << (options.eyeLookCamera ? "cam" : "mouse") << "\r\n";
    out.flush();
    if (!out) return false;
    if (const HWND overlay = FindOverlayWindow()) {
        PostMessageW(overlay, ReloadSettingsMessage, 0, 0);
    }
    return true;
}

bool ShorekeeperProcess::Start(std::function<void()> exited) {
    if (Running()) return true;
    Stop();

    // Attach to an already-running external instance if present.
    if (const HWND existing = FindWindowW(nullptr, OverlayWindowTitle)) {
        DWORD existingPid = 0;
        GetWindowThreadProcessId(existing, &existingPid);
        if (existingPid) {
            HANDLE proc = OpenProcess(SYNCHRONIZE | PROCESS_TERMINATE, FALSE, existingPid);
            if (proc) {
                process_ = proc;
                pid_ = existingPid;
                stopping_ = false;
                try {
                    watcher_ = std::thread(&ShorekeeperProcess::WatchExit, this, std::move(exited));
                } catch (...) {}
                return true;
            }
        }
    }

    const auto exe = FindExecutable();
    if (exe.empty()) return false;
    const auto workDir = exe.parent_path();
    std::wstring cmd = L"\"" + exe.wstring() + L"\"";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr,
                        workDir.c_str(), &si, &pi)) {
        return false;
    }
    CloseHandle(pi.hThread);
    process_ = pi.hProcess;
    pid_ = pi.dwProcessId;
    stopping_ = false;
    try {
        watcher_ = std::thread(&ShorekeeperProcess::WatchExit, this, std::move(exited));
    } catch (...) {
        Stop();
        return false;
    }
    return true;
}

bool ShorekeeperProcess::Running() const {
    if (process_ && WaitForSingleObject(process_, 0) == WAIT_TIMEOUT) return true;
    return FindWindowW(nullptr, OverlayWindowTitle) != nullptr;
}

bool ShorekeeperProcess::Recenter() {
    if (const HWND overlay = FindOverlayWindow()) {
        return PostMessageW(overlay, RecenterMessage, 0, 0) != FALSE;
    }
    return false;
}

void ShorekeeperProcess::WatchExit(std::function<void()> exited) {
    if (!process_) return;
    WaitForSingleObject(process_, INFINITE);
    if (!stopping_.load() && exited) exited();
}

void ShorekeeperProcess::Stop() {
    stopping_ = true;
    const HWND overlay = FindOverlayWindow();
    if (overlay) PostMessageW(overlay, WM_CLOSE, 0, 0);
    if (process_) {
        if (WaitForSingleObject(process_, 1500) == WAIT_TIMEOUT) {
            TerminateProcess(process_, 0);
            WaitForSingleObject(process_, 500);
            // Guarantee system cursor restoration if forcefully terminated.
            SystemParametersInfoW(SPI_SETCURSORS, 0, nullptr, 0);
        }
    }
    if (watcher_.joinable()) watcher_.join();
    if (process_) CloseHandle(std::exchange(process_, nullptr));
    pid_ = 0;
}

} // namespace lume::remake::mouse
