# Orbit Watch ↔ Gadgetbridge protocol (draft)

Status: design draft only. Do not claim Gadgetbridge compatibility until a matching Android device driver is implemented and tested.

## BLE transport
- Service: 7d2a0001-8f3b-4d91-a2c7-6c5e4b0a1000
- Phone-to-watch command characteristic (Write): 7d2a0002-8f3b-4d91-a2c7-6c5e4b0a1000
- Watch-to-phone event characteristic (Notify): 7d2a0003-8f3b-4d91-a2c7-6c5e4b0a1000

These are project-specific UUIDs, not Bluetooth SIG-assigned UUIDs. Use the standard Device Information Service for manufacturer, model and firmware version where practical.

## Proposed logical frame
All multibyte integers are little-endian.

| Field | Size | Meaning |
|---|---:|---|
| Magic | 2 bytes | ASCII OW |
| Version | 1 byte | Protocol major version |
| Type | 1 byte | Message type |
| Sequence | 2 bytes | Request/ack sequence |
| Payload length | 2 bytes | Exact payload length |
| Payload | N bytes | Type-specific data |

This is a logical frame. Transport must fragment and reassemble according to negotiated ATT MTU, reject incomplete/oversized/out-of-order frames, and enforce timeouts. Maximum payload and retry values must be frozen before implementation.

## Proposed message families
| Type | Direction | Purpose |
|---|---|---|
| HELLO | Both | Protocol and firmware handshake |
| CAPABILITIES | Watch → phone | Feature flags |
| TIME_SYNC | Phone → watch | Time and timezone |
| NOTIFICATION_UPSERT | Phone → watch | New or updated notification |
| NOTIFICATION_DISMISS | Phone → watch | Remove notification |
| MEDIA_STATE | Phone → watch | Playback metadata/state (track, artist, playback status) |
| MEDIA_COMMAND | Watch → phone | Play, pause, next, previous, volume |
| CALL_STATE | Phone → watch | Incoming/ongoing call state and caller display fields |
| CALL_ACTION | Watch → phone | Supported answer/decline action |
| PHONE_STATUS | Phone → watch | Phone connection and battery |
| WATCH_ACTION | Watch → phone | User interaction |
| ACK / ERROR | Both | Reliable operation result |

## Security and privacy
- Do not send notification content before BLE bonding and authorization.
- Bound all strings and payloads; sanitize text before display.
- Do not log notification bodies, pairing secrets or personal data over serial.
- Provide disconnect/unpair and notification privacy controls.
- Reject unknown major protocol versions and unsupported message types safely.

## Gadgetbridge work required
A corresponding device type/coordinator and protocol handler must be implemented in Gadgetbridge itself or a maintained fork. It must cover discovery, bonding, connection lifecycle, notification delivery/dismissal, call display/actions, media metadata/controls, device state and user settings. The firmware-side GATT service alone cannot make this a fully supported watch in the official app.

## Open decisions
Finalize binary field layouts, string encoding, maximum lengths, fragmentation/retry/timeout policy, Android bonding behavior and Gadgetbridge package location before implementation. This project is display-first; no step-count or health-data messages are planned for the current prototype.
