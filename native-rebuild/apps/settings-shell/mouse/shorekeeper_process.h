#pragma once

#include <windows.h>
#include <atomic>
#include <filesystem>
#include <functional>
#include <string>
#include <thread>

namespace lume::remake::mouse {

struct ShorekeeperOptions {
    int modelScalePct = 72;       // 1..200 (%)
    bool occludeEnabled = true;
    int occludeOpacityPct = 32;   // 5..100 (%)
    bool hideOsArrow = true;
    bool showButterflyCursor = true;
    bool showTrail = true;
    bool eyeLookCamera = false;   // false = "mouse", true = "cam"

    bool Valid() const {
        return modelScalePct >= 1 && modelScalePct <= 200 &&
               occludeOpacityPct >= 5 && occludeOpacityPct <= 100;
    }
};

class ShorekeeperHost {
public:
    virtual ~ShorekeeperHost() = default;
    virtual bool Available() const = 0;
    virtual ShorekeeperOptions LoadOptions() const = 0;
    virtual bool Configure(const ShorekeeperOptions& options) = 0;
    virtual bool Start(std::function<void()> exited) = 0;
    virtual bool Running() const = 0;
    virtual bool Recenter() = 0;
    virtual void Stop() = 0;
};

class ShorekeeperProcess final : public ShorekeeperHost {
public:
    ShorekeeperProcess() = default;
    ~ShorekeeperProcess() override;
    ShorekeeperProcess(const ShorekeeperProcess&) = delete;
    ShorekeeperProcess& operator=(const ShorekeeperProcess&) = delete;

    bool Available() const override;
    ShorekeeperOptions LoadOptions() const override;
    bool Configure(const ShorekeeperOptions& options) override;
    bool Start(std::function<void()> exited) override;
    bool Running() const override;
    bool Recenter() override;
    void Stop() override;

private:
    std::filesystem::path FindExecutable() const;
    std::filesystem::path SettingsIniPath() const;
    HWND FindOverlayWindow() const;
    void WatchExit(std::function<void()> exited);

    mutable std::filesystem::path resolvedExe_;
    HANDLE process_ = nullptr;
    DWORD pid_ = 0;
    std::atomic<bool> stopping_{false};
    std::thread watcher_;
};

} // namespace lume::remake::mouse
