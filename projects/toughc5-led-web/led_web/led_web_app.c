// SPDX-License-Identifier: MIT
// ToughC5 LED Web: the screen is the lamp. Touch cycles its effects and colors, and
// a web page, the led command and EspHub messages change the effect, color and
// brightness.
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "eh_agent.h"
#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "lvgl.h"
#include "led_logic.h"
#include "led_ui.h"
#include "led_web.h"
#include "nvs.h"

#define UI_TASK_PERIOD_MS 10
#define LVGL_TICK_MS 2
#define LVGL_BUF_LINES 24
#define SAVE_DELAY_MS 2000 // Wait for the last change before writing flash
#define MAX_BODY_BYTES 256
#define NVS_NAMESPACE "led_web"
#define NVS_KEY "settings"
#define NVS_VERSION 1

static const char *TAG = "led_web";

extern const char web_ui_html_start[] asm("_binary_web_ui_html_start");
extern const char web_ui_html_end[] asm("_binary_web_ui_html_end");

static const led_web_board_t *s_board;
static SemaphoreHandle_t s_lock;
static led_settings_t s_settings; // Guarded by s_lock
static bool s_unsaved;            // Guarded by s_lock
static int64_t s_changed_ms;      // Guarded by s_lock
static led_zone_t s_pressed;      // Only used by the UI task

static int64_t now_ms(void)
{
    return esp_timer_get_time() / 1000;
}

// ------------------------------------------------------------- settings ---

typedef struct {
    uint8_t version;
    uint8_t effect;
    uint8_t r, g, b;
    uint8_t brightness;
} saved_settings_t;

static void settings_load(void)
{
    s_settings = LED_SETTINGS_DEFAULT();
    nvs_handle_t nvs;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &nvs) != ESP_OK) return;
    saved_settings_t saved;
    size_t size = sizeof(saved);
    if (nvs_get_blob(nvs, NVS_KEY, &saved, &size) == ESP_OK && size == sizeof(saved) &&
        saved.version == NVS_VERSION && saved.effect < LED_EFFECT_COUNT && saved.brightness <= 100) {
        s_settings = (led_settings_t){
            .effect = (led_effect_t)saved.effect,
            .color = {saved.r, saved.g, saved.b},
            .brightness = saved.brightness,
        };
    }
    nvs_close(nvs);
}

static void settings_save(const led_settings_t *settings)
{
    saved_settings_t saved = {
        .version = NVS_VERSION,
        .effect = (uint8_t)settings->effect,
        .r = settings->color.r,
        .g = settings->color.g,
        .b = settings->color.b,
        .brightness = settings->brightness,
    };
    nvs_handle_t nvs;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &nvs);
    if (err == ESP_OK) {
        err = nvs_set_blob(nvs, NVS_KEY, &saved, sizeof(saved));
        if (err == ESP_OK) err = nvs_commit(nvs);
        nvs_close(nvs);
    }
    if (err != ESP_OK) ESP_LOGW(TAG, "Saving the settings failed: %s", esp_err_to_name(err));
}

static led_settings_t settings_get(void)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    led_settings_t copy = s_settings;
    xSemaphoreGive(s_lock);
    return copy;
}

static void settings_changed(const led_settings_t *before, const led_settings_t *after, const char *source)
{
    if (memcmp(before, after, sizeof(*after)) == 0) return;
    char color[8];
    led_color_to_hex(after->color, color);
    ESP_LOGI(TAG, "%s: effect=%s color=%s brightness=%u%%", source, led_effect_id(after->effect), color,
             (unsigned)after->brightness);
    char event[128];
    snprintf(event, sizeof(event), "{\"effect\":\"%s\",\"color\":\"%s\",\"brightness\":%u,\"source\":\"%s\"}",
             led_effect_id(after->effect), color, (unsigned)after->brightness, source);
    eh_event("led_state", event);
}

// Applies a JSON update under the lock. source names the caller in the log and event.
static bool settings_apply_json(const char *json, const char *source, char *err, size_t err_len)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    led_settings_t before = s_settings;
    bool ok = led_settings_apply_json(&s_settings, json, err, err_len);
    led_settings_t after = s_settings;
    if (ok && memcmp(&before, &after, sizeof(after)) != 0) {
        s_unsaved = true;
        s_changed_ms = now_ms();
    }
    xSemaphoreGive(s_lock);
    if (ok) settings_changed(&before, &after, source);
    return ok;
}

