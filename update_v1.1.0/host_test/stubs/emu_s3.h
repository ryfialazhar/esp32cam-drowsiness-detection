// Host emulation of esp_nn_conv_s8_esp32s3 (ESP-NN < 1.3.0) semantics, used by
// reproduce_s3_emulation.sh. Include after esp_nn.h; it replaces esp_nn_conv_s8.
//  - 1x1/stride1/pad0: exact
//  - otherwise: pad symmetrically by (pad_w, pad_h) if non-zero, then read the input
//    linearly WITHOUT clipping at the right/bottom edge (as the SIMD kernel does).
#pragma once
#include <vector>
static void emu_s3_conv(const data_dims_t *in_d, const int8_t *input, const data_dims_t *f_d,
                        const int8_t *filter, const int32_t *bias, const data_dims_t *out_d,
                        int8_t *out, const conv_params_t *cp, const quant_data_t *q) {
  const int W = in_d->width, H = in_d->height, C = in_d->channels;
  const int fw = f_d->width, fh = f_d->height, ow = out_d->width, oh = out_d->height, oc = out_d->channels;
  const int pw = cp->padding.width, ph = cp->padding.height, sw = cp->stride.width, sh = cp->stride.height;
  const bool k1 = fw == 1 && fh == 1 && pw == 0 && ph == 0 && sw == 1 && sh == 1;
  const int8_t *src = input; int NW = W;
  static std::vector<int8_t> pad;
  if (!k1 && (pw || ph)) {
    NW = W + 2 * pw; int NH = H + 2 * ph;
    pad.assign((size_t)NW * (NH + fh) * C, (int8_t)(-cp->in_offset));
    for (int y = 0; y < H; y++) memcpy(&pad[((size_t)(y + ph) * NW + pw) * C], input + (size_t)y * W * C, (size_t)W * C);
    src = pad.data();
  }
  for (int y = 0; y < oh; y++) for (int x = 0; x < ow; x++) for (int o = 0; o < oc; o++) {
    int32_t acc = bias ? bias[o] : 0;
    for (int ky = 0; ky < fh; ky++) for (int kx = 0; kx < fw; kx++) for (int c = 0; c < C; c++) {
      long idx = ((long)(y * sh + ky) * NW + (x * sw + kx)) * C + c;
      acc += (src[idx] + cp->in_offset) * filter[((o * fh + ky) * fw + kx) * C + c];
    }
    acc = tflite::MultiplyByQuantizedMultiplier(acc, q->mult[o], q->shift[o]) + cp->out_offset;
    if (acc < cp->activation.min) acc = cp->activation.min;
    if (acc > cp->activation.max) acc = cp->activation.max;
    out[(y * ow + x) * oc + o] = (int8_t)acc;
  }
}
#undef esp_nn_conv_s8
#define esp_nn_conv_s8 emu_s3_conv
