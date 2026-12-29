/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright(c) 2026 Intel Corporation
 */

/* Play a file: video, audio and captions in sync, from one thread. All three count from
 * one common start, and the captions carry the media time of their video frame.
 * Needs step 10; the times come with step 6.
 */

#include "mtl_session.h"

#define FPS ST_FPS_P59_94
#define AUDIO_RATE 48000
#define AUDIO_SAMPLES 480 /* one audio frame, 10 ms: config.audio.frame_size 0 */

void read_video(void* addr, size_t linesize, uint64_t index);
void read_audio(void* addr, size_t bytes, uint64_t first_sample);
size_t read_captions(void* addr, size_t max, uint64_t index); /* 0: none here */

enum { VIDEO, AUDIO, ANC, STREAMS };

/* index: of the video frame, for audio of the first sample */
static int send_frame(mtl_session_handle tx, int stream, uint64_t index, uint64_t time) {
  struct mtl_frame* frame;
  int ret = mtl_session_acquire_frame(tx, &frame, ST_NS_PER_S);
  if (ret < 0) return ret;
  frame->media_time = time;
  if (stream == VIDEO) {
    read_video(frame->addr[0], frame->linesize[0], index);
  } else if (stream == AUDIO) {
    read_audio(frame->addr[0], frame->buffer_size, index);
    frame->data_size = frame->buffer_size;
  } else {
    size_t size = read_captions(frame->addr[0], frame->buffer_size, index);
    frame->anc_meta[0] = (struct st40_meta){
        .line_number = 9, .did = 0x61, .sdid = 0x01, .udw_size = size}; /* CEA-708 */
    frame->anc_meta_num = size ? 1 : 0; /* 0: the empty packet that ST 2110-40 wants */
    frame->data_size = size;
  }
  ret = mtl_session_submit_frame(tx, frame);
  if (ret < 0) mtl_session_release_frame(tx, frame); /* still ours */
  return ret;
}

/* The configs have MTL_SESSION_FLAG_MEDIA_TIME, and frame_count 4, 8 and 4: about 70 ms
 * for each stream, so that a wait for one does not starve another. */
int play_file(mtl_handle mt, const struct mtl_session_config config[STREAMS],
              uint64_t frames) {
  mtl_session_handle tx[STREAMS] = {NULL};
  int ret = 0;
  for (int i = 0; i < STREAMS && ret == 0; i++)
    ret = mtl_session_create(mt, &config[i], &tx[i]);

  /* After the creates, which take time; 100 ms to read the first frames. */
  uint64_t start = st_common_start(FPS, mtl_ptp_read_time(mt) + ST_NS_PER_S / 10);
  uint64_t sample = 0;
  for (uint64_t index = 0; index < frames && ret == 0; index++) {
    /* From the index, never by adding a rounded frame time: that drifts. */
    uint64_t time = start + st_frame_media_time(FPS, index);
    ret = send_frame(tx[VIDEO], VIDEO, index, time);
    if (ret == 0) ret = send_frame(tx[ANC], ANC, index, time);

    /* 800.8 samples per frame: send the audio that starts before the next frame. */
    uint64_t next = st_frame_media_time(FPS, index + 1);
    while (ret == 0 && st_sample_media_time(AUDIO_RATE, sample) < next) {
      time = start + st_sample_media_time(AUDIO_RATE, sample);
      ret = send_frame(tx[AUDIO], AUDIO, sample, time);
      sample += AUDIO_SAMPLES;
    }
  }

  for (int i = 0; i < STREAMS; i++) {
    if (!tx[i]) continue;
    mtl_session_drain(tx[i], ST_NS_PER_S);
    mtl_session_free(tx[i]);
  }
  return ret;
}
