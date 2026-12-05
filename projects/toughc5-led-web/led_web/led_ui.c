// SPDX-License-Identifier: MIT
// The ToughC5 has no programmable LED, so the left half of the screen is the lamp:
// a glowing orb in the live color. The right half shows the effect, the color and the
// brightness with -/+ touch buttons; the bottom shows the web address.
#include "led_ui.h"

#include <stdio.h>
#include <string.h>

#include "lvgl.h"

#define REFRESH_MS 40

// Lamp: an orb with three fading halo rings, centred in the left touch target.
#define LAMP_CX 86
#define LAMP_CY 94
#define ORB_D 124
#define HALO1_D 138
#define HALO2_D 152
#define HALO3_D 166
#define LAMP_ZONE_W 168
#define LAMP_ZONE_H 186

// Right column
#define COL_X 174
#define DOT_SIZE 8
#define BTN_Y 140
#define BTN_W 64
#define BTN_H 40
#define BTN_GAP 10
#define BAR_W (2 * BTN_W + BTN_GAP)

#define BG 0x0c0d10
#define TEXT 0xffffff
#define MUTED 0x8b8e98
#define DIM 0x3a3d45
#define ONLINE 0x4cd964
#define OFF_ORB 0x15171c

static led_ui_reader_t s_read;
static lv_obj_t *s_halo3;
static lv_obj_t *s_halo2;
static lv_obj_t *s_halo1;
static lv_obj_t *s_orb;
static lv_obj_t *s_name;
static lv_obj_t *s_dots[LED_EFFECT_COUNT];
static lv_obj_t *s_swatch;
static lv_obj_t *s_color;
static lv_obj_t *s_brightness;
static lv_obj_t *s_bar;
static lv_obj_t *s_minus;
static lv_obj_t *s_plus;
static lv_obj_t *s_wifi;
static lv_obj_t *s_hub;
static led_ui_status_t s_shown;
static bool s_first = true;

led_zone_t led_ui_zone(int x, int y)
{
    if (x >= 0 && x < LAMP_ZONE_W && y >= 0 && y < LAMP_ZONE_H) return LED_ZONE_LAMP;
    // The -/+ targets are a little larger than the drawn buttons.
    if (y >= BTN_Y - 8 && y < BTN_Y + BTN_H + 8) {
        if (x >= COL_X - 6 && x < COL_X + BTN_W + BTN_GAP / 2) return LED_ZONE_DIMMER;
        if (x >= COL_X + BTN_W + BTN_GAP / 2 && x < LED_UI_WIDTH) return LED_ZONE_BRIGHTER;
    }
    return LED_ZONE_NONE;
}

static lv_obj_t *plain_obj(lv_obj_t *parent)
{
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    return obj;
}

