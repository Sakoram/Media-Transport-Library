/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright(c) 2026 Intel Corporation
 */

/* Receive video on two legs (ST 2022-7) and show it without a copy: a display thread
 * reads the frame and releases it later. A black screen says why it is black.
 */

#include <inttypes.h>
#include <stdio.h>

#include "mtl_session.h"

bool app_stopped(void);
/* Shows the picture, then calls release(arg) once, from a thread of its own. */
void display(const struct mtl_frame* frame, void (*release)(void* arg), void* arg);
void display_text(const char* text);
void display_flush(void); /* returns when every release call has returned */

static void release_frame(void* arg) {
  mtl_frame_release(arg); /* works from any thread */
}

int rx_video(mtl_handle mt, const struct mtl_session_video* video) {
  struct mtl_session_config config = {
      .size = sizeof(config),
      .dir = MTL_SESSION_RX,
      .media = MTL_SESSION_VIDEO,
      .flags = MTL_SESSION_FLAG_INCOMPLETE,
      .leg[0] = {.ip = "239.168.85.20", .udp_port = 20000},
      .leg[1] = {.ip = "239.168.86.20", .udp_port = 20000},
      .video = *video,
      .frame_count = 6, /* the display holds up to 3, MTL needs the others */
  };
  mtl_session_handle rx;
  int ret = mtl_session_create(mt, &config, &rx);
  if (ret < 0) return ret;

  uint64_t expected = 0;
  while (!app_stopped()) {
    struct mtl_frame* frame;
    ret = mtl_frame_acquire(rx, &frame, MTL_MS(100));
    if (ret == -ETIMEDOUT) {
      char why[256];
      mtl_health(mt, rx, why, sizeof(why));
      display_text(why); /* "... The packets have another payload type. ..." */
      continue;
    }
    if (ret < 0) break;

    if (expected && frame->media_index > expected)
      printf("%" PRIu64 " frames are missing\n", frame->media_index - expected);
    expected = frame->media_index + 1;

    if (frame->cause) /* damaged: the last picture stays on the screen */
      mtl_frame_release(frame);
    else
      display(frame, release_frame, frame);
  }

  display_flush(); /* free comes after the last release */
  mtl_session_free(rx, 0);
  return ret == -EIO ? ret : 0;
}
