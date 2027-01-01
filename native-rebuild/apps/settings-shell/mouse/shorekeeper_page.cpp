#include "apps/settings-shell/mouse/shorekeeper_page.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace lume::remake {
namespace {

using labels::Text;

constexpr float HeroTop = 66.f;
constexpr float HeroHeight = 132.f;
constexpr float HeroBottom = HeroTop + HeroHeight;
constexpr float RowsStart = HeroBottom + 20.f;

constexpr Text HeroTitle{L"守岸人 3D 实时光标", L"守岸人 3D 即時游標", L"Shorekeeper 3D Live Cursor"};
constexpr Text HeroSubtitle{
    L"Blender Q 版骨骼模型 · 60 FPS WebGL2 实时渲染 · 39 段交互动作与能量光蝶指针",
    L"Blender Q 版骨骼模型 · 60 FPS WebGL2 即時渲染 · 39 段互動動作與能量光蝶指標",
    L"Blender rigged 3D model · 60 FPS WebGL2 real-time render · 39 interactive actions"};
constexpr Text StatusRunning{L"运行中", L"執行中", L"Running"};
constexpr Text StatusStopped{L"未启用", L"未啟用", L"Off"};
constexpr Text StatusMissing{L"未找到程序", L"找不到程式", L"Runtime Missing"};

constexpr Text ControlGroup{L"实时光标", L"即時游標", L"Live Cursor"};
constexpr Text EnableLabel{L"启用守岸人 3D 光标", L"啟用守岸人 3D 游標", L"Enable Shorekeeper 3D Cursor"};
constexpr Text EnableNote{
    L"开启全屏穿透 3D 守岸人与能量光蝶光标，自动暂停其他鼠标美化方案。",
    L"開啟全螢幕穿透 3D 守岸人與能量光蝶游標，自動暫停其他滑鼠美化方案。",
    L"Launch the 60 FPS transparent 3D Shorekeeper & butterfly cursor."};
constexpr Text AppearanceGroup{L"外观与防遮挡", L"外觀與防遮擋", L"Appearance & Occlusion"};
constexpr Text EffectsGroup{L"指针与互动", L"指標與互動", L"Pointer & Interaction"};

} // namespace

void ShorekeeperPage::LayoutRows() {
    rows_.SetFirstHeading(RowsStart);
}

void ShorekeeperPage::EnsurePreview(SettingsCanvas& canvas) {
    if (preview_ || previewAttempted_ || !canvas.target) return;
    previewAttempted_ = true;

    const auto path = controller_.PreviewImagePath(mouse::Theme::Shorekeeper);
    if (path.empty()) return;

    ComPtr<IWICImagingFactory> imaging;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> converter;
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(imaging.GetAddressOf()))) &&
        SUCCEEDED(imaging->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ,
            WICDecodeMetadataCacheOnLoad, decoder.GetAddressOf())) &&
        SUCCEEDED(decoder->GetFrame(0, frame.GetAddressOf())) &&
        SUCCEEDED(imaging->CreateFormatConverter(converter.GetAddressOf())) &&
        SUCCEEDED(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA,
            WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) {
        canvas.target->CreateBitmapFromWicBitmap(converter.Get(), nullptr, preview_.GetAddressOf());
    }
}

void ShorekeeperPage::ReleaseGraphics() {
    preview_.Reset();
    previewAttempted_ = false;
}

labels::Text ShorekeeperPage::Error() const {
    if (controller_.LastError() != mouse::Error::None) return labels::SettingsSaveFailed;
    return rows_.Error();
}

void ShorekeeperPage::Build() {
    LayoutRows();

    const bool enabled = controller_.CompanionEnabled(mouse::Theme::Shorekeeper);
    const auto percent = [](int value) { return std::to_wstring(value) + L"%"; };
    const auto choices = [this](const auto& names) {
        std::vector<std::wstring> values;
        for (const auto& name : names) values.emplace_back(name.For(language_));
        return values;
    };

    rows_.Group(ControlGroup);
    rows_.Switch(EnableLabel, enabled, [this](int on) {
        const bool current = controller_.CompanionEnabled(mouse::Theme::Shorekeeper);
        if ((on != 0) == current) return true;
        const bool ok = controller_.ToggleCompanion(mouse::Theme::Shorekeeper);
        RebuildAfterCommit();
        return ok;
    }, EnableNote, true);
    if (enabled) {
        rows_.Action(labels::ShorekeeperRecenter, [this](int) {
            return controller_.RecenterShorekeeper();
        });
    }

    using Sk = mouse::ShorekeeperOptions;
    const auto& options = controller_.ShorekeeperSettings();
    const auto commit = [this](auto assign) {
        return [this, assign](int value) {
            auto next = controller_.ShorekeeperSettings();
            assign(next, value);
            if (!controller_.SetShorekeeperOptions(next)) return false;
            RebuildAfterCommit();
            return true;
        };
    };

    rows_.Group(AppearanceGroup, [this] {
        const bool ok = controller_.ResetSettings(mouse::Theme::Shorekeeper);
        if (ok) RebuildAfterCommit();
        return ok;
    });
    rows_.Slider(labels::ShorekeeperScale, labels::Empty, labels::Empty, 1, 200, 1,
        options.modelScalePct, commit([](Sk& next, int v) { next.modelScalePct = v; }), percent);
    rows_.Switch(labels::ShorekeeperOcclude, options.occludeEnabled,
        commit([](Sk& next, int v) { next.occludeEnabled = v != 0; }));
    if (options.occludeEnabled) {
        rows_.Slider(labels::ShorekeeperOccludeOpacity, labels::Empty, labels::Empty, 5, 100, 1,
            options.occludeOpacityPct, commit([](Sk& next, int v) { next.occludeOpacityPct = v; }), percent);
    }

    rows_.Group(EffectsGroup);
    rows_.Switch(labels::MidnightHidePointer, options.hideOsArrow,
        commit([](Sk& next, int v) { next.hideOsArrow = v != 0; }));
    rows_.Switch(labels::ShorekeeperButterfly, options.showButterflyCursor,
        commit([](Sk& next, int v) { next.showButterflyCursor = v != 0; }));
    rows_.Switch(labels::ShorekeeperTrail, options.showTrail,
        commit([](Sk& next, int v) { next.showTrail = v != 0; }));
    rows_.Choice(labels::ShorekeeperEyeMode, choices(labels::ShorekeeperEyeModes),
        options.eyeLookCamera ? 1 : 0, commit([](Sk& next, int v) { next.eyeLookCamera = v != 0; }));
}

