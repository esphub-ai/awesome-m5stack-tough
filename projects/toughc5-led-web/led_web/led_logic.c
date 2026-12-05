// SPDX-License-Identifier: MIT
#include "led_logic.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "cJSON.h"

#define PI 3.14159265358979323846
#define RAINBOW_PERIOD_MS 4000
#define BREATHE_PERIOD_MS 3000
#define BLINK_PERIOD_MS 1000
#define CANDLE_STEP_MS 90
#define LED_STR2(x) #x
#define LED_STR(x) LED_STR2(x)

static const struct {
    const char *id;
    const char *label;
    bool uses_color;
} k_effects[LED_EFFECT_COUNT] = {
    [LED_EFFECT_RAINBOW] = {"rainbow", "Rainbow", false},
    [LED_EFFECT_BREATHE] = {"breathe", "Breathe", true},
    [LED_EFFECT_SOLID] = {"solid", "Solid", true},
    [LED_EFFECT_BLINK] = {"blink", "Blink", true},
    [LED_EFFECT_CANDLE] = {"candle", "Candle", false},
    [LED_EFFECT_OFF] = {"off", "Off", false},
};

const led_rgb_t led_palette[LED_PALETTE_SIZE] = {
    {0xff, 0x40, 0x00}, // Orange
    {0xff, 0x00, 0x00}, // Red
    {0xff, 0xc0, 0x00}, // Yellow
    {0x00, 0xff, 0x40}, // Green
    {0x00, 0xd0, 0xff}, // Cyan
    {0x00, 0x30, 0xff}, // Blue
    {0xa0, 0x00, 0xff}, // Purple
    {0xff, 0xff, 0xff}, // White
};

const char *led_effect_id(led_effect_t effect)
{
    return effect < LED_EFFECT_COUNT ? k_effects[effect].id : "off";
}

const char *led_effect_label(led_effect_t effect)
{
    return effect < LED_EFFECT_COUNT ? k_effects[effect].label : "Off";
}

bool led_effect_parse(const char *id, led_effect_t *out)
{
    for (int i = 0; id && i < LED_EFFECT_COUNT; ++i) {
        if (strcmp(id, k_effects[i].id) == 0) {
            *out = (led_effect_t)i;
            return true;
        }
    }
    return false;
}

bool led_effect_uses_color(led_effect_t effect)
{
    return effect < LED_EFFECT_COUNT && k_effects[effect].uses_color;
}

static bool same_color(led_rgb_t a, led_rgb_t b)
{
    return a.r == b.r && a.g == b.g && a.b == b.b;
}

led_rgb_t led_palette_next(led_rgb_t current)
{
    for (int i = 0; i < LED_PALETTE_SIZE; ++i) {
        if (same_color(led_palette[i], current)) {
            return led_palette[(i + 1) % LED_PALETTE_SIZE];
        }
    }
    return led_palette[0];
}

void led_color_to_hex(led_rgb_t color, char out[8])
{
    snprintf(out, 8, "#%02x%02x%02x", color.r, color.g, color.b);
}

