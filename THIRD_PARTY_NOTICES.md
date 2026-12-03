# Third-Party Notices

This project includes or depends on third-party software. The following notices
apply when the relevant components are included in source or binary distributions.

## Bluepad32

- Source: https://github.com/ricardoquesada/bluepad32
- License: Apache-2.0
- Copyright: Ricardo Quesada and Bluepad32 contributors

Bluepad32 is used for Bluetooth gamepad/host support.

## BTstack (dependency of Bluepad32)

- Source: https://github.com/bluekitchen/btstack
- License: BTstack license as provided by BlueKitchen (see upstream `LICENSE`)

Important licensing note from Bluepad32 upstream:
- BTstack is free for open-source projects.
- Commercial/closed-source products require a commercial license from BlueKitchen.
- For ESP32 targets, contact BlueKitchen for commercial licensing.
- Pico W commercial use is covered by the Raspberry Pi license terms as described by Bluepad32 upstream.

When distributing builds that include Bluepad32/BTstack, keep upstream license
and copyright files intact and verify the exact upstream license terms for the
pinned revisions.
