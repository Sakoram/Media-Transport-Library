/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright(c) 2026 Intel Corporation
 */

/* The sync of file_av_anc.c with the API of today: only the parts that differ.
 * The time helpers are plain arithmetic: copy them from mtl_time.h.
 */

#include <mtl/st30_pipeline_api.h>
#include <mtl/st40_pipeline_api.h>
#include <mtl/st_pipeline_api.h>

#include "mtl_time.h"

/* Flags that make the RTP timestamp stand for the media time, different for each type. */
void sync_set_flags(struct st20p_tx_ops* video, struct st30p_tx_ops* audio,
                    struct st40p_tx_ops* anc) {
  video->flags |= ST20P_TX_FLAG_USER_PACING | ST20P_TX_FLAG_RTP_TIMESTAMP_EPOCH;
  audio->flags |= ST30P_TX_FLAG_USER_PACING;
  anc->flags |= ST40P_TX_FLAG_USER_PACING;
}

/* For interlaced video also set second_field of every frame: true if the index is odd. */

/* Call it once, after all sessions exist. The start is at most 0.61 s ahead: MTL ignores
 * the time of a video frame that is more than 1 s ahead, so queue little before it. */
uint64_t sync_start(mtl_handle mt, enum st_fps fps) {
  return st_common_start(fps, mtl_ptp_read_time(mt) + ST_NS_PER_S / 10);
}

/* Stamp every frame before its put: MTL does not clear an old timestamp. A st40p frame
 * gets the same two lines, with the index of its video frame. */
void sync_stamp_video(struct st_frame* frame, uint64_t start, enum st_fps fps,
                      uint64_t index) {
  frame->tfmt = ST10_TIMESTAMP_FMT_TAI;
  frame->timestamp = start + st_frame_media_time(fps, index);
}

void sync_stamp_audio(struct st30_frame* frame, uint64_t start, uint64_t first_sample) {
  frame->tfmt = ST10_TIMESTAMP_FMT_TAI;
  frame->timestamp = start + st_sample_media_time(48000, first_sample);
}

/* What is still missing: a late video frame starts late and runs into the next one, and
 * no callback tells you. ST20P_TX_FLAG_DROP_WHEN_LATE drops it only when it is a whole
 * frame time late. */
