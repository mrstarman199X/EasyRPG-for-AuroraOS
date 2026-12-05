/* AuroraOS native UI backend for EasyRPG Player.
 * The SDK owns both screen buffers; this backend copies the composed Player
 * frame into the top-screen BGR framebuffer and leaves the bottom screen for
 * touch input / future message-window presentation.
 */
#include "ui.h"

#include <aurora_app.h>
#include <algorithm>
#include <cstdint>

#include "bitmap.h"
#include "keys.h"
#include "pixel_format.h"
#ifdef SUPPORT_AUDIO
#include "audio.h"
#endif

AuroraUi::AuroraUi(int width, int height, const Game_Config& cfg)
    : BaseUi(cfg) {
    SetIsFullscreen(true);
    stretch_ = vcfg.stretch.Get();
    touch_enabled_ = vcfg.touch_ui.Get();
    current_display_mode.width = width;
    current_display_mode.height = height;
    current_display_mode.bpp = 32;

    const auto format = format_B8G8R8A8_n().format();
    Bitmap::SetFormat(Bitmap::ChooseFormat(format));
    main_surface = Bitmap::Create(width, height, Color(0, 0, 0, 255));
#ifdef SUPPORT_AUDIO
    audio_ = std::make_unique<AuroraAudio>(cfg.audio);
#endif
}

AuroraUi::~AuroraUi() = default;

bool AuroraUi::ProcessEvents() {
    if (!app_loop()) return false;
    const uint32_t held = hid_keys_held();

    keys[Input::Keys::JOY_DPAD_UP] = (held & KEY_UP) != 0;
    keys[Input::Keys::JOY_DPAD_DOWN] = (held & KEY_DOWN) != 0;
    keys[Input::Keys::JOY_DPAD_LEFT] = (held & KEY_LEFT) != 0;
    keys[Input::Keys::JOY_DPAD_RIGHT] = (held & KEY_RIGHT) != 0;
    keys[Input::Keys::JOY_A] = (held & KEY_A) != 0;
    keys[Input::Keys::JOY_B] = (held & KEY_B) != 0;
    keys[Input::Keys::JOY_X] = (held & KEY_X) != 0;
    keys[Input::Keys::JOY_Y] = (held & KEY_Y) != 0;
    keys[Input::Keys::JOY_SHOULDER_LEFT] = (held & KEY_L) != 0;
    keys[Input::Keys::JOY_SHOULDER_RIGHT] = (held & KEY_R) != 0;
    keys[Input::Keys::JOY_BACK] = (held & KEY_SELECT) != 0;
    keys[Input::Keys::JOY_START] = (held & KEY_START) != 0;
    keys[Input::Keys::JOY_TOUCH] = touch_enabled_ && hid_touch_held();

    int cx = 0, cy = 0;
    hid_cpad(&cx, &cy);
    analog_input.primary.x = static_cast<float>(cx) / 127.0f;
    analog_input.primary.y = -static_cast<float>(cy) / 127.0f;
#if defined(USE_JOYSTICK_AXIS) && defined(SUPPORT_JOYSTICK_AXIS)
    if (cx > 42) keys[Input::Keys::JOY_LSTICK_RIGHT] = true;
    if (cx < -42) keys[Input::Keys::JOY_LSTICK_LEFT] = true;
    if (cy > 42) keys[Input::Keys::JOY_LSTICK_UP] = true;
    if (cy < -42) keys[Input::Keys::JOY_LSTICK_DOWN] = true;
#endif

    mouse_focus = true;
    if (touch_enabled_ && hid_touch_held()) {
        mouse_pos.x = hid_touch_x() * current_display_mode.width /
                      SCREEN_BOTTOM_WIDTH;
        const int lower_start = current_display_mode.height / 2;
        mouse_pos.y = lower_start + hid_touch_y() *
            (current_display_mode.height - lower_start) / SCREEN_HEIGHT;
        touch_input[0].Down(1, mouse_pos.x, mouse_pos.y);
        finger_input[0] = true;
    } else {
        touch_input[0].Up();
        finger_input[0] = false;
    }
    return true;
}

