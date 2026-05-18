#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

if [[ ! -d "${ROOT_DIR}/managed_components" ]]; then
  echo "managed_components/ not found. Run 'idf.py reconfigure' once, then rerun this script." >&2
  exit 1
fi

copy_patch() {
  local relative_path="$1"
  local source_path="${ROOT_DIR}/patches/managed_components/${relative_path}"
  local target_path="${ROOT_DIR}/managed_components/${relative_path}"

  if [[ ! -f "${source_path}" ]]; then
    echo "Missing patch source: ${source_path}" >&2
    exit 1
  fi
  if [[ ! -f "${target_path}" ]]; then
    echo "Missing managed component target: ${target_path}" >&2
    echo "Make sure dependencies were restored with ESP-IDF Component Manager." >&2
    exit 1
  fi

  cp "${source_path}" "${target_path}"
  echo "patched ${relative_path}"
}

copy_patch "espressif__brookesia_hal_adaptor/src/display/lcd_touch_impl.cpp"
copy_patch "espressif__brookesia_hal_adaptor/src/audio/codec_player_impl.cpp"
copy_patch "espressif2022__esp_emote_expression/src/emote_op.c"

echo "Managed component patches applied."
