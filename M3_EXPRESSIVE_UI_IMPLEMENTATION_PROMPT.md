# Material 3 Expressive UI Implementation Prompt — Orbit Watch

Use this prompt with a coding agent working in this repository.

---

You are redesigning the **actual Orbit Watch ESP32-CYD firmware UI**. This is a firmware-side UI task, not an Android app task.

## Scope — read carefully

- Implement Material 3 Expressive-inspired design across the **real LVGL firmware UI in `src/main.cpp`**.
- Target the existing ESP32-2432S028R CYD display (320×240) and the repository's current Arduino + LVGL 8.3.11 + TFT_eSPI + XPT2046 stack.
- Keep Gadgetbridge as the intended Android companion. **Do not build or modify a Gadgetbridge Android app, fork, plugin, driver, or companion app.** Do not invent a new Android application.
- Do not change the BLE protocol, GATT service, networking, web APIs, device behavior, or unrelated business logic as part of this UI-only task.
- Do not turn this into a fitness tracker. No step count, heart rate, sleep, or health metrics unless actual compatible hardware and data sources are later implemented.
- Do not show fake phone notifications, fake caller details, fake track metadata, fake connection success, or fake playback state. Use honest empty/loading/disconnected states until real data arrives.
- Keep the browser flasher/setup page and Gadgetbridge itself out of scope unless explicitly requested later.

## Product direction

Orbit Watch is a glanceable connected display: time/date, notifications, incoming-call information, music information/controls when a real Gadgetbridge integration exists, quick settings, and small utilities. The CYD is a development prototype, not the final wearable.

## Design source and accuracy contract

Use the supplied `m3-expressive` skill as the primary design reference. Material 3 Expressive is an evolution of Material 3, not a new major version. Apply the seven expressive tactics thoughtfully: shape, color, typography, containment, motion, component flexibility, and rare combined hero moments.

Before specifying exact measurements, token names, spring values, component names, or contrast values, consult the relevant official/reference material from the skill:
- `references/tokens.md`
- `references/component-tokens.md`
- `references/expressive-tactics.md`
- `references/motion.md`
- `references/shape.md`
- `references/typography.md`
- `references/color.md`
- `references/transitions.md`
- `references/components/buttons.md`
- `references/components/navigation.md`
- `references/components/containment.md`
- `references/components/input.md`
- `references/layout.md`
- `references/interaction.md`
- `references/foundations.md`
- `references/platforms.md`

If a reference file is unavailable, do not invent official values. Mark the value as an Orbit Watch design decision and explain why it suits the 320×240 display. Distinguish **M3-specified** values from **project design decisions** in the design notes.

This is LVGL firmware, not Jetpack Compose or Wear OS. Translate M3 principles into components and animations actually supported by the current LVGL 8.3.11 environment. Do not import Android/Compose APIs or add a large UI framework.

## Visual direction

Create a polished, expressive, premium-feeling watch UI:
- Strong glanceable hierarchy: time is the hero; connection and date are supporting information; common actions are immediately reachable.
- Use M3 color roles consistently (surface, on-surface, surface-container, primary, secondary, tertiary, outline and their paired text roles). Provide a coherent dark theme and a restrained light theme only if it can be implemented cleanly and persisted.
- Use contrast in shapes: a distinctive hero surface, calmer information cards, and clearly recognizable controls. Use nested corner radii coherently; avoid making every element the same pill.
- Use emphasized typography selectively for the time, screen titles, selected items, and primary actions. Keep body and status text readable on the small screen.
- Use containment to group notifications, media information, call information, quick settings, and settings sections.
- Use one or two memorable expressive moments across the product, not decoration on every component.
- Use motion to communicate navigation, selection, and state changes. Spatial movement/resize/shape changes may use a spring-like effect if LVGL can support it safely. Color/opacity changes must not overshoot. Keep transitions short and avoid animation when disabled or when it harms readability.
- Respect the limited display resolution, RAM, flash, touch accuracy, and refresh performance. Avoid excessive gradients, shadows, layers, or large assets.

## Screens to redesign in the real firmware

1. **Watch face / home**
   - Large live time and date, BLE connection state, and battery only if a real battery reading is available.
   - Primary actions for Notifications, Watch faces, and Media.
   - Preserve existing swipe/touch navigation and make controls large enough for the resistive touchscreen.
2. **Notifications**
   - Clear title, unread/recent count when meaningful, readable grouped cards, and a clear empty state.
   - Keep existing locally generated system alerts honest; do not imply they came from Gadgetbridge.
3. **Media**
   - Show a proper empty/disconnected state until real Gadgetbridge metadata exists.
   - Do not display demo tracks or pretend playback buttons work. If actions are not wired to a real source, visibly mark them unavailable rather than simulating success.
4. **Phone connection / calls**
   - Clearly distinguish BLE transport connection from Gadgetbridge compatibility.
   - Do not invent caller details or show a fake incoming call. A clear integration-pending state is acceptable.
5. **Quick panel / control center**
   - Clear grouping for Wi-Fi, Bluetooth, focus mode, brightness, and navigation.
   - Make toggle states and selected states unmistakable.
6. **App launcher, clock/watch-face settings, utilities, and general settings**
   - Apply the same type, color, shape, spacing, focus, pressed, disabled, and selected-state system.
   - Keep utility screens calm and information-dense screens readable.

## Engineering requirements

- Inspect the entire existing firmware before editing. Preserve working hardware setup, touch calibration, screen rotation, LVGL lifecycle, status updates, and navigation.
- Build reusable theme helpers and component styling rather than hand-styling each button inconsistently.
- Avoid creating new LVGL objects inside frequent timer callbacks; keep object pointers safe when screens are replaced.
- Respect LVGL 8.3 API availability. Do not use LVGL 9-only APIs.
- Preserve persistent settings behavior. If adding a theme preference, validate and version its stored value.
- Keep UI strings short and make layouts fit both configured display-driver variants.
- Do not use unsupported fonts or assume Unicode glyph availability. Check the bundled LVGL fonts/symbols before using an icon; use a known LVGL symbol or a simple drawn icon.
- Keep all existing user-facing actions functional. A visual redesign must not silently remove an action.
- Do not claim Gadgetbridge integration is complete. UI readiness and protocol/driver readiness are separate milestones.

## Validation and delivery

1. Review the diff for accidental changes outside the UI.
2. Build both PlatformIO environments:
   - `pio run -e cyd_ili9341`
   - `pio run -e cyd_st7789`
3. Fix compile errors and warnings introduced by the UI work.
4. If physical hardware is available, check touch targets, clipping, text legibility, screen rotation, navigation, and animation performance on the actual CYD. If hardware is not available, state that clearly.
5. Update `README.md`, `WATCH_OS_DESIGN.md`, and `PROJECT_HANDOFF.md` with the UI changes, tests, limitations, and next steps.
6. Commit on the existing `smartwatch-reboot` branch. Do not merge to `main` unless explicitly asked.
7. Report precisely what is implemented in firmware versus what still depends on a future Gadgetbridge-compatible data integration.

**Success means the actual CYD firmware UI is redesigned and builds for both display variants. A browser mockup alone does not satisfy this task.**
