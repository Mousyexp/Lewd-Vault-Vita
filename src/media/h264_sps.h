#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef struct {
  int profile_idc;
  int chroma_format_idc;
  int bit_depth_luma;
  int bit_depth_chroma;
  int max_num_ref_frames;
  int width, height;
  int coded_w, coded_h;
  int matrix;     // (which colours its numbers stand for, "matrix_coefficients": 1 BT.709, 5 and 6 BT.601; 2 not said)
  int full_range; // (its black is 0 and its white 255, not 16 and 235)
} LvH264Sps;

typedef struct {
  const uint8_t *buf;
  size_t nbits, pos;
  int err;
} LvSpsBs;

static inline uint32_t lv_sps_u(LvSpsBs *b, int n) {
  if (n <= 0 || n > 32 || b->pos + (size_t)n > b->nbits) { b->err = 1; return 0; }
  uint32_t v = 0;
  for (int i = 0; i < n; i++) {
    v = (v << 1) | ((b->buf[b->pos >> 3] >> (7 - (b->pos & 7))) & 1u);
    b->pos++;
  }
  return v;
}

static inline uint32_t lv_sps_ue(LvSpsBs *b) {
  int z = 0;
  while (b->pos < b->nbits) {
    uint32_t bit = (b->buf[b->pos >> 3] >> (7 - (b->pos & 7))) & 1u;
    b->pos++;
    if (bit) break;
    if (++z > 31) { b->err = 1; return 0; }
  }
  if (b->pos == b->nbits && z > 0) { b->err = 1; return 0; }
  if (z && b->pos + (size_t)z > b->nbits) { b->err = 1; return 0; }
  uint32_t suf = z ? lv_sps_u(b, z) : 0;
  return ((1u << z) - 1u) + suf;
}

static inline int32_t lv_sps_se(LvSpsBs *b) {
  uint32_t v = lv_sps_ue(b);
  return (v & 1u) ? (int32_t)((v + 1u) >> 1) : -(int32_t)(v >> 1);
}

