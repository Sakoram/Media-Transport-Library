/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright(c) 2026 Intel Corporation
 */

/* One thread serves many receive sessions of any media. They share one eventfd of the
 * program, which can wake the thread for its own reasons too, here to stop.
 */

#include <poll.h>
#include <sys/eventfd.h>
#include <unistd.h>

#include "mtl_session.h"

void consume(int session, const struct mtl_frame* frame);

/* wake_fd: from eventfd(0, EFD_NONBLOCK), and in the config of all the sessions */
int receive_loop(const mtl_session_handle* rx, int num, int wake_fd,
                 const volatile bool* stop) {
  while (!*stop) {
    struct pollfd fd = {.fd = wake_fd, .events = POLLIN};
    if (poll(&fd, 1, -1) < 0) continue; /* a signal */
    eventfd_t news;
    eventfd_read(wake_fd, &news); /* before we look, or a late frame would not wake us */

    for (int i = 0; i < num; i++) {
      struct mtl_frame* frame;
      int ret;
      while ((ret = mtl_frame_acquire(rx[i], &frame, 0)) == 0) {
        consume(i, frame);
        mtl_frame_release(frame);
      }
      if (ret != -ETIMEDOUT) return ret;
    }
  }
  return 0;
}

/* From any other thread: *stop = true, and then this. */
void receive_wake(int wake_fd) {
  eventfd_write(wake_fd, 1);
}
