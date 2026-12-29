/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright(c) 2026 Intel Corporation
 */

/* Receive video on two legs (ST 2022-7) and show it without a copy: a display thread
 * reads the frame and puts it back later. Finds lost frames and packets. Needs step 10.
 */

#include <inttypes.h>
#include <stdio.h>

#include "mtl_session.h"

bool app_stopped(void);
/* Shows the picture, then calls release(arg) once, from a thread of its own. */
void display(const void* addr, size_t linesize, void (*release)(void* arg), void* arg);
void display_repeat_last(void);
void display_flush(void); /* returns when every release call has returned */

static void release_frame(void* arg) {
  struct mtl_frame* frame = arg;
  mtl_session_release_frame(frame->opaque, frame); /* works from any thread */
}

static void check_frame(const struct mtl_frame* frame, uint64_t expected) {
  if (expected && frame->media_index > expected)
    printf("%" PRIu64 " frames never came\n", frame->media_index - expected);
  for (int leg = 0; leg < 2; leg++) /* a weak leg shows here before a picture is lost */
    if (frame->pkts_recv[leg] < frame->pkts_total)
      printf("leg %d: %u of %u packets\n", leg, frame->pkts_recv[leg], frame->pkts_total);
}

int rx_video(mtl_handle mt, const struct mtl_session_video* video) {
  struct mtl_session_config config;
  mtl_session_config_init(&config);
  config.dir = MTL_SESSION_RX;
  config.media = MTL_SESSION_VIDEO;
  config.flags = MTL_SESSION_FLAG_INCOMPLETE;
  config.num_leg = 2;
  config.leg[0] = (struct mtl_session_leg){
      .port = "0000:af:00.0", .ip = {239, 1, 1, 1}, .udp_port = 20000};
  config.leg[1] = (struct mtl_session_leg){
      .port = "0000:af:00.1", .ip = {239, 2, 1, 1}, .udp_port = 20000};
  config.payload_type = 112;
  config.video = *video;
  config.frame_count = 6; /* the display holds up to 3, MTL needs the others */
  mtl_session_handle rx;
  int ret = mtl_session_create(mt, &config, &rx);
  if (ret < 0) return ret;

  uint64_t expected = 0;
  while (!app_stopped()) {
    struct mtl_frame* frame;
    ret = mtl_session_acquire_frame(rx, &frame, ST_NS_PER_S / 10);
    if (ret == -ETIMEDOUT) continue; /* no signal */
    if (ret < 0) break;

    check_frame(frame, expected);
    expected = frame->media_index + 1;
    if (frame->status == ST_FRAME_STATUS_CORRUPTED) {
      display_repeat_last();
      mtl_session_release_frame(rx, frame);
    } else {
      frame->opaque = rx;
      display(frame->addr[0], frame->linesize[0], release_frame, frame);
    }
  }

  display_flush(); /* free comes after the last release */
  mtl_session_free(rx);
  return app_stopped() ? 0 : ret;
}