// Parse an H.264 SPS NAL unit (with optional Annex-B start code and including the NAL header byte).
// Returns 0 on success, -1 on invalid/truncated data.
static inline int lv_h264_parse_sps(const uint8_t *nal, size_t len, LvH264Sps *out) {
  if (!nal || !out || len < 4) return -1;
  memset(out, 0, sizeof *out);
  size_t off = 0;
  if (len >= 4 && nal[0] == 0 && nal[1] == 0 && nal[2] == 1) off = 3;
  else if (len >= 5 && nal[0] == 0 && nal[1] == 0 && nal[2] == 0 && nal[3] == 1) off = 4;
  if (off >= len) return -1;
  if ((nal[off] & 0x1fu) != 7u) return -1;
  off++;
  if (off + 3 > len) return -1;

  // Strip RBSP emulation-prevention bytes (00 00 03 -> 00 00).
  uint8_t rbsp[512];
  size_t rlen = 0;
  int zeros = 0;
  for (size_t i = off; i < len && rlen < sizeof rbsp; i++) {
    uint8_t b = nal[i];
    if (zeros >= 2 && b == 0x03u) { zeros = 0; continue; }
    rbsp[rlen++] = b;
    zeros = (b == 0) ? (zeros + 1) : 0;
  }

  LvSpsBs bs = {rbsp, rlen * 8u, 0, 0};
  int profile_idc = (int)lv_sps_u(&bs, 8);
  (void)lv_sps_u(&bs, 8); // constraint flags + reserved_zero_2bits
  (void)lv_sps_u(&bs, 8); // level_idc
  (void)lv_sps_ue(&bs);   // seq_parameter_set_id

  int chroma_format_idc = 1;
  int separate_colour_plane_flag = 0;
  int bit_depth_luma = 8;
  int bit_depth_chroma = 8;
  if (profile_idc == 100 || profile_idc == 110 || profile_idc == 122 || profile_idc == 244 ||
      profile_idc == 44 || profile_idc == 83 || profile_idc == 86 || profile_idc == 118 ||
      profile_idc == 128 || profile_idc == 138 || profile_idc == 139 || profile_idc == 134 || profile_idc == 135) {
    chroma_format_idc = (int)lv_sps_ue(&bs);
    if (chroma_format_idc == 3) separate_colour_plane_flag = (int)lv_sps_u(&bs, 1);
    bit_depth_luma = 8 + (int)lv_sps_ue(&bs);
    bit_depth_chroma = 8 + (int)lv_sps_ue(&bs);
    (void)lv_sps_u(&bs, 1); // qpprime_y_zero_transform_bypass_flag
    if (lv_sps_u(&bs, 1)) { // seq_scaling_matrix_present_flag
      int nlists = (chroma_format_idc != 3) ? 8 : 12;
      for (int i = 0; i < nlists && !bs.err; i++) {
        if (lv_sps_u(&bs, 1)) {
          int sz = (i < 6) ? 16 : 64;
          int last = 8, next = 8;
          for (int j = 0; j < sz && !bs.err; j++) {
            if (next != 0) next = (last + lv_sps_se(&bs) + 256) & 255;
            last = (next == 0) ? last : next;
          }
        }
      }
    }
  }

  (void)lv_sps_ue(&bs); // log2_max_frame_num_minus4
  uint32_t poc_type = lv_sps_ue(&bs);
  if (poc_type == 0) {
    (void)lv_sps_ue(&bs); // log2_max_pic_order_cnt_lsb_minus4
  } else if (poc_type == 1) {
    (void)lv_sps_u(&bs, 1);
    (void)lv_sps_se(&bs);
    (void)lv_sps_se(&bs);
    uint32_t nref = lv_sps_ue(&bs);
    if (nref > 256u) { bs.err = 1; nref = 0; }
    for (uint32_t i = 0; i < nref && !bs.err; i++) (void)lv_sps_se(&bs);
  }

  uint32_t max_refs = lv_sps_ue(&bs);
  (void)lv_sps_u(&bs, 1); // gaps_in_frame_num_value_allowed_flag
  uint32_t mb_w = lv_sps_ue(&bs) + 1u;
  uint32_t mb_h = lv_sps_ue(&bs) + 1u;
  uint32_t frame_mbs_only = lv_sps_u(&bs, 1);
  if (!frame_mbs_only) (void)lv_sps_u(&bs, 1); // mb_adaptive_frame_field_flag
  (void)lv_sps_u(&bs, 1); // direct_8x8_inference_flag

  uint32_t cl = 0, cr = 0, ct = 0, cb = 0;
  if (lv_sps_u(&bs, 1)) { // frame_cropping_flag
    cl = lv_sps_ue(&bs);
    cr = lv_sps_ue(&bs);
    ct = lv_sps_ue(&bs);
    cb = lv_sps_ue(&bs);
  }
  if (bs.err || mb_w == 0 || mb_h == 0 || mb_w > 512u || mb_h > 512u) return -1;

  int coded_w = (int)(mb_w * 16u);
  int coded_h = (int)((2u - frame_mbs_only) * mb_h * 16u);
  int chroma_array_type = separate_colour_plane_flag ? 0 : chroma_format_idc;
  int sub_w = (chroma_array_type == 1 || chroma_array_type == 2) ? 2 : 1;
  int sub_h = (chroma_array_type == 1) ? 2 : 1;
  int ux = (chroma_array_type == 0) ? 1 : sub_w;
  int uy = ((chroma_array_type == 0) ? 1 : sub_h) * (int)(2u - frame_mbs_only);
  int cw = (int)(cl + cr) * ux;
  int ch = (int)(ct + cb) * uy;
  if (cw >= coded_w || ch >= coded_h) return -1;

  // The colours, from the usage information after it (VUI) if there is any; cut short, they're not said
  int matrix = 2, full_range = 0;
  if (lv_sps_u(&bs, 1)) {                     // vui_parameters_present_flag
    if (lv_sps_u(&bs, 1) && lv_sps_u(&bs, 8) == 255) (void)lv_sps_u(&bs, 32); // aspect_ratio_idc, its own ratio
    if (lv_sps_u(&bs, 1)) (void)lv_sps_u(&bs, 1);                             // overscan
    if (lv_sps_u(&bs, 1)) {                   // video_signal_type_present_flag
      (void)lv_sps_u(&bs, 3);                 // video_format
      full_range = (int)lv_sps_u(&bs, 1);
      if (lv_sps_u(&bs, 1)) { (void)lv_sps_u(&bs, 16); matrix = (int)lv_sps_u(&bs, 8); } // colour_primaries and transfer_characteristics before it
    }
  }
  if (bs.err) { matrix = 2; full_range = 0; }

  out->profile_idc = profile_idc;
  out->chroma_format_idc = chroma_format_idc;
  out->bit_depth_luma = bit_depth_luma;
  out->bit_depth_chroma = bit_depth_chroma;
  out->max_num_ref_frames = (int)max_refs;
  out->coded_w = coded_w;
  out->coded_h = coded_h;
  out->width = coded_w - cw;
  out->height = coded_h - ch;
  out->matrix = matrix;
  out->full_range = full_range;
  return 0;
}

// Extract the first valid SPS from either an avcC box or an Annex-B byte stream.
static inline int lv_h264_parse_extradata(const uint8_t *ex, size_t n, LvH264Sps *out) {
  if (!ex || !out || n < 4) return -1;
  if (n >= 7 && ex[0] == 1u) {
    size_t at = 5;
    int cnt = ex[at++] & 0x1f;
    for (int k = 0; k < cnt && at + 2 <= n; k++) {
      size_t l = ((size_t)ex[at] << 8) | ex[at + 1];
      at += 2;
      if (at + l > n) break;
      if (l >= 4 && lv_h264_parse_sps(ex + at, l, out) == 0) return 0;
      at += l;
    }
    return -1;
  }
  for (size_t i = 0; i + 4 <= n; i++) {
    size_t sc = 0;
    if (ex[i] == 0 && ex[i + 1] == 0 && ex[i + 2] == 1) sc = 3;
    else if (i + 4 < n && ex[i] == 0 && ex[i + 1] == 0 && ex[i + 2] == 0 && ex[i + 3] == 1) sc = 4;
    if (!sc) continue;
    size_t start = i + sc;
    size_t end = n;
    for (size_t j = start + 1; j + 3 <= n; j++) {
      if (ex[j] == 0 && ex[j + 1] == 0 && (ex[j + 2] == 1 || (j + 3 < n && ex[j + 2] == 0 && ex[j + 3] == 1))) {
        end = j;
        break;
      }
    }
    if (start < end && (ex[start] & 0x1fu) == 7u && lv_h264_parse_sps(ex + start, end - start, out) == 0) return 0;
    i = (end > 0) ? end - 1 : i;
  }
  return -1;
}
