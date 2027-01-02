# Project Handoff — DIY Smartwatch / Orbit Watch

Last updated: 2027-01-02
Active branch: smartwatch-reboot
Draft pull request: #9 — https://github.com/beluuwuleo1/Diy-phone/pull/9
Repository: beluuwuleo1/Diy-phone

## Current status
- Product direction: display-first connected smartwatch, not a step-counter/fitness tracker.
- Development target: ESP32-2432S028R CYD, 2.8-inch 320×240 resistive touch, ILI9341/ST7789 variants.
- CYD is a development prototype, not final wearable hardware.
- Gadgetbridge is the intended Android companion; a custom GATT service alone is not Gadgetbridge compatibility.

## Completed this session
- Inspected the existing PR #9 branch and read this handoff before changing the project.
- Diagnosed the Pages workflow failure: the web-flasher validator requires a non-empty merged firmware image for each display target, but the Pages assembly job did not create those files.
- Updated .github/workflows/pages.yml to use esptool to assemble merged.bin for both ILI9341 and ST7789 targets and verify each output is non-empty.
- Kept the fix on the existing smartwatch-reboot branch; main was not changed.
- Workflow fix commit: 624fda1f49652f735988ef811a4f6b0764f6c1d0.

## Decisions
- No step counter or health dashboard is planned for the current CYD prototype.
- Do not invent health/activity metrics, phone notifications, caller details, track metadata, or playback state.
- BLE transport connection and Gadgetbridge compatibility must be shown as separate states.
- Do not claim notifications, calls or media control work until the protocol and matching Gadgetbridge support exist and are tested.
- Preserve main and continue development on smartwatch-reboot.

## Current limitations
- BLE GATT implementation remains a transport scaffold; incoming commands are not implemented.
- Matching Gadgetbridge device support does not exist.
- Live Android notifications, calls, track metadata and media commands are not available.
- The Media page is an honest empty state, not a working media client.
- The browser preview remains fictional local demo data and is not connected to the CYD or Gadgetbridge.

## Tests and validation
- Previous PR #9 run `53015692187` (2026-12-31): both PlatformIO firmware builds and merged-image assembly passed; validator failed with `JavaScript references missing DOM id: emuTarget`.
- Latest PR #9 CI before this fix: both PlatformIO firmware build jobs succeeded; the Pages workflow failed specifically at "Validate web flasher and firmware manifest".
- Inspected scripts/test-web-flasher.mjs and confirmed it checks every DOM ID referenced through the `$()` helper.
- Diagnosed the actual Pages validator failure from job logs: the page still registered a change handler on removed DOM IDs `emuTarget` and `downloadMerged`, throwing before firmware initialization.
- Removed the stale merged-download handler from `index.html`; the supported flasher uses the selected display target and four manifest-listed images. The existing CI validator covers missing DOM IDs.
- The Pages workflow already assembles and checks merged images for both display targets (commit `624fda1`).
- Follow-up fix commit `d1cb0ee` removed the obsolete `emuTarget` / `downloadMerged` event handler that caused the web-flasher validator to fail.
- Follow-up handoff commit `2f8b86e` recorded the diagnosis and fix.
- On 2027-01-02, PR #9 run `53067197724` passed Pages assembly, manifest validation, artifact upload and deployment; run `53067197825` passed both firmware builds and complete flash-image packaging; run `53067197710` passed both firmware builds, APK bundling, Android unit tests and APK build. The release-publish job was skipped as expected for this PR.
- No physical CYD or Android/Gadgetbridge integration test was performed.

## Next tasks
1. Continue the theme pass across control center, launcher, watch-face selection, settings and utilities.
2. Test clipping, touch targets, contrast and animation on the physical CYD when hardware is available.
3. Finalize the BLE message schema, bounds, fragmentation, acknowledgements and timeouts.
4. Implement firmware notification/media/call handlers only after the protocol is finalized.
5. Update this file after each meaningful coding session.
