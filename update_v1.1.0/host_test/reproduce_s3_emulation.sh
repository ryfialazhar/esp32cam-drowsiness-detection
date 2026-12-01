#!/usr/bin/env bash
# Host check of the ESP32-S3 CONV_2D edge fault and its fix (no hardware needed).
# The ESP32-S3 SIMD kernels cannot run on a PC, so host_test/stubs/emu_s3.h emulates
# the semantics of esp_nn_conv_s8_esp32s3 in ESP-NN < 1.3.0: symmetric padding only and
# no clipping of reads at the right/bottom edge for non-1x1 filters.
# Requirements: as reproduce_host.sh, plus `patch`. Run from the repository root:
#   bash host_test/reproduce_s3_emulation.sh
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
T="$ROOT/host_test"; B="$T/.work_s3"; OUT="$ROOT/results/host"
mkdir -p "$B" "$OUT"
LIBDIR=klasifikasi_kantuk2_inferencing
KERN=src/edge-impulse-sdk/tensorflow/lite/micro/kernels/conv.cpp

prep() {  # name, emulate(0/1), patch(0/1)
  rm -rf "$B/$1"; mkdir -p "$B/$1"; unzip -q "$ROOT/lib/V4_fixed_mobilenetv2_0.35.zip" -d "$B/$1"
  local L="$B/$1/$LIBDIR"
  if [ "$3" = 1 ]; then patch -s -p1 -d "$L" < "$ROOT/patches/esp32s3_conv_asymmetric_padding.patch"; fi
  if [ "$2" = 1 ]; then
    python3 - "$L/$KERN" "$T/stubs/emu_s3.h" <<'PY'
import sys
p, emu = sys.argv[1], sys.argv[2]
s = open(p).read()
a = '#include "edge-impulse-sdk/porting/espressif/ESP-NN/include/esp_nn.h"\n#endif\n'
i = s.index(a, s.index("EI_CLASSIFIER_TFLITE_ENABLE_ESP_NN == 1"))
s = s[:i] + a.replace("#endif\n", '#include "%s"\n#endif\n' % emu) + s[i + len(a):]
open(p, "w").write(s)
PY
  fi
  echo "$L"
}

python3 "$T/make_inputs.py" "$B/synthetic57.bin" --random 50 >/dev/null
python3 "$T/build.py" "$(prep ref 0 0)" "$B/s3_reference"
python3 "$T/build.py" "$(prep emu 1 0)" "$B/s3_emulated" --esp-nn
python3 "$T/build.py" "$(prep emufix 1 1)" "$B/s3_emulated_fixed" --esp-nn
python3 "$T/build.py" "$(prep fix 0 1)" "$B/esp32_generic_fixed" --esp-nn
for b in s3_reference s3_emulated s3_emulated_fixed esp32_generic_fixed; do
  "$B/$b" "$B/synthetic57.bin" 2>/dev/null > "$OUT/$b.csv"
done
{
  echo "ESP32-S3 CONV_2D emulation, 57 inputs, compared with the reference build, $(date -u +%Y-%m-%d)"
  for b in s3_emulated s3_emulated_fixed esp32_generic_fixed; do
    printf "%-22s %s\n" "$b" "$(python3 "$T/compare.py" "$OUT/s3_reference.csv" "$OUT/$b.csv")"
  done
} | tee "$OUT/s3_emulation_summary.txt"
