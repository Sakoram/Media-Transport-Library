/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright(c) 2026 Intel Corporation
 */

/**
 * @file mtl_session.h
 *
 * DESIGN SKETCH, not installed and not implemented: the end goal of
 * doc/session_api/session_api.md, reached by step 10 of doc/session_api/evolution.md.
 *
 * One session type for video, compressed video, audio, ancillary data and fast metadata.
 *
 *   TX: get_frame -> fill -> put_frame -> get_result
 *   RX: get_frame -> read -> put_frame
 *
 * Rules, valid for every call:
 *
 * 1. The return value is 0 or a negative errno value.
 * 2. Every wait has a timeout in ns, and 0 means "do not wait".
 * 3. Between get_frame and put_frame the frame is yours. Otherwise it is MTL's.
 * 4. Every TX frame you put has exactly one outcome.
 * 5. Every time is in ns on the clock of MTL, mtl_ptp_read_time(). With PTP that is TAI.
 *    Without PTP it is good inside this host only.
 * 6. No session has a callback.
 * 7. A call works from any thread. Two threads may use one session at the same time.
 * 8. mtl_session_free() is the last call. Put every frame back before it.
 *
 * IPMX sessions have a few more calls: mtl_session_ipmx.h.
 */

#ifndef _MTL_SESSION_H_
#define _MTL_SESSION_H_

#include "st_pipeline_next.h"

