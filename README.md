# awesome-m5stack-tough

EspHub projects and firmware examples for the **M5Stack Tough** series (`m5stack/tough`, `m5stack/toughc5`).

## On EspHub

[EspHub](https://esphub.ai) gives coding agents such as Claude Code, Codex, and Cursor MCP tools to build, wirelessly OTA-flash, roll back, and remotely access ESP32 boards. The projects in this repository are published to the EspHub catalog and can be installed over the air.

- **Board pages:** [M5Stack Tough](https://esphub.ai/boards/m5stack/tough) · [M5Stack ToughC5](https://esphub.ai/boards/m5stack/toughc5)
- **Project pages:** [ToughC5 LED Web](https://esphub.ai/projects/toughc5-led-web)
- **Compare:** [Wi-Fi 6 / Thread / Zigbee boards](https://esphub.ai/boards/best/esp32-wifi6-thread)
- **Browse:** [All M5Stack boards](https://esphub.ai/boards/m5stack) · [All ESP32 boards](https://esphub.ai/boards) · [All projects](https://esphub.ai/projects)

## Supported Boards

| Board ID | Model | SoC | Flash | `m5_board_id` |
|---|---|---|---|---|
| `m5stack/tough` | M5Stack Tough | `esp32` | 16 MB (Quad) | `8` |
| `m5stack/toughc5` | M5Stack ToughC5 | `esp32c5` | 16 MB (Quad) | `33` |

## Projects (1)

Arduino and UiFlow example ports are not carried in this repository. Projects here are native ESP-IDF apps: upstream ports pull their code through FetchContent with minimal patches.

| Slug | Name | Boards | EspHub Project ID |
|---|---|---|---|
| [`toughc5-led-web`](projects/toughc5-led-web) | ToughC5 LED Web | `m5stack/toughc5` | `45acdf2e-30d4-44fc-9d4f-95105f56a07b` |

### Official factory firmware

The ToughC5 factory firmware linked from the [ToughC5 documentation](https://docs.m5stack.com/en/core/ToughC5) is [m5stack/M5Tools](https://github.com/m5stack/M5Tools/tree/2d9b8b2edcfe554c36b930f682140fe2c033c468) (MIT, PlatformIO environment `m5tools_tough_c5`). It is an Arduino project, so it is not carried here; `toughc5-led-web` is this repository's ToughC5 demo.

## Local Validation & Build

```bash
npm run validate
npm test
python3 scripts/build.py --all --out dist
```

## Return to EspHub Bootloader

For an in-app **Return to EspHub Bootloader** action, include `eh_agent.h` and call `eh_enter_bootloader()` after `eh_agent_start()` succeeds. The device restarts on success. If the call returns an error, report it in the application.
