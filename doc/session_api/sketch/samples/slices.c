/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright(c) 2026 Intel Corporation
 */

/* Send and receive video in slices: the first packets leave while the camera still
 * delivers the picture, and the receiver works on the lines that are there. Both sessions
 * have video.slice_lines = STEP.
 */

#include "mtl_session.h"

bool app_stopped(void);
/* Waits for lines from to to - 1 of the picture and copies them. false: no signal. */
bool camera_read(void* addr, size_t linesize, uint32_t from, uint32_t to);
void process_lines(const void* addr, size_t linesize, uint32_t from, uint32_t to);

#define STEP 36 /* lines, 1080 / 30 */

static uint32_t min_u32(uint32_t a, uint32_t b) {
  return a < b ? a : b;
}

int send_slices(mtl_session_handle tx, uint32_t height) {
  int ret = 0;
  while (!app_stopped() && ret == 0) {
    struct mtl_frame* frame;
    ret = mtl_frame_acquire(tx, &frame, MTL_MS(100));
    if (ret == -ETIMEDOUT)
      ret = 0;
    else if (ret == 0) {
      ret = mtl_frame_submit(tx, frame, 0); /* before it is filled */
      for (uint32_t line = 0; line < height && ret == 0; line += STEP) {
        uint32_t end = min_u32(line + STEP, height);
        if (!camera_read(frame->addr[0], frame->linesize[0], line, end)) break;
        ret = mtl_frame_set_lines(frame, end);
      }
      /* Also ends a picture without a signal. It goes out with old lines at its end, and
       * the stream does not stand still. */
      mtl_frame_release(frame);
    }
  }
  return ret;
}

int receive_slices(mtl_session_handle rx, uint32_t height) {
  while (!app_stopped()) {
    struct mtl_frame* frame; /* comes with its first lines */
    int ret = mtl_frame_acquire(rx, &frame, MTL_MS(100));
    if (ret == -ETIMEDOUT) continue;
    if (ret < 0) return ret;

    for (uint32_t line = 0; line < height; line += STEP) {
      uint32_t end = min_u32(line + STEP, height);
      /* -ENODATA: packets were lost. -ETIMEDOUT: the sender is gone. */
      if (mtl_frame_wait_lines(frame, end, MTL_MS(100)) < 0) break;
      process_lines(frame->addr[0], frame->linesize[0], line, end);
    }
    mtl_frame_release(frame);
  }
  return 0;
}
