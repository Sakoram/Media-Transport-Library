/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright(c) 2026 Intel Corporation
 */

/* Receive a picture, change it on the GPU, and send it. No thread waits for the GPU: its
 * driver calls back when the work is done. NOT TRIED: evolution.md, step 8.
 *
 * rx and tx use buffers that the GPU can address (config.memory, mtl_memory_add). tx has
 * video.slice_lines = height, so that it takes a frame before it is finished, and
 * delay_ns = MTL_DELAY_ANY, because the time of a received picture has passed.
 */

#include "mtl_session.h"

bool app_stopped(void);
/* Queues the work and returns at once. When the GPU is done, its driver calls done(arg).
 */
void gpu_run(const void* in, void* out, void (*done)(void* arg), void* arg);

static void gpu_done(void* arg) {
  struct mtl_frame* out = arg;
  mtl_frame_release(out->opaque); /* the received picture was read: MTL may fill it */
  mtl_frame_release(out);         /* the new picture is ready: MTL may send it */
}

int gpu_process(mtl_session_handle rx, mtl_session_handle tx) {
  while (!app_stopped()) {
    struct mtl_frame *in, *out;
    int ret = mtl_frame_acquire(rx, &in, MTL_MS(100));
    if (ret == -ETIMEDOUT) continue;
    if (ret < 0) return ret;
    if (mtl_frame_acquire(tx, &out, 0) < 0) { /* the GPU or the output is too slow */
      mtl_frame_release(in);
      continue;
    }
    out->opaque = in;
    mtl_frame_submit(tx, out, in->media_time); /* before the picture is ready */
    gpu_run(in->addr[0], out->addr[0], gpu_done, out);
  }
  return 0; /* the caller waits for all gpu_done calls, then frees tx, then rx */
}
