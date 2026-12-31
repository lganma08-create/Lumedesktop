#pragma once

#include "apps/settings-shell/material/material_settings.h"
#include "apps/settings-shell/sidebar/sidebar_controller.h"
#include "apps/settings-shell/ui/settings_page.h"

namespace lume::remake {

class SidebarPage final : public SettingsPage {
public:
    SidebarPage(SidebarController& sidebar, MaterialSettings& materials)
        : sidebar_(sidebar), materials_(materials) {}
    labels::Text Error() const override;

private:
    void Build() override;
    bool Save(const sidebar::Preferences& next);
    SidebarController& sidebar_;
    MaterialSettings& materials_;
};

}  // namespace lume::remake
