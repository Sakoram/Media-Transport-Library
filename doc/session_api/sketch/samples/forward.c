/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright(c) 2026 Intel Corporation
 */

/* Forward one input to several outputs without copying a picture. MTL counts who still
 * reads a frame and fills it again after the last one, so this program does not count.
 *
 * The outputs have delay_ns = MTL_DELAY_ANY: the RTP timestamp stays that of the input,
 * and each frame leaves as soon as it can.
 */

#include <stdio.h>

#include "mtl_session.h"

bool app_stopped(void);

int forward(mtl_session_handle rx, const mtl_session_handle* tx, int num) {
  while (!app_stopped()) {
    struct mtl_frame* frame;
    int ret = mtl_frame_acquire(rx, &frame, MTL_MS(100));
    if (ret == -ETIMEDOUT) continue;
    if (ret < 0) return ret;

    for (int i = 0; i < num;
         i++) /* an output that is stuck does not disturb the others */
      if (mtl_frame_submit(tx[i], frame, frame->media_time) < 0)
        printf("output %d: %s\n", i, mtl_last_error());
    mtl_frame_release(frame);
  }
  return 0; /* the caller frees the outputs first, then the input */
}
