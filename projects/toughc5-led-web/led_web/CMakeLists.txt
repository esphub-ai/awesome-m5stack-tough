idf_component_register(
    SRCS led_logic.c led_ui.c led_web_app.c
    INCLUDE_DIRS include
    EMBED_TXTFILES web_ui.html
    REQUIRES eh_agent esp_http_server
    PRIV_REQUIRES esp_event esp_netif esp_timer json nvs_flash lvgl__lvgl)
