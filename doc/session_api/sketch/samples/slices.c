/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright(c) 2026 Intel Corporation
 */

/* Send and receive video in slices: the first packets leave while the camera still
 * delivers the picture, and the receiver works on the lines that are there. The configs
 * have MTL_SESSION_FLAG_SLICES and slice_lines = STEP. Needs step 10; the calls come with
 * step 7.
 */

#include "mtl_session.h"

/* Waits for lines from to to - 1 of the picture and copies them. false: no signal. */
bool camera_read(void* addr, size_t linesize, uint32_t from, uint32_t to);
void process_lines(const void* addr, size_t linesize, uint32_t from, uint32_t to);

#define STEP 36 /* lines, 1080 / 30 */

int send_slices(mtl_session_handle tx, uint32_t height) {
  while (true) {
    struct mtl_frame* frame;
    int ret = mtl_session_acquire_frame(tx, &frame, UINT64_MAX);
    if (ret < 0) return ret == -ECANCELED ? 0 : ret; /* stopped by another thread */

    /* After the first submit_lines the frame goes out, whatever happens. So a missing
     * signal gives a picture with old lines, and not a stream that stands still. */
    for (uint32_t line = 0; line < height; line += STEP) {
      uint32_t end = line + STEP < height ? line + STEP : height;
      if (!camera_read(frame->addr[0], frame->linesize[0], line, end)) break;
      if (end < height) ret = mtl_session_submit_lines(tx, frame, end);
      if (ret < 0) break;
    }
    ret = mtl_session_submit_frame(tx, frame); /* the rest is ready too */
    if (ret < 0) {
      mtl_session_release_frame(tx, frame);
      return ret;
    }
  }
}

int receive_slices(mtl_session_handle rx, uint32_t height) {
  while (true) {
    struct mtl_frame* frame; /* comes with its first lines */
    int ret = mtl_session_acquire_frame(rx, &frame, UINT64_MAX);
    if (ret < 0) return ret == -ECANCELED ? 0 : ret;

    for (uint32_t line = 0; line < height && ret == 0; line += STEP) {
      uint32_t end = line + STEP < height ? line + STEP : height;
      /* -ENODATA: packets were lost. -ETIMEDOUT: the sender is gone. */
      ret = mtl_session_wait_lines(rx, frame, end, ST_NS_PER_S / 10);
      if (ret == 0) process_lines(frame->addr[0], frame->linesize[0], line, end);
    }
    mtl_session_release_frame(rx, frame);
  }
}
