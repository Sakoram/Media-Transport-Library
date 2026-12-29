/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright(c) 2026 Intel Corporation
 */

/* The program of tx_video_1_today.c after steps 4 and 5: a get call says why there is no
 * frame, and each frame has a result. No callback and no atomic counter is left.
 */

#include <inttypes.h>
#include <stdio.h>

#include "st_pipeline_next.h"

bool app_stopped(void);
void draw(void* addr, size_t linesize, uint64_t index);

/* Runs in the thread of the program, so it may print, lock or wait. */
static void tx_read_results(st20p_tx_handle tx) {
  struct st_tx_result result;
  while (st20p_tx_get_result(tx, &result, sizeof(result), 0) == 0)
    if (result.outcome != ST_TX_SENT)
      printf("frame %" PRIu64 ": outcome %d, margin %" PRId64 " ns\n", result.seq,
             result.outcome, result.margin_ns);
}

int tx_video(mtl_handle mt) {
  struct st20p_tx_ops ops = {
      .port = {.num_port = 1,
               .port[0] = "0000:af:00.0",
               .dip_addr[0] = {239, 1, 1, 1},
               .udp_port[0] = 20000,
               .payload_type = 112},
      .width = 1920,
      .height = 1080,
      .fps = ST_FPS_P59_94,
      .input_fmt = ST_FRAME_FMT_YUV422RFC4175PG2BE10,
      .transport_fmt = ST20_FMT_YUV_422_10BIT,
      .framebuff_cnt = 3,
      .flags = ST_PIPELINE_TX_FLAG_RESULTS,
  };
  st20p_tx_handle tx = st20p_tx_create(mt, &ops);
  if (!tx) return -EIO;

  int ret = 0;
  uint64_t index = 0;
  while (!app_stopped()) {
    tx_read_results(tx);
    struct st_frame* frame;
    ret = st20p_tx_get_frame_timed(tx, &frame, ST_NS_PER_S);
    if (ret == -ETIMEDOUT || ret == -ENOBUFS) continue; /* read results, then get again */
    if (ret < 0) break;                                 /* -EIO: the session is dead */

    draw(frame->addr[0], frame->linesize[0], index++);
    ret = st20p_tx_put_frame(tx, frame);
    if (ret < 0) break;
  }

  tx_read_results(tx);
  st20p_tx_free(tx); /* step 5 also has a drain for it: tx_video_3_goal.c */
  return app_stopped() ? 0 : ret;
}
