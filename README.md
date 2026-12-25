# DIY Phone — ESP32 CYD firmware

PlatformIO / Arduino firmware for ESP32-2432S028R using LVGL 8.3, TFT_eSPI and XPT2046.

> **Status: early firmware foundation, not a finished implementation of every requested feature.**
> This work is committed directly to `main`; no pull request was opened. Review the limitations below before flashing.

## Hardware

Common resistive CYD pin map:

| Peripheral | GPIO |
|---|---|
| TFT SCLK / MOSI / MISO | 14 / 13 / 12 |
| TFT CS / DC / backlight | 15 / 2 / 21 |
| XPT2046 CLK / MOSI / MISO | 25 / 32 / 39 |
| XPT2046 CS / IRQ | 33 / 36 |
| microSD CS | 5 |

The UI runs at 320×240 landscape after rotation. Check the actual panel controller on your board. The default build is ILI9341; a separate ST7789 environment is included.

## Build

```sh
pio run -e cyd_ili9341
pio run -e cyd_ili9341 -t upload
pio device monitor
```

For an ST7789 revision, use `cyd_st7789`. If colors or inversion are wrong, verify the controller and adjust the ST7789 inversion flag; board revisions are not interchangeable.

## Implemented in this revision

- LVGL black-theme launcher and top status bar (time, Wi-Fi, Bluetooth and Home).
- Wi-Fi scan, network selection, masked password textarea, LVGL keyboard, NVS credential save and boot reconnect.
- NTP clock/date view and saved clock-face selection (digital, terminal and text-based analog-style layouts).
- BLE HID peripheral service with keyboard, relative mouse and consumer-control report characteristics.
- BLE device scan/list.
- Editable home-lab device entries and a configurable HTTP POST adapter for a router API.

## Known gaps — these are not complete features

- Bluetooth Classic inquiry currently writes discovered names to USB serial, not to the on-screen list. Classic HID/audio host pairing and connection management are not implemented.
- BLE keyboard forwarding currently handles only a limited set of alphanumeric keycodes. Full modifiers, navigation keys and international layouts are not implemented.
- The trackpad view has click/sensitivity controls, but drag-to-relative-pointer conversion and the right-edge scroll strip are not implemented.
- The analog clock is a text layout, not a drawn dial. Stopwatch elapsed-time display and countdown timer are incomplete.
- Network devices are user-entered examples, not discovered automatically. The router action is inactive until a real endpoint is configured. Pi-hole integration is not included.
- GPS / NEO-6M, SD-card storage and automatic orientation switching are not implemented.

These limitations are stated explicitly rather than simulated with fake success messages. This is a firmware foundation, not yet the complete device described in the original specification.

## Configuration

Edit `src/main.cpp`:

- Replace the example `labDevices[]` with devices on a network you administer.
- Set `ROUTER_CONTROL_URL` to the exact documented endpoint of your router. The adapter substitutes `{ip}`, `{mac}` and `{action}`, and sends a JSON body. Router APIs differ; verify the endpoint and payload against your router's documentation.
- Set `ROUTER_BEARER_TOKEN` only if required. Do not commit real credentials or tokens to a public repository.

Wi-Fi credentials are stored in ESP32 NVS using Preferences.

## Notes

Many CYD variants have limited RAM and no PSRAM. Wi-Fi scanning, BLE and LVGL share resources; keep future UI callbacks non-blocking.
