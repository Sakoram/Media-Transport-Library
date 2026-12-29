/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright(c) 2026 Intel Corporation
 */

/* One thread serves many receive sessions of any media with epoll, and stops at once when
 * another thread stops one of them. Needs step 10; the calls come with step 4.
 */

#include <sys/epoll.h>
#include <unistd.h>

#include "mtl_session.h"

void consume(int session, const struct mtl_frame* frame);

/* Take all there is: the descriptor reports news, not a number of frames. */
static int read_session(mtl_session_handle rx, int session) {
  uint64_t news;
  if (read(mtl_session_get_event_fd(rx), &news, sizeof(news)) < 0) return 0;

  struct mtl_frame* frame;
  int ret;
  while ((ret = mtl_session_acquire_frame(rx, &frame, 0)) == 0) {
    consume(session, frame);
    mtl_session_release_frame(rx, frame);
  }
  return ret == -ETIMEDOUT ? 0 : ret; /* -ECANCELED: stop. -EIO: the session is dead */
}

/* Runs until receive_stop() or an error. The caller creates and frees the sessions. */
int receive_loop(const mtl_session_handle* rx, int num) {
  int epoll_fd = epoll_create1(0);
  if (epoll_fd < 0) return -errno;

  int ret = 0;
  for (int i = 0; i < num && ret == 0; i++) {
    struct epoll_event event = {.events = EPOLLIN, .data.u32 = i};
    int fd = mtl_session_get_event_fd(rx[i]);
    if (epoll_ctl(epoll_fd, EPOLL_CTL_ADD, fd, &event) < 0) ret = -errno;
  }

  while (ret == 0) {
    struct epoll_event events[16];
    int ready = epoll_wait(epoll_fd, events, 16, -1);
    if (ready < 0 && errno != EINTR) ret = -errno;
    for (int i = 0; i < ready && ret == 0; i++)
      ret = read_session(rx[events[i].data.u32], events[i].data.u32);
  }
  close(epoll_fd);
  return ret == -ECANCELED ? 0 : ret;
}

/* From any other thread. One session is enough: it wakes the only thread. */
void receive_stop(const mtl_session_handle* rx) {
  mtl_session_stop(rx[0]);
}