static int hex_digit(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool led_color_parse(const char *text, led_rgb_t *out)
{
    if (!text) return false;
    if (text[0] == '#') text++;
    if (strlen(text) != 6) return false;
    uint8_t v[3];
    for (int i = 0; i < 3; ++i) {
        int hi = hex_digit(text[2 * i]);
        int lo = hex_digit(text[2 * i + 1]);
        if (hi < 0 || lo < 0) return false;
        v[i] = (uint8_t)(hi * 16 + lo);
    }
    *out = (led_rgb_t){v[0], v[1], v[2]};
    return true;
}

static led_rgb_t scale(led_rgb_t c, double k)
{
    return (led_rgb_t){(uint8_t)(c.r * k + 0.5), (uint8_t)(c.g * k + 0.5), (uint8_t)(c.b * k + 0.5)};
}

// Full saturation and value; hue in [0, 1).
static led_rgb_t hue_to_rgb(double hue)
{
    double h = hue * 6.0;
    int sector = (int)h % 6;
    double f = h - floor(h);
    uint8_t up = (uint8_t)(255 * f + 0.5);
    uint8_t down = (uint8_t)(255 * (1 - f) + 0.5);
    switch (sector) {
    case 0: return (led_rgb_t){255, up, 0};
    case 1: return (led_rgb_t){down, 255, 0};
    case 2: return (led_rgb_t){0, 255, up};
    case 3: return (led_rgb_t){0, down, 255};
    case 4: return (led_rgb_t){up, 0, 255};
    default: return (led_rgb_t){255, 0, down};
    }
}

static uint32_t hash32(uint32_t x)
{
    x ^= x >> 16;
    x *= 0x7feb352dU;
    x ^= x >> 15;
    x *= 0x846ca68bU;
    x ^= x >> 16;
    return x;
}

led_rgb_t led_effect_color(const led_settings_t *settings, uint64_t now_ms)
{
    switch (settings->effect) {
    case LED_EFFECT_RAINBOW:
        return hue_to_rgb((double)(now_ms % RAINBOW_PERIOD_MS) / RAINBOW_PERIOD_MS);
    case LED_EFFECT_BREATHE: {
        double phase = (double)(now_ms % BREATHE_PERIOD_MS) / BREATHE_PERIOD_MS;
        double level = (1 - cos(2 * PI * phase)) / 2;          // 0 at the start of a breath
        return scale(settings->color, 0.03 + 0.97 * level * level); // Squared: looks even to the eye
    }
    case LED_EFFECT_SOLID:
        return settings->color;
    case LED_EFFECT_BLINK:
        return (now_ms % BLINK_PERIOD_MS) < BLINK_PERIOD_MS / 2 ? settings->color : (led_rgb_t){0, 0, 0};
    case LED_EFFECT_CANDLE: {
        // Smoothly interpolated random flicker of a warm flame.
        uint32_t step = (uint32_t)(now_ms / CANDLE_STEP_MS);
        double f = (double)(now_ms % CANDLE_STEP_MS) / CANDLE_STEP_MS;
        double a = (hash32(step) & 0xff) / 255.0;
        double b = (hash32(step + 1) & 0xff) / 255.0;
        double level = a + (b - a) * f;
        return scale((led_rgb_t){255, 110, 12}, 0.45 + 0.55 * level);
    }
    default:
        return (led_rgb_t){0, 0, 0};
    }
}

led_rgb_t led_screen_color(led_rgb_t color, uint8_t brightness)
{
    if (brightness == 0) return (led_rgb_t){0, 0, 0};
    if (brightness >= 100) return color;
    return scale(color, pow(brightness / 100.0, 1 / 2.2));
}

void led_touch_init(led_touch_t *touch, bool pressed, uint64_t now_ms)
{
    *touch = (led_touch_t){
        .raw = pressed,
        .pressed = pressed,
        // A touch held at start-up does nothing until it is released.
        .long_reported = pressed,
        .raw_zone = LED_ZONE_NONE,
        .zone = LED_ZONE_NONE,
        .raw_since = now_ms,
        .press_at = now_ms,
    };
}

led_touch_event_t led_touch_update(led_touch_t *touch, bool pressed, led_zone_t zone, uint64_t now_ms)
{
    led_touch_event_t event = {LED_TOUCH_NONE, LED_ZONE_NONE};
    if (pressed != touch->raw) {
        touch->raw = pressed;
        touch->raw_since = now_ms;
        if (pressed) touch->raw_zone = zone;
    }
    if (touch->raw != touch->pressed && now_ms - touch->raw_since >= LED_TOUCH_DEBOUNCE_MS) {
        touch->pressed = touch->raw;
        if (touch->pressed) {
            touch->press_at = now_ms;
            touch->long_reported = false;
            touch->zone = touch->raw_zone;
        } else if (!touch->long_reported) {
            event = (led_touch_event_t){LED_TOUCH_CLICK, touch->zone};
        }
    }
    if (touch->pressed && !touch->long_reported && now_ms - touch->press_at >= LED_TOUCH_LONG_PRESS_MS) {
        touch->long_reported = true;
        event = (led_touch_event_t){LED_TOUCH_LONG_PRESS, touch->zone};
    }
    return event;
}

led_zone_t led_touch_active_zone(const led_touch_t *touch)
{
    return touch->pressed ? touch->zone : LED_ZONE_NONE;
}

const char *led_touch_action(led_touch_event_t event)
{
    if (event.kind == LED_TOUCH_NONE) return NULL;
    switch (event.zone) {
    case LED_ZONE_LAMP:
        return event.kind == LED_TOUCH_CLICK ? "{\"next\":\"effect\"}" : "{\"next\":\"color\"}";
    case LED_ZONE_DIMMER:
        return "{\"step\":-" LED_STR(LED_BRIGHTNESS_STEP) "}";
    case LED_ZONE_BRIGHTER:
        return "{\"step\":" LED_STR(LED_BRIGHTNESS_STEP) "}";
    default:
        return NULL;
    }
}
void led_settings_next_effect(led_settings_t *settings)
{
    settings->effect = (led_effect_t)((settings->effect + 1) % LED_EFFECT_COUNT);
}

void led_settings_next_color(led_settings_t *settings)
{
    settings->color = led_palette_next(settings->color);
    // A new color is only visible in an effect that uses it.
    if (!led_effect_uses_color(settings->effect)) {
        settings->effect = LED_EFFECT_SOLID;
    }
}

static bool fail(char *err, size_t err_len, const char *message)
{
    if (err && err_len) snprintf(err, err_len, "%s", message);
    return false;
}

bool led_settings_apply_json(led_settings_t *settings, const char *json, char *err, size_t err_len)
{
    cJSON *root = cJSON_Parse(json);
    if (!cJSON_IsObject(root)) {
        cJSON_Delete(root);
        return fail(err, err_len, "expected a JSON object");
    }
    led_settings_t next = *settings;
    bool ok = true;
    const cJSON *item;

    if ((item = cJSON_GetObjectItemCaseSensitive(root, "next"))) {
        const char *what = cJSON_GetStringValue(item);
        if (what && strcmp(what, "effect") == 0) {
            led_settings_next_effect(&next);
        } else if (what && strcmp(what, "color") == 0) {
            led_settings_next_color(&next);
        } else {
            ok = fail(err, err_len, "next must be \"effect\" or \"color\"");
        }
    }
    if (ok && (item = cJSON_GetObjectItemCaseSensitive(root, "effect"))) {
        if (!led_effect_parse(cJSON_GetStringValue(item), &next.effect)) {
            ok = fail(err, err_len, "unknown effect");
        }
    }
    if (ok && (item = cJSON_GetObjectItemCaseSensitive(root, "color"))) {
        if (!led_color_parse(cJSON_GetStringValue(item), &next.color)) {
            ok = fail(err, err_len, "color must be #rrggbb");
        }
    }
    if (ok && (item = cJSON_GetObjectItemCaseSensitive(root, "step"))) {
        double v = cJSON_GetNumberValue(item);
        if (!cJSON_IsNumber(item) || v < -100 || v > 100) {
            ok = fail(err, err_len, "step must be -100..100");
        } else {
            double b = next.brightness + v;
            next.brightness = (uint8_t)(b < 0 ? 0 : b > 100 ? 100 : b + 0.5);
        }
    }
    if (ok && (item = cJSON_GetObjectItemCaseSensitive(root, "brightness"))) {
        double v = cJSON_GetNumberValue(item);
        if (!cJSON_IsNumber(item) || v < 0 || v > 100) {
            ok = fail(err, err_len, "brightness must be 0..100");
        } else {
            next.brightness = (uint8_t)(v + 0.5);
        }
    }
    cJSON_Delete(root);
    if (ok) *settings = next;
    return ok;
}

int led_status_json(const led_settings_t *settings, const led_status_info_t *info, char *buf, size_t len)
{
    char color[8];
    led_color_to_hex(settings->color, color);
    int n = snprintf(buf, len, "{\"board\":\"%s\",\"effect\":\"%s\",\"effects\":[", info->board,
                     led_effect_id(settings->effect));
    for (int i = 0; i < LED_EFFECT_COUNT && n >= 0 && (size_t)n < len; ++i) {
        n += snprintf(buf + n, len - n, "%s{\"id\":\"%s\",\"label\":\"%s\",\"color\":%s}", i ? "," : "",
                      k_effects[i].id, k_effects[i].label, k_effects[i].uses_color ? "true" : "false");
    }
    if (n >= 0 && (size_t)n < len) {
        n += snprintf(buf + n, len - n, "],\"palette\":[");
    }
    for (int i = 0; i < LED_PALETTE_SIZE && n >= 0 && (size_t)n < len; ++i) {
        char hex[8];
        led_color_to_hex(led_palette[i], hex);
        n += snprintf(buf + n, len - n, "%s\"%s\"", i ? "," : "", hex);
    }
    if (n >= 0 && (size_t)n < len) {
        n += snprintf(buf + n, len - n, "],\"color\":\"%s\",\"brightness\":%u,\"ip\":\"%s\",\"hub\":%s}", color,
                      (unsigned)settings->brightness, info->ip, info->hub_connected ? "true" : "false");
    }
    return n;
}
