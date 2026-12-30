# DIY Smartwatch — Orbit Watch

An open-source smartwatch firmware project built around ESP32 hardware, with a watch-first interface and a planned Gadgetbridge integration.

> [!IMPORTANT]
> This repository is in a redesign transition. The current firmware still contains substantial DIY Phone-era code. The smartwatch-reboot branch establishes the new direction; it is not yet a finished Gadgetbridge-compatible watch. Do not flash this branch expecting a completed smartwatch.

## Current development hardware
The existing prototype target is the ESP32-2432S028R Cheap Yellow Display (CYD): ESP32 with Wi-Fi/BLE, 2.8-inch 320×240 resistive touch, and ILI9341/ST7789 build variants. Firmware uses Arduino, PlatformIO and LVGL 8.3.

The CYD is a development prototype, not the final wrist-worn form factor. A compact board, smaller display, battery/charging circuit and validated sensors will be needed for a practical wearable. Health features will only be advertised when matching sensors are installed and tested.

## Gadgetbridge compatibility
Gadgetbridge is an Android companion application. It does not provide a universal protocol for arbitrary DIY watches. BLE advertising or HID pairing alone does not enable Gadgetbridge notifications or media controls.

The plan is to implement a versioned BLE GATT protocol in this firmware and a matching device driver in a Gadgetbridge fork/upstream contribution. The actual CYD firmware now has an initial display-first LVGL UI pass, including a redesigned watch face, notification screen and honest media empty state. A browser preview is also available, but it is only a concept demo. The BLE GATT handler is still a scaffold and matching Gadgetbridge device support does not exist, so live phone data is not available. See WATCH_OS_DESIGN.md, GADGETBRIDGE_PROTOCOL.md and PROJECT_HANDOFF.md.

## Planned watch experience
- Display-first experience: configurable watch faces, phone notifications, incoming-call display and music metadata/playback controls
- Notification timeline, quick panel, timer, stopwatch, alarms and settings
- No step counter or health dashboard is planned for the current CYD prototype
- Gadgetbridge-backed phone notifications, calls and media controls only after the Android driver and firmware protocol are implemented and tested
- Browser companion for setup, diagnostics and firmware updates

## Repository map
- src/main.cpp — current ESP32 firmware and LVGL watch UI; migration in progress
- include/board_config.h — existing CYD pin map
- platformio.ini — ILI9341 and ST7789 PlatformIO environments
- index.html — browser firmware tool; rebranding in progress
- WATCH_OS_DESIGN.md — product, UI and architecture decisions
- M3_EXPRESSIVE_UI_IMPLEMENTATION_PROMPT.md — reusable prompt for redesigning the actual firmware UI
- GADGETBRIDGE_PROTOCOL.md — draft BLE integration contract
- PROJECT_HANDOFF.md — current status, decisions, tests and next tasks

## Material 3 Expressive UI direction
The firmware UI is being adapted to Material 3 Expressive principles within the constraints of LVGL 8.3 and the 320×240 CYD display. The current firmware changes are an initial pass, not a complete redesign of every screen. The reusable implementation prompt documents the scope and design constraints. It applies to the watch firmware UI only; Gadgetbridge remains the intended Android companion.

## Build the existing prototype
Requires PlatformIO Core:

    pio run -e cyd_ili9341
    pio run -e cyd_st7789

A successful build does not prove physical display, touch, BLE pairing or Gadgetbridge functionality. Those require tests on the actual board and Android phone.

## Project status
See PROJECT_HANDOFF.md for the latest work status and next steps.
