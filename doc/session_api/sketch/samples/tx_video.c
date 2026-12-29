/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright(c) 2026 Intel Corporation
 */

/* Send 1080p59.94 video, and report each frame that was not sent, with the reason. This
 * is a whole program: with "kernel:lo" it runs on any computer.
 */

#include <inttypes.h>
#include <stdio.h>

#include "mtl_session.h"

bool app_stopped(void);
void draw(void* addr, size_t linesize, uint64_t number);

static int fail(const char* what) {
  fprintf(stderr, "%s: %s\n", what, mtl_last_error());
  return 1;
}

int main(void) {
  mtl_handle mt;
  if (mtl_open("kernel:lo", &mt) < 0) return fail("open");

  struct mtl_session_config config = {
      .size = sizeof(config),
      .dir = MTL_SESSION_TX,
      .media = MTL_SESSION_VIDEO,
      .leg[0] = {.ip = "239.168.85.20", .udp_port = 20000},
      .video = {.width = 1920,
                .height = 1080,
                .fps = ST_FPS_P59_94,
                .frame_fmt = ST_FRAME_FMT_V210,
                .wire_fmt = ST20_FMT_YUV_422_10BIT},
  };
  mtl_session_handle tx;
  if (mtl_session_create(mt, &config, &tx) < 0) return fail("create");

  for (uint64_t number = 0; !app_stopped(); number++) {
    struct mtl_frame* frame;
    int ret = mtl_frame_acquire(tx, &frame, MTL_MS(100));
    if (ret == -ETIMEDOUT) continue; /* all frames wait, for example for a link */
    if (ret < 0) break;

    if (frame->cause) /* of the picture that was in this frame before */
      printf("frame %" PRIu64 " was not sent: %s\n", frame->media_index,
             mtl_cause_text(frame->cause)->meaning);
    draw(frame->addr[0], frame->linesize[0], number);
    if (mtl_frame_submit(tx, frame, 0) < 0) fail("submit");
    mtl_frame_release(frame);
  }

  mtl_session_free(tx, MTL_MS(1000)); /* sends what is queued */
  mtl_close(mt);
  return 0;
}
