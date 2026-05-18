# Waveshare ESP32-S3 Touch AMOLED 1.75 Port

This repository is an ESP-Brookesia / ESP-Claw chatbot firmware adapted for the Waveshare ESP32-S3-Touch-AMOLED-1.75 board without camera.

## Target Hardware

- Board: Waveshare ESP32-S3-Touch-AMOLED-1.75, no camera variant
- Display: CO5300 QSPI AMOLED, 466 x 466
- Touch: CST9217, I2C address `0x5A`
- PMIC: AXP2101, I2C address `0x34`
- IMU: QMI8658, I2C address `0x6B`
- Audio codec: ES8311 playback and ES7210 microphone input

## Current Custom Behavior

- CO5300 display bring-up for the Waveshare panel
- CST9217 touch support
- Vertical swipe adjusts screen brightness
- Horizontal swipe adjusts audio volume
- Minimum brightness remains visible instead of turning the panel fully black
- BOOT button can wake the agent
- QMI8658 shake gesture inserts a short expression animation
- XiaoZhi display tools expose brightness get/set/on only; display off is intentionally not exposed to avoid accidental black-screen voice commands
- Left-top default status/battery icon overlays are hidden for this round AMOLED layout

## Important Repository Layout

- `boards/waveshare/esp32_s3_touch_amoled_1_75/`: board definition and custom display backlight implementation
- `main/modules/`: app behavior, gestures, agent integration, diagnostics
- `components/gen_bmgr_codes/`: generated board-manager glue used by this working build
- `patches/managed_components/`: local overrides for selected ESP-IDF managed components
- `scripts/apply_managed_component_patches.sh`: restores the local managed-component overrides after dependencies are fetched

## Fresh Clone Setup

From a clean clone, use ESP-IDF 5.5.x and run:

```bash
idf.py reconfigure
./scripts/apply_managed_component_patches.sh
idf.py build
idf.py -p /dev/cu.usbmodem83201 flash
```

If your serial port differs, replace `/dev/cu.usbmodem83201`.

## Why Managed Components Are Not Committed

`managed_components/` is large and is restored by ESP-IDF from `dependencies.lock`. A few dependency files were patched during hardware bring-up; those patched versions are stored under `patches/managed_components/` and copied back with `scripts/apply_managed_component_patches.sh`.

## Local Patch Contents

- `espressif__brookesia_hal_adaptor/src/display/lcd_touch_impl.cpp`: CST9217/touch robustness tweaks
- `espressif__brookesia_hal_adaptor/src/audio/codec_player_impl.cpp`: speaker PA handling
- `espressif2022__esp_emote_expression/src/emote_op.c`: hide unwanted top-left status/battery overlays
