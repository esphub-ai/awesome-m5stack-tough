// SPDX-License-Identifier: MIT
// ToughC5 board layer. M5Unified (BOARD_ID 33, set by the build) brings up the M5PM1
// power manager, the M5IOE1 expander that switches the LCD power, reset and backlight,
// the 2.0" 320x240 ILI9342C panel and the CHSC6540 touch controller. The ToughC5 has
// no programmable LED, so led_web turns the screen into the lamp.
#include <M5Unified.h>

#include "eh_agent.h"
#include "esp_log.h"
#include "led_web.h"
#include "sdkconfig.h"

#if !CONFIG_SPIRAM
#error "ToughC5 LED Web keeps the tunnel's TLS buffers in PSRAM: set psram for m5stack/toughc5 in scripts/build.py"
#endif

static const char *TAG = "main";

// M5GFX backlight level (0..255, gamma 2.0 PWM through the M5IOE1): about 57% duty.
static constexpr uint8_t kBacklight = 192;

static void display_flush(int16_t x, int16_t y, int16_t w, int16_t h, const void *pixels)
{
    M5.Display.pushImage(x, y, w, h, static_cast<const lgfx::swap565_t *>(pixels));
}

static bool touch_read(int16_t *x, int16_t *y)
{
    lgfx::touch_point_t point;
    if (M5.Display.getTouch(&point, 1) == 0) return false;
    *x = point.x;
    *y = point.y;
    return true;
}

static const led_web_board_t kBoard = {
    .name = "ToughC5",
    .flush = display_flush,
    .touch = touch_read,
};

extern "C" void app_main(void)
{
    // First: it initializes NVS, where M5GFX keeps its board hint.
    ESP_ERROR_CHECK(eh_agent_start());

    auto cfg = M5.config();
    cfg.internal_imu = false;        // The ToughC5 has no IMU or microphone
    cfg.internal_mic = false;
    cfg.internal_spk = false;        // Keep the buzzer quiet
    cfg.external_display_value = 0;  // Do not probe Port A for extra displays
    M5.begin(cfg);
    if (M5.Display.width() < M5.Display.height()) M5.Display.setRotation(1);
    M5.Display.setBrightness(kBacklight);
    ESP_LOGI(TAG, "M5Unified board %d, screen %dx%d", (int)M5.getBoard(), (int)M5.Display.width(),
             (int)M5.Display.height());

    // Serve the web page at https://<device-slug>.esphub.sh as well as on the LAN, with
    // the tunnel's buffers in PSRAM.
    eh_tunnel_config_t tunnel = EH_TUNNEL_CONFIG_DEFAULT();
    esp_err_t err = eh_tunnel_enable(&tunnel);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esphub.sh tunnel disabled, LAN only: %s", esp_err_to_name(err));
    }

    ESP_ERROR_CHECK(led_web_start(&kBoard));
    ESP_ERROR_CHECK(eh_manage_wifi());
}
