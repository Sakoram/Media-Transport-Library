/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright(c) 2026 Intel Corporation
 */

/* Move both legs of a running TX session to new addresses at one frame, while another
 * thread goes on sending; then stop it. Needs step 10; the calls come with step 9.
 */

#include <stdio.h>

#include "mtl_session.h"

/* 0: the new addresses are in use. -ETIMEDOUT: not yet. Other errors: nothing changed. */
int switch_live(mtl_handle mt, mtl_session_handle tx, enum st_fps fps) {
  /* The first frame that starts 100 ms from now or later. */
  uint64_t index = st_frame_index_at(fps, mtl_ptp_read_time(mt) + ST_NS_PER_S / 10);
  struct st_session_update update = {
      .size = sizeof(update),
      .leg_enabled = 0x3, /* both; every field counts, also those that do not change */
      .ip = {{239, 1, 1, 9}, {239, 2, 1, 9}},
      .udp_port = {20000, 20000},
      .when = st_frame_media_time(fps, index),
  };
  int ret = mtl_session_update(tx, &update);
  if (ret < 0) return ret;

  for (int i = 0; i < 100; i++) {
    struct st_session_status status;
    ret = mtl_session_get_status(tx, &status, sizeof(status));
    if (ret < 0) return ret;
    if (status.updated_time >= update.when) return 0;
    mtl_sleep_us(10000);
  }
  return -ETIMEDOUT; /* another thread replaced this update with a later one */
}

/* Call it when the sending thread has ended. */
int stop_session(mtl_session_handle tx) {
  int ret = mtl_session_drain(tx, ST_NS_PER_S);
  if (ret == -ETIMEDOUT) printf("some frames were not sent\n");
  return mtl_session_free(tx); /* -EBUSY: a frame is not put back. Put it, free again */
}
