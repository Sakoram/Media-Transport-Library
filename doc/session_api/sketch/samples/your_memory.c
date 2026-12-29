/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright(c) 2026 Intel Corporation
 */

/* Send pictures from memory of the program without a copy. How does the program learn
 * that a picture was sent? Acquire gives it the same frame again, with its picture in
 * addr[0].
 */

#include "mtl_session.h"

/* The pictures of the program lie in one page-aligned region. */
void* next_picture(void); /* NULL: the end */
void picture_free(void* picture);

int send_your_memory(mtl_handle mt, struct mtl_session_config* config, void* region,
                     size_t region_size) {
  int ret = mtl_memory_add(mt, region, region_size); /* once, not per frame */
  if (ret < 0) return ret;

  config->flags |= MTL_SESSION_FLAG_OWN_MEMORY;
  mtl_session_handle tx;
  ret = mtl_session_create(mt, config, &tx);
  if (ret < 0) goto remove;

  while (true) {
    struct mtl_frame* frame;
    ret = mtl_frame_acquire(tx, &frame, MTL_MS(1000));
    if (ret == -ETIMEDOUT) continue;
    if (ret < 0) break;

    if (frame->addr[0]) picture_free(frame->addr[0]); /* sent, and ours again */
    frame->addr[0] = next_picture();
    if (frame->addr[0]) ret = mtl_frame_submit(tx, frame, 0);
    bool end = !frame->addr[0] || ret < 0;
    mtl_frame_release(frame);
    if (end) break;
  }

  mtl_session_free(tx, MTL_MS(1000));
remove:
  if (mtl_memory_remove(mt, region) < 0) return -EBUSY; /* do not free the region yet */
  return ret;
}
