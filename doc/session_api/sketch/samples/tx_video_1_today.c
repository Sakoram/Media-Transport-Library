/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright(c) 2026 Intel Corporation
 */

/* Send 1080p59.94 video with today's API. Needs no step: this works now. Compare
 * it with tx_video_2_steps.c and tx_video_3_goal.c. In all samples mt is started.
 */

#include <errno.h>
#include <mtl/st_pipeline_api.h>
#include <stdatomic.h>
#include <stdio.h>

bool app_stopped(void);
void draw(void* addr, size_t linesize, uint64_t index);

struct tx_app {
  atomic_uint done;
  atomic_uint late;
};

/* Both callbacks run on MTL's pinned core: count, never wait. */
static int tx_frame_done(void* priv, struct st_frame* frame) {
  MTL_MAY_UNUSED(frame); /* has a status and times, but not how close it was */
  ((struct tx_app*)priv)->done++;
  return 0;
}

static int tx_frame_late(void* priv, uint64_t epoch_skipped) {
  MTL_MAY_UNUSED(epoch_skipped); /* how many frame times, but not which frame */
  ((struct tx_app*)priv)->late++;
  return 0;
}

int tx_video(mtl_handle mt) {
  struct tx_app app = {0};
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
      .flags = ST20P_TX_FLAG_BLOCK_GET,
      .priv = &app,
      .notify_frame_done = tx_frame_done,
      .notify_frame_late = tx_frame_late,
  };
  st20p_tx_handle tx = st20p_tx_create(mt, &ops);
  if (!tx) return -EIO; /* the reason is only in the log */

  int ret = 0;
  uint64_t index = 0;
  while (!app_stopped()) {
    struct st_frame* frame = st20p_tx_get_frame(tx);
    if (!frame) continue; /* nothing free for 1 s, or a dead session: both are NULL */

    draw(frame->addr[0], frame->linesize[0], index++);
    ret = st20p_tx_put_frame(tx, frame);
    if (ret < 0) break;
  }

  st20p_tx_free(tx); /* waits for queued frames, but does not say if they were sent */
  printf("%u done, %u times late\n", app.done, app.late);
  return ret;
}
