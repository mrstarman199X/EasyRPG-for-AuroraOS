/* AuroraOS default gamepad mappings. */
#include "input_buttons.h"
#include "keys.h"
#include "game_config.h"

Input::ButtonMappingArray Input::GetDefaultButtonMappings() {
    return {
        {UP, Keys::JOY_DPAD_UP}, {DOWN, Keys::JOY_DPAD_DOWN},
        {LEFT, Keys::JOY_DPAD_LEFT}, {RIGHT, Keys::JOY_DPAD_RIGHT},
        {DECISION, Keys::JOY_A}, {CANCEL, Keys::JOY_B},
        {CANCEL, Keys::JOY_X}, {SHIFT, Keys::JOY_Y},
        {TOGGLE_FPS, Keys::JOY_SHOULDER_LEFT},
        {FAST_FORWARD_A, Keys::JOY_SHOULDER_RIGHT},
        {SETTINGS_MENU, Keys::JOY_START}, {RESET, Keys::JOY_BACK},
#if defined(USE_JOYSTICK_AXIS) && defined(SUPPORT_JOYSTICK_AXIS)
        {LEFT, Keys::JOY_LSTICK_LEFT}, {RIGHT, Keys::JOY_LSTICK_RIGHT},
        {UP, Keys::JOY_LSTICK_UP}, {DOWN, Keys::JOY_LSTICK_DOWN},
#endif
    };
}

Input::KeyNamesArray Input::GetInputKeyNames() {
    return {
        {Keys::JOY_DPAD_UP, "D-Pad Up"}, {Keys::JOY_DPAD_DOWN, "D-Pad Down"},
        {Keys::JOY_DPAD_LEFT, "D-Pad Left"}, {Keys::JOY_DPAD_RIGHT, "D-Pad Right"},
        {Keys::JOY_A, "A"}, {Keys::JOY_B, "B"}, {Keys::JOY_X, "X"},
        {Keys::JOY_Y, "Y"}, {Keys::JOY_SHOULDER_LEFT, "L"},
        {Keys::JOY_SHOULDER_RIGHT, "R"}, {Keys::JOY_BACK, "Select"},
        {Keys::JOY_START, "Start"},
    };
}

void Input::GetSupportedConfig(Game_ConfigInput& cfg) {
    cfg.gamepad_swap_ab_and_xy.SetOptionVisible(true);
    cfg.gamepad_swap_dpad_with_buttons.SetOptionVisible(false);
}
