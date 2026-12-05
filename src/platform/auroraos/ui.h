/* AuroraOS native UI backend for EasyRPG Player. */
#ifndef EP_PLATFORM_AURORAOS_UI_H
#define EP_PLATFORM_AURORAOS_UI_H

#include "baseui.h"
#include <memory>

class AuroraUi final : public BaseUi {
public:
    AuroraUi(int width, int height, const Game_Config& cfg);
    ~AuroraUi() override = default;
    void UpdateDisplay() override;
    bool ProcessEvents() override;
    void ToggleStretch() override;
    void ToggleTouchUi() override;
    void vGetConfig(Game_ConfigVideo& cfg) const override;
#ifdef SUPPORT_AUDIO
    AudioInterface& GetAudio() override;
#endif
private:
    bool stretch_ = false;
    bool touch_enabled_ = true;
#ifdef SUPPORT_AUDIO
    std::unique_ptr<AudioInterface> audio_;
#endif
};

#endif