static void get_ip(char *buf, size_t len)
{
    buf[0] = '\0';
    esp_netif_t *sta = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    esp_netif_ip_info_t info;
    if (sta && esp_netif_get_ip_info(sta, &info) == ESP_OK && info.ip.addr != 0) {
        snprintf(buf, len, IPSTR, IP2STR(&info.ip));
    }
}

static int status_json(char *buf, size_t len)
{
    char ip[16];
    get_ip(ip, sizeof(ip));
    led_settings_t settings = settings_get();
    led_status_info_t info = {.board = s_board->name, .ip = ip, .hub_connected = eh_connected()};
    return led_status_json(&settings, &info, buf, len);
}

// ----------------------------------------------------- EspHub messages ---

// devices_send payloads: "status", "next", or an object for led_settings_apply_json().
// Every message with an ID gets the status, or {"ok":false,"error":...}, as the reply.
static void handle_hub_messages(void)
{
    char *raw;
    while ((raw = eh_message_receive()) != NULL) {
        cJSON *envelope = cJSON_Parse(raw);
        free(raw);
        if (!envelope) continue;
        const char *id = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(envelope, "id"));
        const cJSON *payload = cJSON_GetObjectItemCaseSensitive(envelope, "payload");
        char err[64] = "";
        bool ok = true;
        if (cJSON_IsString(payload) && strcmp(payload->valuestring, "next") == 0) {
            ok = settings_apply_json("{\"next\":\"effect\"}", "esphub", err, sizeof(err));
        } else if (cJSON_IsObject(payload)) {
            char *text = cJSON_PrintUnformatted(payload);
            ok = text && settings_apply_json(text, "esphub", err, sizeof(err));
            cJSON_free(text);
        }
        if (id) {
            char *reply = malloc(LED_STATUS_JSON_MAX);
            if (reply) {
                if (ok) {
                    status_json(reply, LED_STATUS_JSON_MAX);
                } else {
                    snprintf(reply, LED_STATUS_JSON_MAX, "{\"ok\":false,\"error\":\"%s\"}", err);
                }
                eh_message_send(reply, id);
                free(reply);
            }
        }
        cJSON_Delete(envelope);
    }
}

// ------------------------------------------------------- screen and touch ---

static void read_ui_status(led_ui_status_t *status)
{
    led_settings_t settings = settings_get();
    status->settings = settings;
    status->live = led_screen_color(led_effect_color(&settings, (uint64_t)now_ms()), settings.brightness);
    get_ip(status->ip, sizeof(status->ip));
    status->hub_connected = eh_connected();
    status->pressed = s_pressed;
}

static void lvgl_flush(lv_disp_drv_t *drv, const lv_area_t *area, lv_color_t *pixels)
{
    s_board->flush(area->x1, area->y1, area->x2 - area->x1 + 1, area->y2 - area->y1 + 1, pixels);
    lv_disp_flush_ready(drv);
}

static void lvgl_tick(void *arg)
{
    (void)arg;
    lv_tick_inc(LVGL_TICK_MS);
}