static lv_obj_t *circle(lv_obj_t *parent, lv_coord_t d)
{
    lv_obj_t *obj = plain_obj(parent);
    lv_obj_set_size(obj, d, d);
    lv_obj_set_pos(obj, LAMP_CX - d / 2, LAMP_CY - d / 2);
    lv_obj_set_style_radius(obj, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    return obj;
}

static lv_obj_t *label(lv_obj_t *parent, const lv_font_t *font, uint32_t color, lv_coord_t x, lv_coord_t y)
{
    lv_obj_t *obj = lv_label_create(parent);
    lv_obj_set_style_text_font(obj, font, 0);
    lv_obj_set_style_text_color(obj, lv_color_hex(color), 0);
    lv_obj_set_pos(obj, x, y);
    return obj;
}

static lv_obj_t *button(lv_obj_t *parent, lv_coord_t x, const char *symbol)
{
    lv_obj_t *obj = plain_obj(parent);
    lv_obj_set_size(obj, BTN_W, BTN_H);
    lv_obj_set_pos(obj, x, BTN_Y);
    lv_obj_set_style_radius(obj, 10, 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(obj, lv_color_hex(0x1c1f26), 0);
    lv_obj_set_style_border_width(obj, 1, 0);
    lv_obj_set_style_border_color(obj, lv_color_hex(0x2c3039), 0);
    lv_obj_t *text = label(obj, &lv_font_montserrat_20, TEXT, 0, 0);
    lv_label_set_text(text, symbol);
    lv_obj_center(text);
    return obj;
}

static lv_color_t to_lv(led_rgb_t c)
{
    return lv_color_make(c.r, c.g, c.b);
}

static void show_pressed(lv_obj_t *btn, bool pressed)
{
    lv_obj_set_style_bg_color(btn, lv_color_hex(pressed ? 0x3b414e : 0x1c1f26), 0);
    lv_obj_set_style_border_color(btn, lv_color_hex(pressed ? 0x8b8e98 : 0x2c3039), 0);
}

static void refresh(lv_timer_t *timer)
{
    (void)timer;
    led_ui_status_t now = {0};
    s_read(&now);
    const led_settings_t *set = &now.settings;
    const led_settings_t *was = &s_shown.settings;
    bool off = set->effect == LED_EFFECT_OFF || set->brightness == 0;
    if (off) now.live = (led_rgb_t){0, 0, 0};

    if (s_first || set->effect != was->effect) {
        lv_label_set_text(s_name, led_effect_label(set->effect));
        for (int i = 0; i < LED_EFFECT_COUNT; ++i) {
            lv_obj_set_style_bg_color(s_dots[i], lv_color_hex(i == (int)set->effect ? TEXT : DIM), 0);
        }
    }
    if (s_first || set->effect != was->effect || memcmp(&set->color, &was->color, sizeof(set->color)) != 0) {
        char hex[8];
        led_color_to_hex(set->color, hex);
        // Muted while the effect has its own colors; holding the lamp switches to Solid.
        lv_label_set_text(s_color, hex);
        lv_obj_set_style_text_color(s_color, lv_color_hex(led_effect_uses_color(set->effect) ? TEXT : MUTED), 0);
        lv_obj_set_style_bg_color(s_swatch, to_lv(set->color), 0);
    }
    if (s_first || set->brightness != was->brightness) {
        lv_label_set_text_fmt(s_brightness, "Brightness %u%%", (unsigned)set->brightness);
        lv_bar_set_value(s_bar, set->brightness, LV_ANIM_OFF);
    }
    if (s_first || strcmp(now.ip, s_shown.ip) != 0) {
        if (now.ip[0]) {
            lv_label_set_text_fmt(s_wifi, LV_SYMBOL_WIFI "  http://%s/", now.ip);
            lv_obj_set_style_text_color(s_wifi, lv_color_hex(TEXT), 0);
        } else {
            lv_label_set_text(s_wifi, LV_SYMBOL_WIFI "  Connecting...");
            lv_obj_set_style_text_color(s_wifi, lv_color_hex(MUTED), 0);
        }
    }
    if (s_first || now.hub_connected != s_shown.hub_connected) {
        lv_obj_set_style_text_color(s_hub, lv_color_hex(now.hub_connected ? ONLINE : MUTED), 0);
    }

    bool live_changed = s_first || memcmp(&now.live, &s_shown.live, sizeof(now.live)) != 0;
    bool off_changed = s_first || off != (s_shown.settings.effect == LED_EFFECT_OFF || was->brightness == 0);
    if (live_changed || off_changed) {
        lv_obj_set_style_bg_color(s_orb, off ? lv_color_hex(OFF_ORB) : to_lv(now.live), 0);
        lv_obj_set_style_bg_color(s_halo1, to_lv(now.live), 0);
        lv_obj_set_style_bg_color(s_halo2, to_lv(now.live), 0);
        lv_obj_set_style_bg_color(s_halo3, to_lv(now.live), 0);
    }
    if (off_changed) {
        lv_obj_set_style_bg_opa(s_halo1, off ? LV_OPA_TRANSP : LV_OPA_40, 0);
        lv_obj_set_style_bg_opa(s_halo2, off ? LV_OPA_TRANSP : LV_OPA_20, 0);
        lv_obj_set_style_bg_opa(s_halo3, off ? LV_OPA_TRANSP : LV_OPA_10, 0);
    }
    if (s_first || now.pressed != s_shown.pressed || off_changed) {
        bool lamp = now.pressed == LED_ZONE_LAMP;
        lv_obj_set_style_border_width(s_orb, lamp ? 3 : (off ? 2 : 0), 0);
        lv_obj_set_style_border_color(s_orb, lv_color_hex(lamp ? TEXT : 0x2a2d35), 0);
        show_pressed(s_minus, now.pressed == LED_ZONE_DIMMER);
        show_pressed(s_plus, now.pressed == LED_ZONE_BRIGHTER);
    }
    s_shown = now;
    s_first = false;
}

void led_ui_create(led_ui_reader_t read)
{
    s_read = read;
    lv_obj_t *scr = lv_scr_act();
    lv_obj_set_style_bg_color(scr, lv_color_hex(BG), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);

    s_halo3 = circle(scr, HALO3_D);
    s_halo2 = circle(scr, HALO2_D);
    s_halo1 = circle(scr, HALO1_D);
    s_orb = circle(scr, ORB_D);

    s_name = label(scr, &lv_font_montserrat_28, TEXT, COL_X, 16);
    lv_obj_set_width(s_name, LED_UI_WIDTH - COL_X - 4);
    lv_label_set_long_mode(s_name, LV_LABEL_LONG_CLIP);
    for (int i = 0; i < LED_EFFECT_COUNT; ++i) {
        s_dots[i] = plain_obj(scr);
        lv_obj_set_size(s_dots[i], DOT_SIZE, DOT_SIZE);
        lv_obj_set_pos(s_dots[i], COL_X + 2 + i * 16, 56);
        lv_obj_set_style_radius(s_dots[i], LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(s_dots[i], LV_OPA_COVER, 0);
    }

    s_swatch = plain_obj(scr);
    lv_obj_set_size(s_swatch, 14, 14);
    lv_obj_set_pos(s_swatch, COL_X + 1, 78);
    lv_obj_set_style_radius(s_swatch, 4, 0);
    lv_obj_set_style_bg_opa(s_swatch, LV_OPA_COVER, 0);
    s_color = label(scr, &lv_font_montserrat_14, TEXT, COL_X + 22, 77);

    s_brightness = label(scr, &lv_font_montserrat_16, TEXT, COL_X, 102);
    s_bar = lv_bar_create(scr);
    lv_obj_set_size(s_bar, BAR_W, 6);
    lv_obj_set_pos(s_bar, COL_X, 125);
    lv_bar_set_range(s_bar, 0, 100);
    lv_obj_set_style_bg_color(s_bar, lv_color_hex(0x23262e), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_bar, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_color(s_bar, lv_color_hex(0xd8dae0), LV_PART_INDICATOR);
    lv_obj_set_style_anim_time(s_bar, 0, 0);

    s_minus = button(scr, COL_X, LV_SYMBOL_MINUS);
    s_plus = button(scr, COL_X + BTN_W + BTN_GAP, LV_SYMBOL_PLUS);

    lv_obj_t *rule = plain_obj(scr);
    lv_obj_set_size(rule, LED_UI_WIDTH - 24, 1);
    lv_obj_set_pos(rule, 12, 192);
    lv_obj_set_style_bg_opa(rule, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(rule, lv_color_hex(0x23262e), 0);

    s_wifi = label(scr, &lv_font_montserrat_16, MUTED, 12, 199);
    lv_obj_set_width(s_wifi, 236);
    lv_label_set_long_mode(s_wifi, LV_LABEL_LONG_DOT);
    s_hub = label(scr, &lv_font_montserrat_14, MUTED, 0, 200);
    lv_label_set_text(s_hub, "EspHub");
    lv_obj_align(s_hub, LV_ALIGN_TOP_RIGHT, -12, 200);

    lv_obj_t *hint = label(scr, &lv_font_montserrat_14, MUTED, 12, 220);
    lv_label_set_text(hint, "Tap lamp: next effect    Hold: next color");

    refresh(NULL);
    lv_timer_create(refresh, REFRESH_MS, NULL);
}
