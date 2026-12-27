# DIY Phone

A DIY pocket-sized control panel built around the **ESP32-2432S028R “Cheap Yellow Display” (CYD)**. The firmware uses Arduino on PlatformIO, LVGL 8.3 for the interface, TFT_eSPI for the display, and XPT2046_Touchscreen for resistive touch input.

The project is designed as an expandable handheld dashboard: quick settings, Wi-Fi tools, Bluetooth HID controls, clocks, notifications, a system monitor, and a browser-based companion interface.

> [!IMPORTANT]
> **Build status is not the same as hardware validation.** GitHub Actions has successfully compiled both display-controller variants, packaged the firmware, validated the web-flasher manifest, and deployed the Pages site. The actual board, USB-to-serial bridge, display, touch calibration, Wi-Fi, and Bluetooth still need to be tested on the physical unit. Features described as partial or unimplemented below are not guaranteed to work.

## Contents

- [Project overview](#project-overview)
- [Hardware](#hardware)
- [Feature guide](#feature-guide)
- [Screen orientation](#screen-orientation)
- [Web companion and Lotus Share](#web-companion-and-lotus-share)
- [Browser firmware flasher](#browser-firmware-flasher)
- [Build from source](#build-from-source)
- [Configuration](#configuration)
- [Project structure](#project-structure)
- [Troubleshooting](#troubleshooting)
- [Known limitations](#known-limitations)
- [Roadmap ideas](#roadmap-ideas)
- [Contributing](#contributing)
- [License](#license)

## Project overview

| Item | Details |
|---|---|
| Target board | ESP32-2432S028R / compatible CYD |
| Display | 2.8-inch, 320 × 240, landscape |
| Display drivers | ILI9341 and ST7789 build variants |
| UI framework | LVGL 8.3.11 |
| Display library | TFT_eSPI 2.5.43 |
| Touch controller | XPT2046 resistive touch |
| Build system | PlatformIO + Arduino framework |
| Flash target | 4 MB |
| PSRAM | Not assumed; design for constrained memory |
| Default environment | `cyd_ili9341` |

This repository contains the embedded firmware and a GitHub Pages-based browser flasher / companion web interface. The browser does not compile the firmware: GitHub Actions builds the firmware binaries, then the browser transfers the selected images to the ESP32.

## Hardware

### Supported target

The default pin map targets the common ESP32-2432S028R CYD revision. CYD boards are sold in multiple revisions and clones, so check the actual display controller and pinout before flashing.

### Pin map

| Peripheral | Signal | GPIO |
|---|---|---:|
| TFT | SCLK | 14 |
| TFT | MOSI | 13 |
| TFT | MISO | 12 |
| TFT | CS | 15 |
| TFT | DC | 2 |
| TFT | Backlight | 21 |
| XPT2046 touch | CLK | 25 |
| XPT2046 touch | MOSI | 32 |
| XPT2046 touch | MISO | 39 |
| XPT2046 touch | CS | 33 |
| XPT2046 touch | IRQ | 36 |
| microSD | CS | 5 |

The pin definitions live in `include/board_config.h`. The default logical resolution is 320 × 240 and the base TFT rotation is 1 (landscape).

### Display variants

Two PlatformIO environments are configured:

- `cyd_ili9341` — default ILI9341 driver.
- `cyd_st7789` — ST7789 driver with TFT inversion enabled.

A successful compile does not identify the controller on your individual board. Choose the firmware that matches the actual display controller. A wrong selection can result in a blank or incorrectly rendered screen.

## Feature guide

The following status labels distinguish code that exists from functionality that has been validated on real hardware.

### Home screen and navigation

- LVGL-based interface with a dark visual style.
- Status area for time, Wi-Fi and Bluetooth state.
- Home screen / app launcher navigation.
- Gesture navigation: swipe left or right to change home faces, swipe up for the app launcher, and swipe down for Quick Controls.
- Reusable UI helpers for labels, buttons, cards and screen content.

### Quick Controls / Control Center

Open Quick Controls from the status-bar shortcut or by swiping down from the home screen.

- Wi-Fi status and a shortcut to disconnect or open Wi-Fi settings.
- Bluetooth on/off control.
- Screen-brightness slider, saved to ESP32 Preferences.
- Notifications and Clear all.
- Focus mode toggle, saved across restarts.
- System monitor, weather and personalization shortcuts.
- **Landscape screen orientation toggle:** switch between normal landscape and 180-degree upside-down landscape. The TFT and touch controller are rotated together, and the selection is saved in non-volatile preferences so it is restored after reboot.

The orientation control does not switch to portrait. Both choices remain landscape (320 × 240).

### Wi-Fi

- Station-mode connection to a Wi-Fi access point.
- Asynchronous network scanning and a selectable SSID list.
- Password entry through the on-screen keyboard.
- Saved network credentials using ESP32 Preferences (NVS).
- Reconnect using saved credentials at startup.
- Connection status surfaced in the UI.

Only connect to networks you own or are authorized to use. The firmware's example router/device entries are placeholders.

### Clock and time

- Network Time Protocol (NTP) synchronization using public time servers.
- Local timezone configured as ICT (UTC+7).
- Three selectable clock-face modes.
- Saved clock-face and home-screen preferences.
- Stopwatch and countdown timer screens exist, but their behavior/display is incomplete and should be treated as experimental.

### Bluetooth

- BLE HID peripheral advertised as **DIY Phone Remote**.
- HID services for keyboard, mouse and consumer-control reports.
- Media commands: play/pause, previous/next, volume and mute.
- Basic keyboard reports for supported lowercase letters and digits.
- Basic mouse left- and right-click reports.
- BLE advertisement discovery and an on-screen list of discovered devices.

Pair the CYD from the Bluetooth settings on the host device. This firmware is a BLE peripheral; it is not a complete Bluetooth host or a general-purpose Bluetooth pairing manager.

### Companion tools and system screens

- System monitor with heap / flash information.
- Weather screen with configurable location coordinates.
- Personalization controls for selected appearance and home-screen preferences.
- Notifications list and Focus mode.
- Companion screen with Wi-Fi power-save control.
- Experimental network-device / router controls.
- AI screen and configuration path for an OpenRouter-compatible API key/model.

Some screens are prototypes or depend on external services and configuration. Their presence in the interface does not mean every external integration is ready to use.

## Persistent settings and backups

The firmware stores device configuration in the ESP32's non-volatile Preferences (NVS), so supported settings survive power loss and restarts. This includes display orientation, brightness, appearance colors, clock and home-screen choices, weather location, widget visibility, Focus mode, and other configuration values. The firmware also periodically writes a configuration snapshot as a fallback; individual controls save immediately where implemented.

Open the companion Web UI and choose **Backup** to:

- **Export backup** — download a `diy-phone-backup-YYYY-MM-DD.json` file containing the supported settings.
- **Choose backup file** — select a previously exported JSON backup and import it. The device validates the format/version, saves the supported values, and restarts to apply them.

For privacy, backup files deliberately exclude Wi-Fi passwords and AI API keys. Those secrets remain in the device's local NVS and must be configured again on a replacement/reset device. Backups are for settings, not firmware, installed apps, notifications, or runtime data.

## Screen orientation

The orientation setting is in **Quick Controls → Screen: Normal / Screen: Upside down**.

- **Normal:** standard landscape orientation.
- **Upside down:** rotates the landscape display by 180 degrees; it does not become portrait.
- Touch coordinates are rotated with the TFT so the touchscreen should continue to line up with the visible controls.
- The choice is stored under the `screenFlip` preference and loaded before display and touch initialization.

If the picture rotates but touch does not line up on a particular clone, the touch controller or board pinout may differ from the common CYD layout. That needs physical calibration on the exact board.

## Web companion and Lotus Share

The repository's `index.html` contains the browser-based companion interface. When the firmware is running and connected to Wi-Fi, the device starts a local HTTP server on port 80. The displayed local address is the board's IP address.

The companion UI includes:

- **Dashboard** — device connection and control entry points.
- **Lotus Share** — browser-to-browser file transfer using WebRTC DataChannels.
- **Screen Mirror** — low-resolution screen preview and remote pointer input.
- **Backup & Restore** — export a versioned JSON backup of device preferences or import one to restore them; importing restarts the device to apply the saved configuration.

### Lotus Share design

The ESP32 is used as a lightweight signaling rendezvous. File bytes are intended to travel directly between browser peers over a WebRTC DataChannel rather than being relayed through the ESP32.

The web implementation includes peer discovery/signaling, transfer accept/reject, multi-file selection, progress reporting, chunking/backpressure, serialized writes and byte-count verification. Browser APIs and browser storage limits still apply; this is not unlimited storage or a cloud-hosted transfer service.

### Screen Mirror

The remote screen feature is designed for use on the same trusted local network. It uses a reduced 160 × 120 preview and supports remote pointer input.

Pairing protections include a short PIN, temporary lockout after repeated incorrect attempts, a session token, an idle timeout and a touch-release timeout. The preview buffer is allocated for an active session rather than permanently.

> [!WARNING]
> The local companion server uses plain HTTP, not HTTPS. Do not expose its port directly to the public internet or use it on an untrusted network. Pairing controls reduce accidental access but do not make an unencrypted local service suitable for hostile networks.

The screen mirror is a low-resolution preview, not a full-frame high-resolution video stream.

## Android USB flasher app

The repository also builds a native Android app that flashes the CYD directly over USB OTG.

- The APK bundles both ILI9341 and ST7789 firmware variants, so the firmware package matches the app build.
- Select the display controller, connect the CYD through a USB-C OTG adapter and data cable, grant Android USB permission, and start flashing.
- The app uses an Android USB serial driver for compatible CDC, CP210x and CH34x bridges.
- The app writes the bootloader, partition table, boot app, and application at the same addresses used by the browser flasher. It does not erase the NVS settings partition, so stored preferences and Wi-Fi credentials are intended to remain intact.
- Minimum Android version: 6.0 (API 23).

**Download:** open the repository's [Releases](https://github.com/beluuwuleo1/Diy-phone/releases) page and install `DIY-Phone-Flasher-v1.0.0.apk`. Android may ask you to allow installation from the browser or file manager used to open the APK.

The first APK is signed with the standard Android debug signing key so it can be installed without a private signing secret. Future updates signed with a different key may require uninstalling the earlier build first.

> [!WARNING]
> USB OTG and USB bridge compatibility varies by phone, adapter, cable, and CYD revision. The app build and protocol tests can be checked in GitHub Actions, but the actual first flash still needs a physical test with the target Android phone and board. If automatic download mode does not work, use the board's BOOT button as described in the app. Never unplug the board while a flash is in progress.

## Browser firmware flasher

**Live site:** https://beluuwuleo1.github.io/Diy-phone/

The GitHub Pages workflow builds the two firmware variants, packages the ESP32 images, validates the manifest and publishes the site.

### What gets flashed

The generated manifest describes four images and their flash offsets:

| Image | Flash address |
|---|---:|
| ESP32 bootloader | `0x1000` |
| Partition table | `0x8000` |
| Arduino boot app | `0xE000` |
| Application firmware | `0x10000` |

The workflow also creates merged images for each display target. The browser flasher validates the target manifest and image list before writing.

### Flashing checklist

1. Open the HTTPS Pages URL in a supported browser.
2. Select the display-controller variant that matches your board.
3. Connect the CYD using a known-good USB data cable.
4. Choose Connect and select the serial device when prompted.
5. Follow the flasher's on-screen instructions and keep the board connected until it reports completion.
6. Allow the board to restart, then check the display.

Use a stable USB connection and do not unplug the board during flashing. If the board does not appear, try another data cable and USB port, then check the USB-to-serial bridge driver and browser support.

### Browser compatibility

- Desktop Chrome or Edge is the recommended starting point because Web Serial support is more consistent there.
- Android browser support varies by browser, Android version and USB-to-serial bridge.
- The page includes an Android WebUSB-backed serial fallback for compatible CDC-ACM devices. It is **not** a universal driver for every USB bridge.
- Some CYD boards use bridge chips such as CH340 or CP210x. Compatibility with the exact board and phone must be confirmed in a real connection test.

The build and deployment pipeline has passed automated checks, but no browser-based physical flash can be certified until the target board is connected and tested.

## Build from source

### Requirements

- A computer with Python and PlatformIO Core, or Visual Studio Code with the PlatformIO extension.
- USB data cable and the correct USB-to-serial driver for uploading directly.
- Internet access for PlatformIO to install the pinned platform and libraries.

### Compile both display variants

From the repository root:

```sh
pio run -e cyd_ili9341
pio run -e cyd_st7789
```

### Upload over serial

For the ILI9341 target:

```sh
pio run -e cyd_ili9341 -t upload
pio device monitor
```

For an ST7789 board:

```sh
pio run -e cyd_st7789 -t upload
pio device monitor
```

If PlatformIO cannot find the serial port, check the cable, driver, port permissions and selected upload port. Do not assume every CYD clone uses the same USB bridge.

### GitHub Actions

The repository includes workflows under `.github/workflows/`:

- `firmware-ci.yml` — firmware build/validation automation.
- `pages.yml` — builds firmware artifacts, checks the web flasher and manifest, then deploys GitHub Pages.

The Pages workflow runs both firmware builds and validates the expected image names and addresses before deployment. A green workflow proves the automated build and packaging steps passed; it does not replace testing the physical board.

## Configuration

### Board configuration

Edit `include/board_config.h` only when your board revision requires a different pin map, base rotation or logical resolution. Keep the TFT and touch configuration consistent.

### Wi-Fi

Connect through the on-device Wi-Fi screen. The SSID and password are stored in ESP32 Preferences (NVS). Avoid committing personal network credentials to source control.

### Router / network device examples

The `labDevices[]` entries in `src/main.cpp` are example placeholders. Replace them only with devices and services you administer.

The router adapter uses `ROUTER_CONTROL_URL` and optional `ROUTER_BEARER_TOKEN`. The URL contract supports `{ip}`, `{mac}` and `{action}` placeholders and sends a JSON request. The adapter is inactive until configured for a real router API with the correct endpoint and payload.

Never commit real router credentials, bearer tokens or private API keys to a public repository.

### AI configuration

The AI screen expects an API key and model configuration through the companion configuration path. Keep API keys private. Do not paste keys into public issues, commits or screenshots.

### Persistent preferences

Selected settings are stored in ESP32 NVS through the Arduino Preferences API. This includes items such as brightness, focus mode, clock/home preferences, weather location and screen orientation. Clearing NVS or erasing flash can reset these preferences.

## Project structure

```text
Diy-phone/
├── .github/
│   └── workflows/
│       ├── firmware-ci.yml       # Firmware CI
│       └── pages.yml             # Build, package and deploy Pages
├── include/
│   ├── board_config.h            # CYD pin map and screen geometry
│   └── lv_conf.h                 # LVGL configuration
├── scripts/
│   └── test-web-flasher.mjs      # Flasher / manifest validation
├── src/
│   └── main.cpp                  # ESP32 firmware and UI
├── index.html                    # Browser flasher and companion UI
├── partitions.csv                # ESP32 flash partition layout
├── platformio.ini                # PlatformIO environments and libraries
└── README.md
```

## Troubleshooting

| Symptom | Things to check |
|---|---|
| Backlight on, but screen is blank | Confirm ILI9341 vs ST7789; check board revision and selected firmware. |
| Screen works but touch is offset | Confirm XPT2046 pinout and touch rotation; a clone may need calibration. |
| Screen is upside down | Open Quick Controls and switch the orientation setting. |
| Orientation resets after reboot | Confirm the firmware version includes the saved `screenFlip` preference and that NVS is not being erased. |
| Board is missing from browser port list | Use a data-capable cable, check USB bridge and driver, and try desktop Chrome/Edge. |
| Android cannot connect to the board | Browser and bridge support vary; the WebUSB fallback only works with compatible CDC-ACM devices. |
| Flash fails partway through | Keep the cable connected, retry with a stable port/cable, and make sure the correct board target is selected. |
| Wi-Fi scan appears empty | Check antenna/network availability, move closer to the access point and retry. |
| BLE remote does not control a device | Pair/connect the host to “DIY Phone Remote” and verify that the host supports the requested HID controls. |
| Router controls do nothing | Configure a real supported router API endpoint and payload; example entries are placeholders. |
| Web companion does not load | Confirm the board joined Wi-Fi and use its current local IP address on the same network. |

## Known limitations

- Physical hardware testing is still required for the exact CYD board and USB bridge.
- Android WebUSB serial fallback does not support every USB-to-UART bridge.
- The UI and wireless features share limited ESP32 RAM; avoid large permanent allocations and blocking callbacks.
- Bluetooth Classic inquiry currently reports discovered names to USB serial rather than populating the on-screen list.
- The trackpad screen has click and sensitivity controls, but touch-drag pointer movement and edge scrolling are not implemented.
- The analog-style clock is currently text rather than a drawn analog face.
- Stopwatch and countdown timer behavior/display are incomplete.
- Keyboard HID support is limited to basic lowercase letters and digits; modifiers, navigation keys and international layouts are not implemented.
- BLE HID requires pairing/connection from the host; the firmware is not a full Bluetooth host.
- Automatic network-device discovery is not implemented.
- Router pause/unpause is not ready out of the box and requires a compatible configured router API.
- Pi-hole integration is not implemented.
- GPS / NEO-6M integration is not implemented.
- microSD file storage is not implemented.
- Automatic orientation detection is not implemented; orientation is a manual two-state landscape setting.
- Full Bluetooth Classic HID/audio host functionality is not implemented.
- The local web UI uses HTTP and should remain on a trusted LAN.

## Roadmap ideas

Potential future work (not a promise that these are implemented):

- Validate display and touch behavior on multiple CYD revisions.
- Add a guided first-boot and touch-calibration flow.
- Expand HID keyboard layouts and trackpad movement.
- Complete stopwatch and countdown timer behavior.
- Add configurable integrations with documented router APIs.
- Add microSD file browsing and storage after validating memory and pin conflicts.
- Improve diagnostics for USB bridge and browser compatibility.
- Add stronger local-network transport security before considering remote exposure.

## Contributing

Bug reports and pull requests are welcome. Helpful reports include:

- Exact CYD model/revision and display-controller marking.
- USB-to-serial bridge name (if known).
- Which firmware environment was used.
- Build or serial-monitor output.
- A clear description of expected versus actual behavior.

Please remove Wi-Fi passwords, API keys, bearer tokens, private IP details and other secrets before posting logs.

## License

No license file is currently included in this repository. Until a license is added, do not assume the source is available for unrestricted reuse, redistribution or relicensing.
