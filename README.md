# DIY Smartwatch — Orbit Watch

An open-source smartwatch firmware project built around ESP32 hardware, with a watch-first interface and a planned Gadgetbridge integration.

> [!IMPORTANT]
> This repository is in a redesign transition. The current firmware still contains substantial DIY Phone-era code. The smartwatch-reboot branch establishes the new direction; it is not yet a finished Gadgetbridge-compatible watch. Do not flash this branch expecting a completed smartwatch.

## Current development hardware
The existing prototype target is the ESP32-2432S028R Cheap Yellow Display (CYD): ESP32 with Wi-Fi/BLE, 2.8-inch 320×240 resistive touch, and ILI9341/ST7789 build variants. Firmware uses Arduino, PlatformIO and LVGL 8.3.

The CYD is a development prototype, not the final wrist-worn form factor. A compact board, smaller display, battery/charging circuit and validated sensors will be needed for a practical wearable. Health features will only be advertised when matching sensors are installed and tested.

## Gadgetbridge compatibility
Gadgetbridge is an Android companion application. It does not provide a universal protocol for arbitrary DIY watches. BLE advertising or HID pairing alone does not enable Gadgetbridge notifications or media controls.

The plan is to implement a versioned BLE GATT protocol in this firmware and a matching device driver in a Gadgetbridge fork/upstream contribution. The interactive browser preview now demonstrates the intended display experience, but its sample alerts, caller and music track are fictional demo data. Until both sides exist, this firmware is not officially supported by Gadgetbridge. See WATCH_OS_DESIGN.md and GADGETBRIDGE_PROTOCOL.md.

## Planned watch experience
- Display-first experience: configurable watch faces, phone notifications, incoming-call display and music metadata/playback controls
- Notification timeline, quick panel, timer, stopwatch, alarms and settings
- No step counter or health dashboard is planned for the current CYD prototype
- Gadgetbridge-backed phone notifications, calls and media controls only after the Android driver and firmware protocol are implemented and tested
- Browser companion for setup, diagnostics and firmware updates

## Repository map
- src/main.cpp — current ESP32 firmware; migration in progress
- include/board_config.h — existing CYD pin map
- platformio.ini — ILI9341 and ST7789 PlatformIO environments
- index.html — browser firmware tool; rebranding in progress
- WATCH_OS_DESIGN.md — product, UI and architecture decisions
- GADGETBRIDGE_PROTOCOL.md — draft BLE integration contract
- PROJECT_HANDOFF.md — current status, decisions, tests and next tasks

## Build the existing prototype
Requires PlatformIO Core:

    pio run -e cyd_ili9341
    pio run -e cyd_st7789

A successful build does not prove physical display, touch, BLE pairing or Gadgetbridge functionality. Those require tests on the actual board and Android phone.

## Project status
See PROJECT_HANDOFF.md for the latest work status and next steps.
