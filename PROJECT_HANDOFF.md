# Project Handoff — DIY Smartwatch / Orbit Watch

Last updated: 2026-12-31
Active branch: smartwatch-reboot
Draft pull request: #9 — https://github.com/beluuwuleo1/Diy-phone/pull/9
Repository: beluuwuleo1/Diy-phone

## Current status
- Product direction: display-first connected smartwatch, not a step-counter/fitness tracker.
- Development target: ESP32-2432S028R CYD, 2.8-inch 320×240 resistive touch, ILI9341/ST7789 variants.
- CYD is a development prototype, not final wearable hardware.
- Gadgetbridge is the intended Android companion. This repository is not implementing a separate Android companion app.
- A custom firmware GATT service alone is not Gadgetbridge compatibility.

## Completed this session
- Updated the actual firmware UI in `src/main.cpp`, not only the browser preview.
- Added a Material 3 Expressive-inspired dark theme foundation to the LVGL firmware: named color roles, dark surface background, tonal button styling, rounded shapes and clearer contrast.
- Reworked the real firmware home screen around a contained watch-face hero with live time/date, connection state and direct Alerts / Faces / Media actions.
- Restyled the real firmware notification screen with clearer hierarchy and grouped rounded notification cards sized to fit the 320×240 screen.
- Reworked the real firmware Media screen into an honest empty state; it no longer suggests sample track data or working media controls before Gadgetbridge integration exists.
- Updated firmware settings labels to say Phone connection and Clock / watch faces.
- Added `M3_EXPRESSIVE_UI_IMPLEMENTATION_PROMPT.md`, a reusable implementation prompt scoped to the actual CYD/LVGL firmware UI. It explicitly excludes a separate Gadgetbridge Android app and unrelated protocol/backend changes.
- Kept the browser preview as a separate concept/demo; it is not the firmware implementation.
- Preserved work on `smartwatch-reboot`; `main` has not been changed.

## Decisions
- No step counter or health dashboard is planned for the current CYD prototype.
- Do not invent health/activity metrics, phone notifications, caller details, track metadata, or playback state.
- BLE transport connection and Gadgetbridge compatibility must be shown as separate states.
- Do not claim notifications, calls or media control work until the firmware protocol and matching Gadgetbridge support exist and are tested.
- Material 3 Expressive is a design direction adapted to LVGL 8.3, not a claim that this embedded UI uses Android Compose or native Wear OS components.
- Color values currently in firmware are Orbit Watch theme decisions, not asserted official M3 token values.
- Preserve main and continue development on smartwatch-reboot.

## Current limitations
- BLE GATT implementation remains a transport scaffold. Incoming commands are validated but return "not implemented".
- Matching Gadgetbridge device support does not exist.
- Live Android notifications, calls, track metadata and media commands are not available.
- The Media page is an honest empty state, not a working media client.
- Most secondary firmware screens still need a full visual pass; the current change establishes shared theme foundations and updates the main watch, notifications and media surfaces.
- The browser preview remains fictional local demo data and is not connected to the CYD or Gadgetbridge.

## Tests and validation
- Reviewed the firmware, design docs and prior handoff before editing.
- Inspected the resulting source and confirmed the new theme constants, home hero, notification card styling and media empty state are present.
- No PlatformIO build result has been confirmed for this latest firmware commit yet.
- No physical CYD display/touch test or Android/Gadgetbridge integration test was performed.

## Next tasks
1. Run `pio run -e cyd_ili9341` and `pio run -e cyd_st7789`; fix any UI compile issues.
2. Continue applying the theme consistently to control center, app launcher, clock/watch-face selection, settings, and utility screens.
3. Check layout clipping, touch target usability, color contrast and animation performance on the physical CYD.
4. Finalize the binary message schema, UTF-8/string bounds, fragmentation, acknowledgements and timeouts.
5. Implement firmware notification/media/call state handlers only after the protocol is finalized.
6. Decide whether to contribute a matching Gadgetbridge device driver in a maintained upstream/fork project; do not claim support until tested.
7. Update this file after each meaningful coding session.
