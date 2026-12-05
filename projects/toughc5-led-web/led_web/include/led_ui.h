// SPDX-License-Identifier: MIT
// The 320x240 lamp screen. Hardware independent: the host simulation renders it.
#pragma once

#include "led_logic.h"

#ifdef __cplusplus
extern "C" {
#endif

#define LED_UI_WIDTH 320
#define LED_UI_HEIGHT 240

typedef struct {
    led_settings_t settings;
    led_rgb_t live;     // The color the lamp draws now, brightness applied
    char ip[16];        // Empty while Wi-Fi is not connected
    bool hub_connected;
    led_zone_t pressed; // The touch target under a finger, for feedback
} led_ui_status_t;

typedef void (*led_ui_reader_t)(led_ui_status_t *status);

// Builds the screen on the default LVGL display and refreshes it every 40 ms from read.
void led_ui_create(led_ui_reader_t read);

// The touch target at a screen position.
led_zone_t led_ui_zone(int x, int y);

#ifdef __cplusplus
}
#endif
