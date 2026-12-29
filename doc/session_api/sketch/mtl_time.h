/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright(c) 2026 Intel Corporation
 */

/**
 * @file mtl_time.h
 *
 * DESIGN SKETCH, not installed. Frame numbers, sample numbers and times. These helpers
 * need no session, work today, and are tested (doc/session_api/evolution.md, step 5).
 */

#ifndef _MTL_TIME_H_
#define _MTL_TIME_H_

#include <mtl/st_api.h>

#define ST_NS_PER_S UINT64_C(1000000000)
#define MTL_MS(ms) ((uint64_t)(ms) * 1000000) /**< milliseconds as ns, for timeouts */

/** The exact frame rate, num / den frames (interlaced: fields) per second. */
static inline void st_fps_rational(enum st_fps fps, uint32_t* num, uint32_t* den) {
  /* in the order of enum st_fps */
  static const uint16_t rate[ST_FPS_MAX] = {60,  50, 30, 25, 120, 120,
                                            100, 60, 30, 24, 24};
  bool ntsc = fps == ST_FPS_P59_94 || fps == ST_FPS_P29_97 || fps == ST_FPS_P119_88 ||
              fps == ST_FPS_P23_98;
  *num = rate[fps] * (ntsc ? 1000u : 1u);
  *den = ntsc ? 1001u : 1u;
}

/** Media time of frame `index`, counted from the TAI epoch: floor(index / fps). */
static inline uint64_t st_frame_media_time(enum st_fps fps, uint64_t index) {
  uint32_t num, den;
  st_fps_rational(fps, &num, &den);
  /* split, as index * den * 10^9 does not fit 64 bits */
  return index / num * den * ST_NS_PER_S + index % num * den * ST_NS_PER_S / num;
}

/**
 * The first frame whose media time is not before `time`. Use it to plan. It is not for a
 * time made from an RTP timestamp, which is rounded: a received frame has its index
 * already.
 */
static inline uint64_t st_frame_index_at(enum st_fps fps, uint64_t time) {
  uint32_t num, den;
  st_fps_rational(fps, &num, &den);
  uint64_t period = den * ST_NS_PER_S; /* of num frames */
  uint64_t index = time / period * num + time % period * num / period;
  return st_frame_media_time(fps, index) < time ? index + 1 : index;
}

/**
 * For times that jitter, as those of a camera: the frame that belongs to `time`, if
 * `expected` should come next. It is `expected`, unless `time` is more than 5/8 of a
 * frame time away from it; then it is the nearest one. Call it once per picture, and give
 * video and captions the same result.
 */
static inline uint64_t st_frame_index_follow(enum st_fps fps, uint64_t expected,
                                             uint64_t time) {
  uint64_t start = st_frame_media_time(fps, expected);
  uint64_t length = st_frame_media_time(fps, expected + 1) - start;
  uint64_t away = time > start ? time - start : start - time;
  if (away <= length * 5 / 8) return expected;
  uint64_t after = st_frame_index_at(fps, time);
  if (!after) return 0;
  uint64_t late = time - st_frame_media_time(fps, after - 1);
  return late < st_frame_media_time(fps, after) - time ? after - 1 : after;
}

/** Media time of audio sample `index`, counted from the TAI epoch. */
static inline uint64_t st_sample_media_time(uint32_t sample_rate, uint64_t index) {
  return index / sample_rate * ST_NS_PER_S +
         index % sample_rate * ST_NS_PER_S / sample_rate;
}

/**
 * The first moment not before `time` at which a frame and a 48 or 96 kHz audio sample
 * start together: the common start of the streams of one programme. If fps counts
 * fields, a first field starts there.
 */
static inline uint64_t st_common_start(enum st_fps fps, uint64_t time) {
  uint32_t num, den;
  st_fps_rational(fps, &num, &den);
  uint64_t step = den == 1001 ? 500500000 : (num % 25 == 0 ? 200000000 : 500000000);
  return (time + step - 1) / step * step;
}

#endif
