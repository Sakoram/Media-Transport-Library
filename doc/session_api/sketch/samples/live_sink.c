/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright(c) 2026 Intel Corporation
 *
 * The media time in a live sink, for example of GStreamer or OBS.
 *
 * The framework gives each buffer a time on the clock of the host. ST 2110 needs it on
 * the clock of MTL. All streams of one programme share one struct live_clock, so they get
 * the same latency and the same shift, and stay in sync. If they have threads of their
 * own, protect the struct with a lock of yours.
 */

#include <stdlib.h>
#include <time.h>

#include "mtl_session.h"

struct live_clock {
  mtl_handle mt;
  enum st_fps fps; /* of the video. Interlaced: fields */
  bool interlaced;
  uint64_t latency_ns; /* the largest that any stream of the programme needs */
  int64_t to_mtl;      /* clock of MTL minus clock of the host */
  uint64_t shift;      /* moves the first picture to a frame start */
  uint64_t picture;    /* frame index of the next picture */
};

static uint64_t host_now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec * ST_NS_PER_S + t.tv_nsec;
}

/* Call it again every second or so, because the two clocks drift. */
void live_clock_measure(struct live_clock* c) {
  uint64_t best = UINT64_MAX;
  for (int i = 0; i < 5; i++) {
    uint64_t before = host_now();
    uint64_t mtl = mtl_ptp_read_time(c->mt);
    uint64_t took = host_now() - before;
    if (took >= best) continue; /* interrupted between the two reads */
    best = took;
    c->to_mtl = (int64_t)(mtl - before - took / 2);
  }
}

static uint64_t to_mtl_time(const struct live_clock* c, uint64_t host_time) {
  return host_time + c->to_mtl + c->latency_ns + c->shift;
}

/* Once, with the first picture, before any stream submits. */
void live_clock_start(struct live_clock* c, uint64_t host_time) {
  live_clock_measure(c);
  c->shift = 0;
  uint64_t time = to_mtl_time(c, host_time);
  c->picture = st_frame_index_at(c->fps, time);
  if (c->interlaced && c->picture % 2) c->picture++; /* begin with a first field */
  c->shift = st_frame_media_time(c->fps, c->picture) - time;
}

/* Once per picture. Give the result to the video frame and to its captions. */
uint64_t live_picture_time(struct live_clock* c, uint64_t host_time) {
  uint64_t index = st_frame_index_follow(c->fps, c->picture, to_mtl_time(c, host_time));
  c->picture = index + 1;
  return st_frame_media_time(c->fps, index);
}

/*
 * Once per audio buffer of `samples` samples; *next starts at 0. The times jitter, so
 * count the samples. But the clock of a sound card drifts: at 10 ppm it is 36 ms after an
 * hour. Beyond 1 ms this jumps, which can be heard; a good sink resamples instead.
 */
uint64_t live_audio_time(const struct live_clock* c, uint32_t rate, uint64_t* next,
                         uint32_t samples, uint64_t host_time) {
  uint64_t time = to_mtl_time(c, host_time);
  uint64_t index = time / ST_NS_PER_S * rate + time % ST_NS_PER_S * rate / ST_NS_PER_S;
  if (llabs((long long)(index - *next)) > rate / 1000) *next = index;
  index = *next;
  *next += samples;
  return st_sample_media_time(rate, index);
}
