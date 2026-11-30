# awesome-m5stack-tough

EspHub projects and firmware examples for the **M5Stack Tough** series (`m5stack/tough`, `m5stack/toughc5`).

## Supported Boards

| Board ID | Model | SoC | Flash | `m5_board_id` |
|---|---|---|---|---|
| `m5stack/tough` | M5Stack Tough | `esp32` | 16 MB (Quad) | `8` |
| `m5stack/toughc5` | M5Stack ToughC5 | `esp32c5` | 16 MB (Quad) | `33` |

## Projects

| Slug | Name | Boards | EspHub Project ID |
|---|---|---|---|
| `bar-graph` | Tough Bar Graph | `m5stack/tough`, `m5stack/toughc5` | `662937b3-d323-438e-b8f1-3c74fb409e85` |
| `touch-drag` | Tough Touch Drag | `m5stack/tough`, `m5stack/toughc5` | `2a640ec5-fb8f-4f4a-b7b5-177649736193` |

## Local Validation & Build

```bash
npm run validate
npm test
python3 scripts/build.py --all --out dist
```

## Return to EspHub Bootloader

For an in-app **Return to EspHub Bootloader** action, include `eh_agent.h` and call `eh_enter_bootloader()` after `eh_agent_start()` succeeds. The device restarts on success. If the call returns an error, report it in the application.
