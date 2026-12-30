# Project Handoff — DIY Smartwatch / Orbit Watch

Last updated: 2026-12-31
Active branch: smartwatch-reboot
Draft pull request: #9 — https://github.com/beluuwuleo1/Diy-phone/pull/9
Repository: beluuwuleo1/Diy-phone

## Current status
- The product direction is a display-first connected smartwatch, not a step-counter/fitness tracker.
- Development target remains the ESP32-2432S028R CYD: 2.8-inch 320×240 touch display, ILI9341/ST7789 variants.
- The CYD is a development prototype, not final wearable hardware.
- Gadgetbridge is an Android companion app. A custom firmware GATT service alone is not Gadgetbridge compatibility.

## Completed this session
- Expanded `preview.html` into an interactive display concept with notifications, music controls, incoming-call display, configurable watch-face layouts and complication selection.
- Kept all preview phone data fictional and local; controls explicitly behave as demo interactions only.
- Updated the firmware home screen shortcuts to Notifications, Faces and Media.
- Added a firmware Media Display status page that clearly states the Android driver/protocol are not ready.
- Updated the Bluetooth page to report connection/driver status instead of the obsolete "Bluetooth paused" text.
- Updated README, watch design and protocol documents to specify the display-first direction and call/media message families.
- Preserved work on `smartwatch-reboot`; `main` has not been changed.

## Decisions
- No step counter or health dashboard is planned for the current CYD prototype.
- Do not invent health/activity metrics or imply sensors exist.
- Do not claim notifications, call display or media control work with Gadgetbridge until the firmware protocol and matching Android device driver are implemented and tested.
- The interactive preview is a concept/demo, not a live device simulator.
- Preserve main and develop on smartwatch-reboot.

## Current limitations
- The BLE GATT implementation remains a transport scaffold. Incoming commands are validated but return "not implemented".
- The matching Gadgetbridge Android device driver does not exist.
- Live Android notifications, calls, track metadata and media commands are not yet available.
- Firmware media page is a status/roadmap screen, not a working media client.
- Most secondary firmware screens and web companion endpoints still contain phone-era functionality.
- No PlatformIO compile result or physical hardware test has been recorded.

## Tests and validation
- Reviewed current branch source and documentation before editing.
- Updated the interactive preview and firmware UI source.
- GitHub Actions validation was triggered for this head commit: firmware build validation, web flasher build/deploy and Android flasher APK workflows were still running when this handoff was updated. Compile status remains unverified until they finish.
- No physical CYD or Android/Gadgetbridge integration test was performed.

## Next tasks
1. Finalize the binary message schema, UTF-8/string bounds, fragmentation, acknowledgements and timeouts.
2. Implement and test the firmware notification/media/call state handlers.
3. Build a matching Gadgetbridge Android device driver in a maintained fork or upstream contribution.
4. Add automated protocol tests and compile both ILI9341 and ST7789 targets.
5. Test BLE discovery, bonding, reconnect, notifications, media and call flows on actual Android hardware.
6. Continue removing phone-era screens and update this file after meaningful work.