#if defined(__cplusplus)
extern "C" {
#endif

typedef struct mtl_session_impl* mtl_session_handle;

/* ---- What to send or receive ----------------------------------------------------- */

enum mtl_session_dir {
  MTL_SESSION_TX = 1,
  MTL_SESSION_RX = 2,
};

enum mtl_session_media {
  MTL_SESSION_VIDEO = 1,  /**< ST 2110-20, config.video */
  MTL_SESSION_COMPRESSED, /**< ST 2110-22, config.video and config.codec */
  MTL_SESSION_AUDIO,      /**< ST 2110-30, config.audio */
  MTL_SESSION_ANC,        /**< ST 2110-40, config.anc */
  MTL_SESSION_FASTMETA,   /**< ST 2110-41, config.anc */
};

/** One network path. A second one is the ST 2022-7 redundant stream. */
struct mtl_session_leg {
  char port[MTL_PORT_MAX_LEN];        /**< as given to mtl_init() */
  uint8_t ip[MTL_IP_ADDR_LEN];        /**< TX: destination. RX: group, or the sender */
  uint8_t source_ip[MTL_IP_ADDR_LEN]; /**< RX: source filter of the group. 0: any */
  uint16_t udp_port;
  uint16_t udp_src_port; /**< TX. 0: as udp_port */
};

struct mtl_session_video {
  uint32_t width;
  uint32_t height; /**< of the whole picture, also if interlaced */
  enum st_fps fps;
  bool interlaced;             /**< a frame is then one field, and fps counts fields */
  enum st_frame_fmt frame_fmt; /**< in your memory */
  enum st20_fmt wire_fmt;      /**< on the network; MTL converts if they differ */
  /* 0 is right for most programs: */
  size_t linesize;           /**< bytes from line to line in memory. 0: no gap */
  enum st21_pacing pacing;   /**< 0: narrow */
  enum st20_packing packing; /**< 0: block packing */
};

struct mtl_session_codec {
  enum st22_codec codec;
  size_t codestream_size; /**< bytes of one compressed frame: TX size, RX maximum */
  enum st22_quality_mode quality;
  uint32_t threads; /**< of the codec plugin. 0: its default */
};

struct mtl_session_audio {
  enum st30_fmt fmt;
  uint16_t channels;
  enum st30_sampling sampling;
  enum st30_ptime ptime;
  uint32_t frame_size; /**< bytes of one frame, whole packets. 0: about 10 ms */
};

struct mtl_session_anc {
  enum st_fps fps; /**< of the video it belongs to, also for RX */
  bool interlaced;
  size_t max_size;         /**< bytes of user data in one frame. 0: a default */
  uint32_t data_item_type; /**< fast metadata only */
  bool k_bit;              /**< fast metadata only */
};

/** TX: you set frame->media_time. Without it MTL chooses the time, as today. */
#define MTL_SESSION_FLAG_MEDIA_TIME (MTL_BIT32(0))
/** TX: each frame gives one result. Without it only the counters of the status grow. */
#define MTL_SESSION_FLAG_RESULTS (MTL_BIT32(1))
/** RX: also give me frames with lost packets. */
#define MTL_SESSION_FLAG_INCOMPLETE (MTL_BIT32(2))
/** TX: you send your own memory with mtl_session_put_ext_frame(). Needs RESULTS. */
#define MTL_SESSION_FLAG_EXT_FRAME (MTL_BIT32(3))
/** TX video: fail the create if the NIC cannot read the frame memory itself. */
#define MTL_SESSION_FLAG_ZERO_COPY (MTL_BIT32(4))
/** Create it stopped; mtl_session_update() starts it. */
#define MTL_SESSION_FLAG_STOPPED (MTL_BIT32(5))
/** RX video: measure the packet timing of the sender. */
#define MTL_SESSION_FLAG_TIMING_PARSER (MTL_BIT32(6))
/** Video: an IPMX session, see mtl_session_ipmx.h. */
#define MTL_SESSION_FLAG_IPMX (MTL_BIT32(7))
/** TX with IPMX and MEDIA_TIME: the source has a clock of its own, as an HDMI input. */
#define MTL_SESSION_FLAG_MEDIACLK_SENDER (MTL_BIT32(8))

struct mtl_session_config {
  size_t size; /**< set by mtl_session_config_init() */
  enum mtl_session_dir dir;
  enum mtl_session_media media;
  const char* name;
  uint32_t flags; /**< MTL_SESSION_FLAG_* */

  struct mtl_session_leg leg[MTL_SESSION_PORT_MAX];
  uint8_t num_leg;
  uint8_t payload_type;
  uint32_t ssrc; /**< TX, 0: MTL chooses it. RX, 0: any */

  struct mtl_session_video video;
  struct mtl_session_codec codec;
  struct mtl_session_audio audio;
  struct mtl_session_anc anc;

  uint32_t frame_count;            /**< 0: a default for the media */
  struct st_ext_frame* ext_frames; /**< frame_count buffers of yours, or NULL */

  uint64_t min_tx_delay_ns; /**< TX with MEDIA_TIME: not before media time + this */
};

/** All zero, and the size. Always start with it. */
static inline void mtl_session_config_init(struct mtl_session_config* config) {
  memset(config, 0, sizeof(*config));
  config->size = sizeof(*config);
}

/* ---- Create and free ------------------------------------------------------------- */

/** On failure *session is NULL and mtl_last_error() tells the reason. */
int mtl_session_create(mtl_handle mt, const struct mtl_session_config* config,
                       mtl_session_handle* session);
/** TX: send what is queued, see st20p_tx_drain(). Then read the results, then free. */
int mtl_session_drain(mtl_session_handle session, uint64_t timeout_ns);
/** -EBUSY while you still hold a frame: put it back, then free again. */
int mtl_session_free(mtl_session_handle session);

/* ---- Frames ---------------------------------------------------------------------- */

struct mtl_frame {
  /* memory */
  void* addr[ST_MAX_PLANES];
  size_t linesize[ST_MAX_PLANES];
  size_t buffer_size;
  size_t data_size; /**< bytes used. TX: starts as buffer_size (ANC: 0) */

  /* time */
  /** TX with MEDIA_TIME: from you. RX: of frame or sample media_index, right if the
   * sender has the same clock. */
  uint64_t media_time;
  uint64_t media_index;   /**< RX: number of the frame, or of its first audio sample */
  uint32_t rtp_timestamp; /**< RX: as received */

  /* RX: what arrived */
  enum st_frame_status status;
  uint32_t pkts_total;
  uint32_t pkts_recv[MTL_SESSION_PORT_MAX];
  uint64_t receive_time; /**< first packet */

  bool second_field;          /**< interlaced. TX: from you, true if the index is odd */
  struct st40_meta* anc_meta; /**< ANC: ST40_MAX_META entries, their data in addr[0] */
  uint32_t anc_meta_num;      /**< entries used */

  void* opaque; /**< yours. TX: comes back in the result. RX: until you put the frame */
  void* priv;   /**< MTL's */
};

/** 0, -ETIMEDOUT, -ENOBUFS, -ECANCELED or -EIO: see st20p_tx_get_frame_timed(). */
int mtl_session_get_frame(mtl_session_handle session, struct mtl_frame** frame,
                          uint64_t timeout_ns);
/**
 * TX: send it. RX: done with it. On an error the frame is still yours: -EINVAL for a
 * wrong frame or field, -ERANGE for a send time over 1 s ahead.
 */
int mtl_session_put_frame(mtl_session_handle session, struct mtl_frame* frame);
/** TX with EXT_FRAME: send the memory of `ext`. It is MTL's until the result. */
int mtl_session_put_ext_frame(mtl_session_handle session, struct mtl_frame* frame,
                              struct st_ext_frame* ext);
/** TX: give it back unused. No outcome. */
int mtl_session_put_frame_abort(mtl_session_handle session, struct mtl_frame* frame);

/** TX with RESULTS: 0, -ETIMEDOUT, -ECANCELED or -EIO. size: sizeof(*result). */
int mtl_session_get_result(mtl_session_handle session, struct st_tx_result* result,
                           size_t size, uint64_t timeout_ns);

/* ---- Waits, state, live changes: as in st_pipeline_next.h, steps 4 and 9 --------- */

int mtl_session_interrupt(mtl_session_handle session, bool on);
int mtl_session_get_event_fd(mtl_session_handle session);
int mtl_session_get_status(mtl_session_handle session, struct st_session_status* status,
                           size_t size);
int mtl_session_get_info(mtl_session_handle session, struct st_session_info* info,
                         size_t size);
int mtl_session_update(mtl_session_handle session,
                       const struct st_session_update* update);

#if defined(__cplusplus)
}
#endif

#endif
