# Device results (ESP32-S3, Arduino ESP32 core 2.0.17)

Board: ESP32-S3 WROOM CAM (N16R8, OV2640), *ESP32S3 Dev Module*, OPI PSRAM, 16 MB flash,
Huge APP partition. Same 239 MRL test images and CSV format as `results/device/`.
All runs use the V4 fully connected fix. Library: `lib/S3_diagnostic_mobilenetv2_0.35.zip`,
switches in `src/edge-impulse-sdk/esp_nn_ablation.h` (1 = ESP-NN kernel, 0 = TFLite Micro
reference kernel). All runs were made automatically with `device_test/run_ablasi.py`.

| File | CONV | DW | ADD | SOFTMAX | FC | CONV check | Edge fix | Same label as V2 | Max score diff | ms |
|---|---|---|---|---|---|---|---|---|---|---|
| `S3_R0_ref.csv` | 0 | 0 | 0 | 0 | 0 | 0 | 0 | 100.0% | 0.0000 | 6077 |
| `S3_R1_noconv.csv` | 0 | 1 | 1 | 1 | 1 | 0 | 0 | 100.0% | 0.0000 | 5087 |
| `S3_R2_nodw.csv` | 1 | 0 | 1 | 1 | 1 | 0 | 0 | 95.0% | 0.9023 | 1128 |
| `S3_R3_noadd.csv` | 1 | 1 | 0 | 1 | 1 | 0 | 0 | 95.0% | 0.9023 | 191 |
| `S3_R4_nosoftmax.csv` | 1 | 1 | 1 | 0 | 1 | 0 | 0 | 95.0% | 0.9023 | 172 |
| `S3_R5_ulang.csv` (repeat) | 1 | 1 | 1 | 1 | 1 | 0 | 0 | 95.0% | 0.9023 | 172 |
| `S3_C1_check.csv` | 1 | 1 | 1 | 1 | 1 | 1 | 0 | 95.0% | 0.9023 | 5152 |
| `S3_C2_check_fix.csv` | 1 | 1 | 1 | 1 | 1 | 1 | 1 | 100.0% | 0.0000 | 5151 |
| `S3_C3_fix.csv` | 1 | 1 | 1 | 1 | 1 | 0 | 1 | **100.0%** | **0.0000** | **173** |

For comparison (`results/device/`): V4 on the ESP32-CAM 100.0% / 0.0000 / 1095 ms,
V2 (reference) 8146 ms. Accuracy against the true labels is 90.4% for every run that agrees
with V2 and 92.1% for the faulty runs (the faulty labels happen to fall on the correct class
more often; it is not an improvement).

`S3_C1_check_conv.txt`: per-layer comparison of each ESP-NN CONV_2D call with the reference
kernel on the same input (run C1). Only layer 0 differs (96x96x1 input, 3x3 filter, stride 2,
SAME padding with padding offset 1/1): 239 of 239 images, 290,641 of 8,810,496 output values,
all in the last output row (171,873) or last output column (118,768), none in the interior
(`bad_inner=0`), largest difference 242 int8 steps. The 34 1x1 layers have no differences.

Cause: in ESP-NN < 1.3.0 the ESP32-S3 SIMD kernel for non-1x1 filters
(`esp_nn_conv_s8_filter_aligned_input_padded_esp32s3`) pads the input symmetrically only.
With an odd total SAME padding the extra pixel belongs on the right/bottom; the kernel instead
reads the start of the next input row and memory after the input tensor. Fixed upstream in
espressif/esp-nn commit 15fb704 (first release v1.3.0); the Edge Impulse SDK v1.97.2 still
bundles the earlier code. Workaround for the Edge Impulse library:
`patches/esp32s3_conv_asymmetric_padding.patch` (included in `lib/V5_S3_fixed_mobilenetv2_0.35.zip`).

Reproduce the table:
```
python device_test/compare_variants.py results/device_s3/S3_*.csv results/device/V4_S3.csv --ref results/device/V2.csv
```
