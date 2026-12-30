# Project Handoff — DIY Smartwatch / Orbit Watch

Last updated: 2026-12-31
Active branch: smartwatch-reboot
Draft pull request: #9 — https://github.com/beluuwuleo1/Diy-phone/pull/9
Repository: beluuwuleo1/Diy-phone

## Current status
- Repository identified; smartwatch-reboot branch created from main.
- Existing product is a CYD-based DIY Phone/pocket dashboard, not a wearable watch.
- Existing target: ESP32-2432S028R CYD, 2.8-inch 320×240 touch display, ILI9341/ST7789 variants.
- Existing firmware uses Arduino + PlatformIO + LVGL 8.3 and includes BLE HID. BLE HID is not Gadgetbridge smartwatch support.
- PROJECT_HANDOFF.md did not exist on main; this is the new source of truth for this branch.

## Completed this session
- Defined DIY Smartwatch / Orbit Watch direction.
- Documented CYD as a development prototype, not a finished wearable.
- Defined the need for firmware BLE GATT and a matching Gadgetbridge-side device driver.
- Drafted watch UI/navigation, modular firmware architecture, migration policy and validation gates.
- Drafted a versioned GATT protocol proposal.

## Decisions
- Do not claim compatibility from BLE advertising or HID alone.
- Gadgetbridge has no universal protocol for arbitrary DIY watches; a device implementation is required.
- Preserve main and develop on smartwatch-reboot.
- Preserve the old NVS namespace during migration.
- Do not claim health metrics without validated sensors.
- CYD remains the first development target; compact wearable hardware is a later milestone.

## Files added/updated
- README.md — product overview and compatibility status.
- WATCH_OS_DESIGN.md — product/UI/architecture design.
- GADGETBRIDGE_PROTOCOL.md — draft GATT/protocol contract.
- PROJECT_HANDOFF.md — this record.

## Known limitations
- Most app screens and web companion endpoints in src/main.cpp remain phone-era code; only the home screen and BLE startup path have been transitioned.
- BLE GATT is a transport scaffold only. Command handling, security/bonding policy and phone-side integration are incomplete.
- The interactive preview is illustrative, not a live firmware simulator.
- Gadgetbridge Android-side driver does not exist.
- Proposed protocol is not implemented or validated.
- No wearable battery/charging or health sensors have been validated.
- No PlatformIO compile result was available: no workflow run appeared for the branch commits.
- No physical hardware tests were performed.

## Tests
- Inspected repository metadata, README, PlatformIO config and firmware source.
- Gadgetbridge documentation confirms there is no universal DIY-watch protocol and full integration requires device-specific support.
- No PlatformIO compile or physical-device test was run.

## Next tasks
1. Rebrand and redesign the browser flasher/companion UI; remove phone-era labels and obsolete emulator claims.
2. Replace the firmware home screen/navigation with the watch-first UI.
3. Split BLE transport/protocol from UI and implement bounded framing.
4. Create matching Gadgetbridge device-driver implementation/fork.
5. Add protocol tests and compile both display variants.
6. Update this handoff after each meaningful work session.