static esp_err_t lvgl_init(void)
{
    const size_t buf_pixels = LED_UI_WIDTH * LVGL_BUF_LINES;
    lv_color_t *buf1 = heap_caps_malloc(buf_pixels * sizeof(lv_color_t), MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    lv_color_t *buf2 = heap_caps_malloc(buf_pixels * sizeof(lv_color_t), MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (!buf1 || !buf2) {
        free(buf1);
        free(buf2);
        return ESP_ERR_NO_MEM;
    }

    lv_init();
    static lv_disp_draw_buf_t draw_buf;
    static lv_disp_drv_t disp_drv;
    lv_disp_draw_buf_init(&draw_buf, buf1, buf2, buf_pixels);
    lv_disp_drv_init(&disp_drv);
    disp_drv.draw_buf = &draw_buf;
    disp_drv.flush_cb = lvgl_flush;
    disp_drv.hor_res = LED_UI_WIDTH;
    disp_drv.ver_res = LED_UI_HEIGHT;
    lv_disp_drv_register(&disp_drv);

    const esp_timer_create_args_t tick_args = {.callback = lvgl_tick, .name = "lvgl_tick"};
    esp_timer_handle_t tick;
    esp_err_t err = esp_timer_create(&tick_args, &tick);
    if (err == ESP_OK) err = esp_timer_start_periodic(tick, LVGL_TICK_MS * 1000);
    return err;
}

static bool touch_sample(led_zone_t *zone)
{
    int16_t x = 0, y = 0;
    bool pressed = s_board->touch(&x, &y);
    *zone = pressed ? led_ui_zone(x, y) : LED_ZONE_NONE;
    return pressed;
}

// Owns LVGL, the panel and the touch controller: touch, EspHub messages, saving and drawing.
static void ui_task(void *arg)
{
    (void)arg;
    led_ui_create(read_ui_status);
    led_zone_t zone;
    led_touch_t touch;
    led_touch_init(&touch, touch_sample(&zone), (uint64_t)now_ms());
    unsigned tick = 0;
    while (1) {
        int64_t now = now_ms();
        bool pressed = touch_sample(&zone);
        const char *action = led_touch_action(led_touch_update(&touch, pressed, zone, (uint64_t)now));
        if (action) settings_apply_json(action, "touch", NULL, 0);
        s_pressed = led_touch_active_zone(&touch);

        xSemaphoreTake(s_lock, portMAX_DELAY);
        led_settings_t settings = s_settings;
        bool save = s_unsaved && now - s_changed_ms >= SAVE_DELAY_MS;
        if (save) s_unsaved = false;
        xSemaphoreGive(s_lock);
        if (save) settings_save(&settings);

        if (++tick % 5 == 0) handle_hub_messages();
        lv_timer_handler();
        vTaskDelay(pdMS_TO_TICKS(UI_TASK_PERIOD_MS));
    }
}

// ------------------------------------------------------------ web server ---

static esp_err_t send_json(httpd_req_t *req, const char *status, const char *body)
{
    httpd_resp_set_status(req, status);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, body);
}

static esp_err_t send_status(httpd_req_t *req)
{
    char *body = malloc(LED_STATUS_JSON_MAX);
    if (!body) return httpd_resp_send_500(req);
    int n = status_json(body, LED_STATUS_JSON_MAX);
    esp_err_t err = (n > 0 && n < LED_STATUS_JSON_MAX) ? send_json(req, "200 OK", body) : httpd_resp_send_500(req);
    free(body);
    return err;
}

static esp_err_t handle_index(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, web_ui_html_start, web_ui_html_end - web_ui_html_start - 1);
}

static esp_err_t handle_get_state(httpd_req_t *req)
{
    return send_status(req);
}

static esp_err_t handle_post_state(httpd_req_t *req)
{
    if (req->content_len == 0 || req->content_len > MAX_BODY_BYTES) {
        return send_json(req, "400 Bad Request", "{\"ok\":false,\"error\":\"body must be 1..256 bytes\"}");
    }
    char body[MAX_BODY_BYTES + 1];
    size_t received = 0;
    while (received < req->content_len) {
        int r = httpd_req_recv(req, body + received, req->content_len - received);
        if (r == HTTPD_SOCK_ERR_TIMEOUT) continue;
        if (r <= 0) return ESP_FAIL;
        received += (size_t)r;
    }
    body[received] = '\0';
    char err[64];
    if (!settings_apply_json(body, "web", err, sizeof(err))) {
        char reply[96];
        snprintf(reply, sizeof(reply), "{\"ok\":false,\"error\":\"%s\"}", err);
        return send_json(req, "400 Bad Request", reply);
    }
    return send_status(req);
}

static esp_err_t start_web_server(void)
{
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.server_port = 80;
    config.max_open_sockets = 5;
    config.lru_purge_enable = true;
    config.stack_size = 5120;
    httpd_handle_t server;
    esp_err_t err = httpd_start(&server, &config);
    if (err != ESP_OK) return err;
    static const httpd_uri_t routes[] = {
        {.uri = "/", .method = HTTP_GET, .handler = handle_index},
        {.uri = "/api/state", .method = HTTP_GET, .handler = handle_get_state},
        {.uri = "/api/state", .method = HTTP_POST, .handler = handle_post_state},
    };
    for (size_t i = 0; i < sizeof(routes) / sizeof(routes[0]) && err == ESP_OK; ++i) {
        err = httpd_register_uri_handler(server, &routes[i]);
    }
    return err;
}

