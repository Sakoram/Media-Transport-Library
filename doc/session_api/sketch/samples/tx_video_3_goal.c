/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright(c) 2026 Intel Corporation
 */

/* The program of tx_video_1_today.c at the goal, after step 10. The loop is that of
 * tx_video_2_steps.c with other names; audio and ancillary data use the same calls.
 */

#include <inttypes.h>
#include <stdio.h>

#include "mtl_session.h"

bool app_stopped(void);
void draw(void* addr, size_t linesize, uint64_t index);

static void tx_read_results(mtl_session_handle tx) {
  struct st_tx_result result;
  while (mtl_session_get_result(tx, &result, sizeof(result), 0) == 0)
    if (result.outcome != ST_TX_SENT)
      printf("frame %" PRIu64 ": outcome %d, margin %" PRId64 " ns\n", result.seq,
             result.outcome, result.margin_ns);
}

int tx_video(mtl_handle mt) {
  struct mtl_session_config config;
  mtl_session_config_init(&config);
  config.dir = MTL_SESSION_TX;
  config.media = MTL_SESSION_VIDEO;
  config.flags = MTL_SESSION_FLAG_RESULTS;
  config.num_leg = 1;
  config.leg[0] = (struct mtl_session_leg){
      .port = "0000:af:00.0", .ip = {239, 1, 1, 1}, .udp_port = 20000};
  config.payload_type = 112;
  config.video =
      (struct mtl_session_video){.width = 1920,
                                 .height = 1080,
                                 .fps = ST_FPS_P59_94,
                                 .frame_fmt = ST_FRAME_FMT_YUV422RFC4175PG2BE10,
                                 .wire_fmt = ST20_FMT_YUV_422_10BIT};
  mtl_session_handle tx;
  int ret = mtl_session_create(mt, &config, &tx);
  if (ret < 0) {
    printf("create failed: %s\n", mtl_last_error());
    return ret;
  }

  uint64_t index = 0;
  while (!app_stopped()) {
    tx_read_results(tx);
    struct mtl_frame* frame;
    ret = mtl_session_acquire_frame(tx, &frame, ST_NS_PER_S);
    if (ret == -ETIMEDOUT || ret == -ENOBUFS) continue; /* read results, then get again */
    if (ret < 0) break;                                 /* -EIO: the session is dead */

    draw(frame->addr[0], frame->linesize[0], index++);
    ret = mtl_session_submit_frame(tx, frame);
    if (ret < 0) {
      mtl_session_release_frame(tx, frame); /* still ours; free would return -EBUSY */
      break;
    }
  }

  mtl_session_drain(tx, ST_NS_PER_S); /* up to 1 s for the last frames */
  tx_read_results(tx);
  mtl_session_free(tx);
  return app_stopped() ? 0 : ret;
}
