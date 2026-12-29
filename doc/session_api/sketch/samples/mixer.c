/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright(c) 2026 Intel Corporation
 */

/* Mix several inputs. Every input shows the picture of the same moment. One that is late
 * or gone keeps its last picture, and never stops the output.
 */

#include <unistd.h>

#include "mtl_session.h"

#define FPS ST_FPS_P59_94
#define INPUTS 3

bool app_stopped(void);
void mix(struct mtl_frame* out,
         struct mtl_frame* const in[INPUTS]); /* in[i] may be NULL */

struct input {
  mtl_session_handle rx;
  struct mtl_frame* now;  /* the picture to show */
  struct mtl_frame* next; /* it came already, but its time is still to come */
};

static void sleep_until(mtl_handle mt, uint64_t time) {
  uint64_t now = mtl_ptp_read_time(mt);
  if (time > now) usleep((time - now) / 1000);
}

/* Moves input->now to frame `index`, if that comes before `deadline`. */
static void follow(mtl_handle mt, struct input* input, uint64_t index,
                   uint64_t deadline) {
  while (true) {
    if (!input->next) {
      uint64_t now = mtl_ptp_read_time(mt);
      uint64_t left = deadline > now ? deadline - now : 0;
      if (mtl_frame_acquire(input->rx, &input->next, left) < 0) return;
    }
    if (input->next->media_index > index + 3) { /* a wrong clock: do not wait for it */
      mtl_frame_release(input->next);
      input->next = NULL;
      continue;
    }
    if (input->next->media_index > index) return;
    if (input->now) mtl_frame_release(input->now);
    input->now = input->next;
    input->next = NULL;
    if (input->now->media_index == index) return;
  }
}

/* The inputs have frame_count 6. The output has a delay_ns of two frame times: one until
 * the pictures are complete, one to mix them. */
int mixer(mtl_handle mt, struct input input[INPUTS], mtl_session_handle tx) {
  int ret = 0;
  uint64_t index = st_frame_index_at(FPS, mtl_ptp_read_time(mt));
  for (; !app_stopped() && ret != -EIO; index++) {
    /* All pictures of frame `index` are here one frame time and a bit after it begins. */
    uint64_t deadline = st_frame_media_time(FPS, index + 1) + MTL_MS(3);
    struct mtl_frame *in[INPUTS], *out;
    for (int i = 0; i < INPUTS; i++) {
      follow(mt, &input[i], index, deadline);
      in[i] = input[i].now;
    }
    /* The pace, also when every input has failed or is early. */
    sleep_until(mt, st_frame_media_time(FPS, index + 1));
    ret = mtl_frame_acquire(tx, &out, 0);
    if (ret < 0) continue;
    mix(out, in);
    ret = mtl_frame_submit(tx, out, st_frame_media_time(FPS, index));
    mtl_frame_release(out);
  }
  for (int i = 0; i < INPUTS; i++) {
    if (input[i].now) mtl_frame_release(input[i].now);
    if (input[i].next) mtl_frame_release(input[i].next);
  }
  return ret == -EIO ? ret : 0;
}