static void on_got_ip(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    (void)base;
    (void)id;
    const ip_event_got_ip_t *event = data;
    char ip[16], payload[64];
    snprintf(ip, sizeof(ip), IPSTR, IP2STR(&event->ip_info.ip));
    ESP_LOGI(TAG, "Web page: http://%s/", ip);
    snprintf(payload, sizeof(payload), "{\"url\":\"http://%s/\"}", ip);
    eh_event("web_ready", payload);
}

// ----------------------------------------------------------- led command ---

#define LED_USAGE "usage: led [status|next|effect <name>|color <#rrggbb|next>|brightness <0..100|+N|-N>]\n"

static int cmd_led(int argc, char **argv, eh_out_t *out)
{
    char json[64] = "";
    if (argc >= 2 && strcmp(argv[1], "next") == 0) {
        snprintf(json, sizeof(json), "{\"next\":\"effect\"}");
    } else if (argc == 3 && strcmp(argv[1], "effect") == 0) {
        snprintf(json, sizeof(json), "{\"effect\":\"%.16s\"}", argv[2]);
    } else if (argc == 3 && strcmp(argv[1], "color") == 0) {
        if (strcmp(argv[2], "next") == 0) {
            snprintf(json, sizeof(json), "{\"next\":\"color\"}");
        } else {
            snprintf(json, sizeof(json), "{\"color\":\"%.8s\"}", argv[2]);
        }
    } else if (argc == 3 && strcmp(argv[1], "brightness") == 0) {
        char *end;
        bool step = argv[2][0] == '+' || argv[2][0] == '-';
        long value = strtol(argv[2], &end, 10);
        if (!argv[2][0] || *end || value < -100 || value > 100 || (!step && value < 0)) {
            eh_outf(out, LED_USAGE);
            return 1;
        }
        snprintf(json, sizeof(json), step ? "{\"step\":%ld}" : "{\"brightness\":%ld}", value);
    } else if (argc > 2 || (argc == 2 && strcmp(argv[1], "status") != 0)) {
        eh_outf(out, LED_USAGE);
        return 1;
    }
    char err[64];
    if (json[0] && !settings_apply_json(json, "command", err, sizeof(err))) {
        eh_outf(out, "%s\n", err);
        return 1;
    }
    led_settings_t settings = settings_get();
    char color[8], ip[16];
    led_color_to_hex(settings.color, color);
    get_ip(ip, sizeof(ip));
    eh_outf(out, "effect=%s color=%s brightness=%u%%\n", led_effect_id(settings.effect), color,
            (unsigned)settings.brightness);
    eh_outf(out, "web: %s%s%s\n", ip[0] ? "http://" : "", ip[0] ? ip : "offline", ip[0] ? "/" : "");
    return 0;
}

// ----------------------------------------------------------------- start ---

esp_err_t led_web_start(const led_web_board_t *board)
{
    s_board = board;
    s_lock = xSemaphoreCreateMutex();
    if (!s_lock) return ESP_ERR_NO_MEM;
    settings_load();
    char color[8];
    led_color_to_hex(s_settings.color, color);
    ESP_LOGI(TAG, "%s: effect=%s color=%s brightness=%u%%", board->name, led_effect_id(s_settings.effect), color,
             (unsigned)s_settings.brightness);

    esp_err_t err = lvgl_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Screen setup failed: %s", esp_err_to_name(err));
        return err;
    }
    if (xTaskCreate(ui_task, "led_ui", 6144, NULL, 4, NULL) != pdPASS) return ESP_ERR_NO_MEM;

    err = eh_cmd_register("led", "Lamp: led [status|next|effect|color|brightness]", cmd_led);
    if (err != ESP_OK) ESP_LOGW(TAG, "led command not registered: %s", esp_err_to_name(err));

    err = start_web_server();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Web server failed: %s", esp_err_to_name(err));
        return err;
    }
    err = esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_got_ip, NULL);
    if (err != ESP_OK) ESP_LOGW(TAG, "IP event handler not registered: %s", esp_err_to_name(err));
    ESP_LOGI(TAG, "Web server on port 80");
    return ESP_OK;
}
