# ToughC5 LED Web

Turn the 2.0" touch screen of an M5Stack ToughC5 into a lamp you control from the screen, a web page or EspHub.

The ToughC5 has no programmable LED. The closest thing to a lamp is the screen, so this app draws the lamp there: the left half is a glowing orb in the live color of the effect. The brightness dims the orb the way PWM dims an LED (the color is scaled by brightness^(1/2.2), so 50% gives half the light of 100%). The backlight stays at a fixed level so the status stays readable.

## On the screen

| Touch | Result |
|---|---|
| Tap the orb | Next effect: Rainbow, Breathe, Solid, Blink, Candle, Off |
| Hold the orb for 0.7 s | Next palette color. Rainbow, Candle and Off switch to Solid so the color shows. |
| Tap `-` or `+` | Brightness down or up by 10% |

The right half shows the effect, the color, the brightness and the `-`/`+` buttons. The bottom line shows the web address (or "Connecting...") and whether EspHub is online. Settings are saved 2 s after the last change and restored at boot.

The power button is left to the M5PM1 power manager: a click powers on or resets, a double-click powers off. The app does not use or change it.

## Web page

- LAN: `http://<device-ip>/`, shown on the screen once Wi-Fi is up.
- Anywhere: `https://<device-slug>.esphub.sh` through the EspHub tunnel, signed in with the EspHub account that owns the device. The tunnel keeps its TLS buffers in the ToughC5's 8 MB PSRAM.

The page polls the device every 2 s, so changes made on the screen show up in the browser.

### API

| Method | Path | Body | Response |
|---|---|---|---|
| `GET` | `/api/state` | | Status JSON |
| `POST` | `/api/state` | `{"effect":"solid","color":"#00ff88","brightness":50}`, `{"next":"effect"}`, `{"next":"color"}` or `{"step":-10}`. Absent fields are kept. | Status JSON, or `400` with `{"ok":false,"error":...}` |

Status JSON: `{"board":"ToughC5","effect":"solid","effects":[...],"palette":[...],"color":"#00ff88","brightness":50,"ip":"192.168.1.42","hub":true}`.

## EspHub

- `devices_send` payloads: `"status"`, `"next"`, or the same object as `POST /api/state`. A message with an ID gets the status JSON as its reply (read it with `logs_read`).
- Console command: `led [status|next|effect <name>|color <#rrggbb|next>|brightness <0..100|+N|-N>]`.
- Every change is logged with `ESP_LOGI` and sent as an `led_state` event with its source (`touch`, `web`, `esphub` or `command`).

## Hardware

M5Unified and M5GFX (MIT, M5Stack) drive the board with `BOARD_ID` 33 (`board_M5ToughC5`): they power the LCD through the M5IOE1 expander, set the backlight through its PWM channel and read the touch panel. No vendor source is copied into this project.

| Part | Connection |
|---|---|
| ILI9342C 320x240 LCD | SPI: SCK G9, MOSI G7, MISO G8, CS G25, DC G26. Power, reset and backlight on M5IOE1 PYG5, PYG4 and PYG10. |
| CHSC6540 touch (0x2E) | I2C SDA G2, SCL G3, shared with the M5PM1 (0x6E) and M5IOE1 (0x4F) |

Pin sources: the PinMap section of the [ToughC5 documentation](https://docs.m5stack.com/en/core/ToughC5) and the ToughC5 board data in M5GFX 0.3.0 (`src/board_detect/m5/generated/esp32c5_board_data.hpp`), which agree.

## Build

`scripts/build.py` builds this project for `m5stack/toughc5` with ESP-IDF 5.5.4, PSRAM enabled and the 8 MiB app slot. The `led_web` component holds the hardware-independent code (`led_logic.c`, `led_ui.c` with LVGL 8.3.11, `led_web_app.c` and `web_ui.html`); `main.cpp` is the M5Unified board layer.
