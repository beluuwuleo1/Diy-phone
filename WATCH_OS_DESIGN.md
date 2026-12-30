# Orbit Watch — product and firmware design

## Product direction
Rework DIY Phone into DIY Smartwatch, using Orbit Watch as the working product/interface name. This is a staged redesign, not a claim that the current board is already a wearable watch.

## Hardware reality
The current target is an ESP32-2432S028R CYD: ESP32, 2.8-inch 320×240 resistive-touch display, Wi-Fi and BLE. It is a useful development prototype, but too large and power-hungry for a practical wrist-worn product. Keep it as the first development target while separating display, input, storage and radio logic behind interfaces. A later wearable revision needs a compact ESP32 board, smaller display, battery/charging and suitable sensors. Do not claim heart-rate, step, sleep or other health measurements until matching sensors exist and are validated.

## Gadgetbridge integration
Gadgetbridge is an Android companion app, not smartwatch firmware. It has no universal DIY-watch protocol. BLE advertising or HID pairing alone does not enable Gadgetbridge notifications or media controls.

The intended integration is a documented, versioned BLE GATT protocol in this firmware plus a matching device driver in a Gadgetbridge fork or upstream contribution. Until both sides exist, this firmware is NOT officially Gadgetbridge-compatible. Generic Gadgetbridge services such as Heart Rate Service are limited and require matching sensor hardware.

### Proposed BLE service
- Device name: Orbit Watch
- Custom service UUID: 7d2a0001-8f3b-4d91-a2c7-6c5e4b0a1000
- Phone-to-watch command characteristic (Write): 7d2a0002-8f3b-4d91-a2c7-6c5e4b0a1000
- Watch-to-phone event characteristic (Notify): 7d2a0003-8f3b-4d91-a2c7-6c5e4b0a1000
- Use standard Device Information Service where practical.
- Frames must be versioned, length-delimited, bounded and validated. Notifications need fragmentation; do not assume one BLE packet holds a complete message.
- Use authenticated BLE bonding where supported. Do not expose notification content before the connection is bonded and authorized.

### Protocol v1 message families
HELLO/CAPABILITIES, TIME_SYNC, NOTIFICATION_UPSERT/DISMISS, MEDIA_STATE/COMMAND, PHONE_STATUS, WATCH_ACTION, ACK/ERROR. Freeze binary field layouts, fragmentation, retry/ack policy and maximum lengths in the protocol specification before implementation.

## Watch UI and navigation
The product is a connected information display, not a step-counter-first fitness tracker. Do not add fake activity metrics to fill screen space.
- Watch face: large time, date, connection, battery and one configurable complication; support selectable face layouts.
- Notification timeline: newest first, readable cards and dismiss action.
- Call display: incoming caller information and supported answer/decline actions where the Gadgetbridge device driver supports them.
- Media display: current track/artist/playback state plus play/pause/next/previous and volume controls where supported.
- Quick panel: brightness, Do Not Disturb, connection, battery and settings.
- Apps: Media, Timer, Stopwatch, Alarms, optional network-dependent Weather, Settings.
- Pairing states: not paired → advertising → awaiting Gadgetbridge → bonded → connected. Clearly show supported/unsupported features.
- Gestures: swipe up for notifications, swipe down for quick panel, horizontal swipes for faces/complications, tap to open. Include visible back controls; gestures are never the only navigation.
- Visual style: high-contrast dark UI, restrained accent, rounded cards, large touch targets, short labels and subtle transitions. No phone-style app grid on the watch face.

## Firmware architecture
Separate WatchDisplay, WatchInput, WatchState, WatchBle, WatchProtocol, WatchUi and WatchStorage modules. Keep hardware drivers out of UI code. Never block the LVGL loop with BLE, Wi-Fi, HTTP or sensor operations. Preserve the old NVS namespace during migration and migrate settings deliberately.

## Migration and validation
- Preserve main; develop on smartwatch-reboot until builds and review pass.
- Do not remove old flasher artifacts until the replacement pipeline is validated.
- Compile both ILI9341 and ST7789 environments.
- Unit-test framing, bounds, fragmentation and malformed packets.
- Test BLE discovery, bonding, reconnect and Android sleep/wake.
- Add and test the Gadgetbridge-side driver for notifications and media.
- Test the physical display, touch and USB flashing.
- Only describe a feature as working after its relevant hardware and phone-side tests pass.
