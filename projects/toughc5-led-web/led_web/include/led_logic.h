// SPDX-License-Identifier: MIT
// Hardware-independent part of ToughC5 LED Web: the lamp effects, the touch
// state machine and the JSON state API. The host simulation compiles this file
// unchanged.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    LED_EFFECT_RAINBOW,
    LED_EFFECT_BREATHE,
    LED_EFFECT_SOLID,
    LED_EFFECT_BLINK,
    LED_EFFECT_CANDLE,
    LED_EFFECT_OFF,
    LED_EFFECT_COUNT,
} led_effect_t;

typedef struct {
    uint8_t r;
    uint8_t g;
    uint8_t b;
} led_rgb_t;

// What the user chooses. Brightness is a percentage of the lamp's full light.
typedef struct {
    led_effect_t effect;
    led_rgb_t color; // Used by the breathe, solid and blink effects
    uint8_t brightness;
} led_settings_t;

#define LED_DEFAULT_BRIGHTNESS 70
#define LED_BRIGHTNESS_STEP 10
#define LED_SETTINGS_DEFAULT() \
    ((led_settings_t){.effect = LED_EFFECT_RAINBOW, .color = {0xff, 0x40, 0x00}, .brightness = LED_DEFAULT_BRIGHTNESS})

// "rainbow", "breathe", ...: the names used by the web API and the led command.
const char *led_effect_id(led_effect_t effect);
// "Rainbow", "Breathe", ...: the names shown on the screen and in the web page.
const char *led_effect_label(led_effect_t effect);
bool led_effect_parse(const char *id, led_effect_t *out);
bool led_effect_uses_color(led_effect_t effect);

// Holding the lamp steps through these colors.
#define LED_PALETTE_SIZE 8
#define LED_STATUS_JSON_MAX 768
extern const led_rgb_t led_palette[LED_PALETTE_SIZE];
// The palette color after the first palette entry equal to current, or the first entry.
led_rgb_t led_palette_next(led_rgb_t current);

void led_color_to_hex(led_rgb_t color, char out[8]);
// Accepts "#rrggbb" or "rrggbb".
bool led_color_parse(const char *text, led_rgb_t *out);

// The 8-bit color the effect shows at now_ms, before the brightness is applied.
led_rgb_t led_effect_color(const led_settings_t *settings, uint64_t now_ms);

// The color the screen draws for an effect color at a brightness (0..100). The LCD is
// gamma encoded, so the color is scaled by brightness^(1/2.2): 50% emits half the light
// of 100%, as a PWM-dimmed LED would. 0 and the Off effect are black.
led_rgb_t led_screen_color(led_rgb_t color, uint8_t brightness);

// Touch targets on the screen. The layout lives in led_ui.c (led_ui_zone).
typedef enum {
    LED_ZONE_NONE,     // Pressed outside every target
    LED_ZONE_LAMP,     // Tap: next effect. Hold: next color.
    LED_ZONE_DIMMER,   // Tap or hold: brightness - 10
    LED_ZONE_BRIGHTER, // Tap or hold: brightness + 10
} led_zone_t;

// One touch: debounced, a short touch is a click, holding it is a long press. The
// event belongs to the zone where the touch started, wherever the finger is lifted.
typedef enum {
    LED_TOUCH_NONE,
    LED_TOUCH_CLICK,
    LED_TOUCH_LONG_PRESS,
} led_touch_kind_t;

typedef struct {
    led_touch_kind_t kind;
    led_zone_t zone;
} led_touch_event_t;

#define LED_TOUCH_DEBOUNCE_MS 30
#define LED_TOUCH_LONG_PRESS_MS 700

typedef struct {
    bool raw;            // Last sample, true while touched
    bool pressed;        // Debounced state
    bool long_reported;  // The current touch already fired LED_TOUCH_LONG_PRESS
    led_zone_t raw_zone; // Zone of the sample that started the raw touch
    led_zone_t zone;     // Zone of the debounced touch
    uint64_t raw_since;  // When raw last changed
    uint64_t press_at;   // When the debounced touch started
} led_touch_t;

void led_touch_init(led_touch_t *touch, bool pressed, uint64_t now_ms);
// zone is the target under the finger for this sample (ignored while not pressed).
led_touch_event_t led_touch_update(led_touch_t *touch, bool pressed, led_zone_t zone, uint64_t now_ms);
// The zone of the touch in progress, LED_ZONE_NONE when nothing is pressed.
led_zone_t led_touch_active_zone(const led_touch_t *touch);

// The settings change for a touch event as a JSON update for led_settings_apply_json(),
// or NULL when the event does nothing.
const char *led_touch_action(led_touch_event_t event);

// What a tap and a hold on the lamp do.
void led_settings_next_effect(led_settings_t *settings);
void led_settings_next_color(led_settings_t *settings);

// Applies a JSON object such as {"effect":"solid","color":"#00ff88","brightness":50},
// {"next":"effect"}, {"next":"color"} or {"step":10} (brightness up or down, clamped).
// Fields that are absent keep their value. On error the settings are unchanged and
// err holds a message.
bool led_settings_apply_json(led_settings_t *settings, const char *json, char *err, size_t err_len);

typedef struct {
    const char *board;   // "ToughC5"
    const char *ip;      // "" while offline
    bool hub_connected;
} led_status_info_t;

// {"board":...,"effect":...,"effects":[...],"palette":[...],"color":"#rrggbb","brightness":70,"ip":...,"hub":true}
// Returns the length like snprintf.
int led_status_json(const led_settings_t *settings, const led_status_info_t *info, char *buf, size_t len);

#ifdef __cplusplus
}
#endif
