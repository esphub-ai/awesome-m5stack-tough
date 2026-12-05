// SPDX-License-Identifier: MIT
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

// The screen and touch panel, provided by the board layer (main.cpp). Both functions
// are only called from the app's UI task.
typedef struct {
    const char *name; // "ToughC5": shown in the status JSON and the web page
    // Copies w x h RGB565 pixels in LVGL's byte order (CONFIG_LV_COLOR_16_SWAP) to the
    // panel at x, y and returns when the buffer may be reused.
    void (*flush)(int16_t x, int16_t y, int16_t w, int16_t h, const void *pixels);
    // True while the screen is touched, with the position in screen pixels.
    bool (*touch)(int16_t *x, int16_t *y);
} led_web_board_t;

// Restores the saved settings, then starts the lamp screen and its touch handling, the
// web server on port 80, the led command and EspHub messages. Needs eh_agent_start().
esp_err_t led_web_start(const led_web_board_t *board);

#ifdef __cplusplus
}
#endif
