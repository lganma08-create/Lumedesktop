#pragma once

#include "apps/settings-shell/mouse/mouse_appearance_controller.h"
#include "apps/settings-shell/ui/settings_page.h"

namespace lume::remake {

class ShorekeeperPage final : public SettingsPage {
    template<class T> using ComPtr = Microsoft::WRL::ComPtr<T>;
public:
    explicit ShorekeeperPage(mouse::MouseAppearanceController& controller) : controller_(controller) {}
    void Paint(SettingsCanvas& canvas, PageBounds bounds, bool focused) override;
    float Bottom(PageBounds bounds) const override;
    bool Hit(PageBounds bounds, float x, float y) const override;
    bool Click(HWND hwnd, PageBounds bounds, float x, float y) override;
    bool Drag(HWND hwnd, PageBounds bounds, float x, float y, bool finish) override;
    bool Key(HWND hwnd, PageBounds bounds, WPARAM key, float& scroll) override;
    void ReleaseGraphics() override;
    labels::Text Error() const override;

protected:
    void Build() override;

private:
    void LayoutRows();
    void EnsurePreview(SettingsCanvas& canvas);

    mouse::MouseAppearanceController& controller_;
    ComPtr<ID2D1Bitmap> preview_;
    bool previewAttempted_ = false;
};

} // namespace lume::remake