void AuroraUi::UpdateDisplay() {
    if (!main_surface) return;

    const int src_w = main_surface->GetWidth();
    const int src_h = main_surface->GetHeight();
    const int src_pitch = main_surface->pitch();
    const auto* src = static_cast<const uint8_t*>(main_surface->pixels());
    uint8_t* dst = gfx_framebuffer(SCREEN_TOP);
    if (!src || !dst || src_w <= 0 || src_h <= 0 || src_pitch <= 0) return;

    const int dst_w = SCREEN_TOP_WIDTH;
    const int dst_h = SCREEN_HEIGHT;
    const float scale = std::min(static_cast<float>(dst_w) / src_w,
                                 static_cast<float>(dst_h) / src_h);
    const int draw_w = stretch_ ? dst_w :
        std::max(1, static_cast<int>(src_w * scale));
    const int draw_h = stretch_ ? dst_h :
        std::max(1, static_cast<int>(src_h * scale));
    const int left = (dst_w - draw_w) / 2;
    const int top = (dst_h - draw_h) / 2;

    gfx_clear(SCREEN_TOP, COLOR_BLACK);
    for (int x = 0; x < draw_w; ++x) {
        const int sx = std::min(src_w - 1, (x * src_w) / draw_w);
        for (int y = 0; y < draw_h; ++y) {
            const int sy = std::min(src_h - 1, (y * src_h) / draw_h);
            const uint8_t* p = src + sy * src_pitch + sx * 4;
            uint8_t* q = dst + (((left + x) * SCREEN_HEIGHT) +
                                (SCREEN_HEIGHT - 1 - (top + y))) * 3;
            q[0] = p[0];
            q[1] = p[1];
            q[2] = p[2];
        }
    }
    gfx_mark(SCREEN_TOP);

    // The bottom screen magnifies the lower half of the game canvas. RPG
    // Maker message windows and battle commands usually occupy this region.
    uint8_t* lower = gfx_framebuffer(SCREEN_BOTTOM);
    if (lower) {
        const int crop_y = src_h / 2;
        const int crop_h = std::max(1, src_h - crop_y);
        const int lower_w = SCREEN_BOTTOM_WIDTH;
        const int lower_h = SCREEN_HEIGHT;
        for (int x = 0; x < lower_w; ++x) {
            const int sx = std::min(src_w - 1, (x * src_w) / lower_w);
            for (int y = 0; y < lower_h; ++y) {
                const int sy = std::min(src_h - 1,
                    crop_y + (y * crop_h) / lower_h);
                const uint8_t* p = src + sy * src_pitch + sx * 4;
                uint8_t* q = lower + ((x * SCREEN_HEIGHT) +
                    (SCREEN_HEIGHT - 1 - y)) * 3;
                q[0] = p[0];
                q[1] = p[1];
                q[2] = p[2];
            }
        }
        gfx_mark(SCREEN_BOTTOM);
    }
}

void AuroraUi::ToggleStretch() {
    stretch_ = !stretch_;
    vcfg.stretch.Set(stretch_);
}

void AuroraUi::ToggleTouchUi() {
    touch_enabled_ = !touch_enabled_;
    vcfg.touch_ui.Set(touch_enabled_);
}

#ifdef SUPPORT_AUDIO
AudioInterface& AuroraUi::GetAudio() { return *audio_; }
#endif

void AuroraUi::vGetConfig(Game_ConfigVideo& cfg) const {
    cfg.renderer.Lock("AuroraOS native software");
    cfg.stretch.SetOptionVisible(true);
    cfg.touch_ui.SetOptionVisible(true);
    cfg.touch_ui.SetName("Touch input");
    cfg.touch_ui.SetDescription("Enable or disable touchscreen input");
    cfg.touch_ui.Set(touch_enabled_);
}