void ShorekeeperPage::Paint(SettingsCanvas& canvas, PageBounds bounds, bool focused) {
    LayoutRows();
    EnsurePreview(canvas);

    const Palette palette;
    const float cardLeft = bounds.left;
    const float cardRight = bounds.right;
    const float cardTop = HeroTop;
    const float cardBottom = HeroBottom;

    canvas.FillRoundRect(cardLeft, cardTop, cardRight, cardBottom, 12.f, palette.card);
    canvas.DrawRoundRect(cardLeft, cardTop, cardRight, cardBottom, 12.f, palette.divider, 1.f);

    // Preview avatar frame on the left
    const float boxSize = 104.f;
    const float boxLeft = cardLeft + 14.f;
    const float boxTop = cardTop + (HeroHeight - boxSize) * .5f;
    const float boxRight = boxLeft + boxSize;
    const float boxBottom = boxTop + boxSize;
    canvas.FillRoundRect(boxLeft, boxTop, boxRight, boxBottom, 10.f,
        D2D1::ColorF(0xEAF4FF, 1.f));
    canvas.DrawRoundRect(boxLeft, boxTop, boxRight, boxBottom, 10.f,
        D2D1::ColorF(0x3898E8, .22f), 1.f);

    if (preview_) {
        const auto sz = preview_->GetSize();
        const float pad = 4.f;
        const float avail = boxSize - pad * 2.f;
        const float scale = std::min(avail / std::max(1.f, sz.width), avail / std::max(1.f, sz.height));
        const float dw = sz.width * scale;
        const float dh = sz.height * scale;
        const float dx = boxLeft + (boxSize - dw) * .5f;
        const float dy = boxTop + (boxSize - dh) * .5f;
        canvas.target->DrawBitmap(preview_.Get(), D2D1::RectF(dx, dy, dx + dw, dy + dh));
    }

    // Text & status pill on the right
    const float textLeft = boxRight + 16.f;
    const float textRight = cardRight - 16.f;
    const bool enabled = controller_.CompanionEnabled(mouse::Theme::Shorekeeper);
    const bool available = controller_.ThemeAvailable(mouse::Theme::Shorekeeper);

    canvas.Text(HeroTitle.For(language_), canvas.title.Get(),
        textLeft, cardTop + 18.f, textRight, cardTop + 44.f, palette.text);
    canvas.Text(HeroSubtitle.For(language_), canvas.note.Get(),
        textLeft, cardTop + 48.f, textRight, cardTop + 86.f, palette.secondary);

    const wchar_t* badgeText = !available ? StatusMissing.For(language_)
        : (enabled ? StatusRunning.For(language_) : StatusStopped.For(language_));
    const D2D1_COLOR_F badgeBg = !available ? D2D1::ColorF(0xE0534A, .14f)
        : (enabled ? D2D1::ColorF(0x22A366, .14f) : D2D1::ColorF(0x8A8A92, .14f));
    const D2D1_COLOR_F badgeFg = !available ? D2D1::ColorF(0xC93A32, 1.f)
        : (enabled ? D2D1::ColorF(0x1B8752, 1.f) : palette.secondary);
    const float pillWidth = std::max(60.f, canvas.TextWidth(badgeText, canvas.note.Get()) + 22.f);
    const float pillTop = cardBottom - 38.f;
    const float pillBottom = cardBottom - 16.f;
    canvas.FillRoundRect(textLeft, pillTop, textLeft + pillWidth, pillBottom, 11.f, badgeBg);
    canvas.Text(badgeText, canvas.noteCentered.Get(),
        textLeft, pillTop, textLeft + pillWidth, pillBottom, badgeFg);

    SettingsPage::Paint(canvas, bounds, focused);
}

float ShorekeeperPage::Bottom(PageBounds) const {
    return std::max(HeroBottom + 16.f, rows_.Bottom());
}

bool ShorekeeperPage::Hit(PageBounds bounds, float x, float y) const {
    return SettingsPage::Hit(bounds, x, y);
}

bool ShorekeeperPage::Click(HWND hwnd, PageBounds bounds, float x, float y) {
    LayoutRows();
    return SettingsPage::Click(hwnd, bounds, x, y);
}

bool ShorekeeperPage::Drag(HWND hwnd, PageBounds bounds, float x, float y, bool finish) {
    LayoutRows();
    const bool handled = SettingsPage::Drag(hwnd, bounds, x, y, finish);
    if (finish && handled) Refresh(language_);
    return handled;
}

bool ShorekeeperPage::Key(HWND hwnd, PageBounds bounds, WPARAM key, float& scroll) {
    LayoutRows();
    return SettingsPage::Key(hwnd, bounds, key, scroll);
}

} // namespace lume::remake
