/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright(c) 2026 Intel Corporation
 */

/* Send pictures from your own memory without a copy. The result of a frame says when its
 * memory is free again. Needs step 10; the parts come with steps 5 and 9.
 */

#include "mtl_session.h"

/* The pool of the program: frame_count pictures or more, in one page-aligned region. */
void* next_picture(void); /* NULL: the end */
void picture_free(void* picture);

static void free_sent_pictures(mtl_session_handle tx) {
  struct st_tx_result result;
  while (mtl_session_get_result(tx, &result, sizeof(result), 0) == 0)
    picture_free(result.opaque); /* sent or not: it is ours again */
}

/* config: TX video of one plane, flags EXT_FRAME, RESULTS and ZERO_COPY */
int send_your_memory(mtl_handle mt, const struct mtl_session_config* config, void* region,
                     size_t region_size) {
  mtl_iova_t iova = mtl_dma_map(mt, region, region_size); /* slow: once, not per frame */
  if (iova == MTL_BAD_IOVA) return -EIO;

  const struct mtl_session_video* v = &config->video;
  struct st_ext_frame ext = {
      /* no iova: MTL knows it from mtl_dma_map() */
      .linesize[0] = st_frame_least_linesize(v->frame_fmt, v->width, 0),
      .size = st_frame_size(v->frame_fmt, v->width, v->height, v->interlaced),
  };
  mtl_session_handle tx;
  int ret = mtl_session_create(mt, config, &tx);
  if (ret < 0) goto unmap;

  while (true) {
    free_sent_pictures(tx); /* before next_picture(), which may wait for a free one */
    struct mtl_frame* frame;
    ret = mtl_session_acquire_frame(tx, &frame, ST_NS_PER_S);
    if (ret == -ETIMEDOUT || ret == -ENOBUFS) continue;
    if (ret < 0) break;

    void* picture = next_picture();
    if (!picture) {
      mtl_session_release_frame(tx, frame);
      break;
    }
    ext.addr[0] = frame->opaque = picture;
    ret = mtl_session_submit_ext_frame(tx, frame, &ext);
    if (ret < 0) { /* not submitted, so no result: both are still ours */
      mtl_session_release_frame(tx, frame);
      picture_free(picture);
      break;
    }
  }

  mtl_session_drain(tx, ST_NS_PER_S);
  free_sent_pictures(tx); /* the last ones, flushed frames too */
  mtl_session_free(tx);   /* now every picture is ours, also without a result */
unmap:
  mtl_dma_unmap(mt, region, iova, region_size); /* only after the free */
  return ret;
}
