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
 *   TX: acquire_frame -> fill -> submit_frame  -> get_result (if you want to know)
 *   RX: acquire_frame -> read -> release_frame
 *
 * With slices the same frame is used in parts, before it is complete:
 *
 *   TX: acquire_frame -> fill lines -> submit_lines -> ... -> submit_frame
 *   RX: acquire_frame -> wait_lines -> read lines   -> ... -> release_frame
 *
 * Rules, valid for every call:
 *
 * 1. The return value is 0 or a negative errno value.
 * 2. Every wait has a timeout in ns, and 0 means "do not wait".
 * 3. A frame is yours from acquire until submit or release. Otherwise it is MTL's.
 * 4. Every TX frame you submit has exactly one outcome.
 * 5. Every time is in ns on the clock of MTL, mtl_ptp_read_time(). With PTP that is TAI.
 *    Without PTP it is good inside this host only.
 * 6. No session has a callback.
 * 7. A call works from any thread. Two threads may use one session at the same time.
 * 8. mtl_session_free() is the last call. Submit or release every frame before it.
 * 9. A call that fills a struct takes its size, and sets
 *    fields that this MTL does not know to 0.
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
  uint8_t source_ip[MTL_IP_ADDR_LEN]; /**< RX: for the join of the group; the network
                                         filters, MTL does not. 0: any */
  uint16_t udp_port;
  uint16_t udp_src_port; /**< TX. 0: as udp_port */
  uint8_t dst_mac[6];    /**< TX. 0: MTL finds it (ARP, or from the group) */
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
  uint32_t slice_lines;      /**< RX with SLICES: step of wait_lines. 0: height / 32 */
};

struct mtl_session_codec {
  enum st22_codec codec;
  size_t codestream_size; /**< bytes of one compressed frame: TX size, RX maximum */
  enum st22_quality_mode quality;
  uint32_t threads;             /**< of the codec plugin. 0: its default */
  enum st_plugin_device device; /**< which plugin, if there are several. 0: any */
  bool no_boxes; /**< the stream has no ST 2110-22 boxes. Both sides must agree */
};

struct mtl_session_audio {
  enum st30_fmt fmt; /**< samples are big-endian, as on the network */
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

/** TX: you set frame->media_time. Without it MTL takes the next free frame start. The RTP
 * timestamp is the time of the frame in both cases. */
#define MTL_SESSION_FLAG_MEDIA_TIME (MTL_BIT32(0))
/** TX: each frame gives one result. Without it only the counters of the status grow. */
#define MTL_SESSION_FLAG_RESULTS (MTL_BIT32(1))
/** RX: also give me frames with lost packets. There the memory has older data. */
#define MTL_SESSION_FLAG_INCOMPLETE (MTL_BIT32(2))
/** TX: you send your own memory with mtl_session_submit_ext_frame(). Needs RESULTS. */
#define MTL_SESSION_FLAG_EXT_FRAME (MTL_BIT32(3))
/** TX video: fail the create if the NIC cannot read the frame memory itself. */
#define MTL_SESSION_FLAG_ZERO_COPY (MTL_BIT32(4))
/** Video without conversion and EXT_FRAME: work on lines of a frame before it is
 * complete. */
#define MTL_SESSION_FLAG_SLICES (MTL_BIT32(5))
/** RX video: measure the packet timing of the sender, see mtl_frame.timing. */
#define MTL_SESSION_FLAG_TIMING_PARSER (MTL_BIT32(6))
/** Video: an IPMX session, see mtl_session_ipmx.h. */
#define MTL_SESSION_FLAG_IPMX (MTL_BIT32(7))
/** Video: TX sends packets again that RX reports as lost. Both sides must be MTL. Not
 * with IPMX. */
#define MTL_SESSION_FLAG_RETRANSMIT (MTL_BIT32(9))
/** RX video: a DMA engine copies the packets, if mtl_init() got one. It saves CPU time.
 */
#define MTL_SESSION_FLAG_DMA (MTL_BIT32(10))
/** TX with IPMX and MEDIA_TIME: the source has a clock of its own, as an HDMI input. */
#define MTL_SESSION_FLAG_MEDIACLK_SENDER (MTL_BIT32(8))

/* The structs for a leg and for each media are final with the first full release. Later
 * fields go to the end of this one, so nothing in it moves. */
struct mtl_session_config {
  size_t size; /**< set by mtl_session_config_init() */
  enum mtl_session_dir dir;
  enum mtl_session_media media;
  const char* name;
  uint32_t flags; /**< MTL_SESSION_FLAG_* */

  struct mtl_session_leg leg[MTL_SESSION_PORT_MAX];
  uint8_t num_leg;
  uint8_t payload_type; /**< RX, 0: any */
  uint32_t ssrc;        /**< TX, 0: MTL chooses it. RX, 0: any */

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

/**
 * On failure *session is NULL and mtl_last_error() tells the reason. -EINVAL also for a
 * flag that this MTL does not know, and for a field behind its own struct that is not 0.
 * MTL copies the configuration.
 */
int mtl_session_create(mtl_handle mt, const struct mtl_session_config* config,
                       mtl_session_handle* session);
/** The last call. -EBUSY while you hold a frame: submit or release it, then free again.
 */
int mtl_session_free(mtl_session_handle session);

/**
 * Stop: acquire_frame and wait_lines return -ECANCELED, now and later, until start. TX
 * goes on to send what is queued. RX drops what arrives. To end a TX session: stop,
 * drain, free. Not from a signal handler.
 */
int mtl_session_stop(mtl_session_handle session);
int mtl_session_start(mtl_session_handle session);

/** TX: wait until MTL is done with every frame, see st20p_tx_drain(). */
int mtl_session_drain(mtl_session_handle session, uint64_t timeout_ns);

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
  const struct st20_rx_tp_meta*
      timing[MTL_SESSION_PORT_MAX]; /**< TIMING_PARSER, or NULL */

  bool interlaced;            /**< RX ANC: what the packets say */
  bool second_field;          /**< interlaced. TX: from you, true if the index is odd */
  struct st40_meta* anc_meta; /**< ANC: ST40_MAX_META entries, their data in addr[0] */
  uint32_t anc_meta_num;      /**< entries used */

  void* opaque; /**< yours. TX: comes back in the result. RX: until you release it */
  void* priv;   /**< MTL's */
};

/**
 * TX: an empty frame to fill. RX: the next received frame.
 *
 * @return
 *   - 0: *frame is yours.
 *   - -ETIMEDOUT: nothing in time. Try again.
 *   - -ENOBUFS: TX with RESULTS only. No frame is free, and a result waits to be read.
 *   - -ECANCELED: the session is stopped.
 *   - -EIO: the session failed. Free it.
 */
int mtl_session_acquire_frame(mtl_session_handle session, struct mtl_frame** frame,
                              uint64_t timeout_ns);

/** TX: send it. On an error the frame is still yours. */
int mtl_session_submit_frame(mtl_session_handle session, struct mtl_frame* frame);

/** TX with EXT_FRAME: send the memory of `ext`. It is MTL's until the result. */
int mtl_session_submit_ext_frame(mtl_session_handle session, struct mtl_frame* frame,
                                 struct st_ext_frame* ext);

/**
 * RX: you are done with it, also before its last line. TX: give it back unused, without
 * an outcome. After submit_lines() it is too late for that: it then ends the frame as
 * submit_frame() does, and what is in the memory is sent.
 */
int mtl_session_release_frame(mtl_session_handle session, struct mtl_frame* frame);

/* ---- Slices: video with MTL_SESSION_FLAG_SLICES ---------------------------------- */

/** TX: lines 0 to lines - 1 are ready, MTL may send them, see st20p_tx_put_lines(). End
 * the frame with submit_frame(). */
int mtl_session_submit_lines(mtl_session_handle session, struct mtl_frame* frame,
                             uint32_t lines);

/** RX: wait until lines 0 to lines - 1 are there. -ENODATA: the frame ended without them,
 * see st20p_rx_wait_lines(). */
int mtl_session_wait_lines(mtl_session_handle session, struct mtl_frame* frame,
                           uint32_t lines, uint64_t timeout_ns);

/* ---- Results --------------------------------------------------------------------- */

/** TX with RESULTS: 0, -ETIMEDOUT, -ECANCELED or -EIO. size: sizeof(*result). */
int mtl_session_get_result(mtl_session_handle session, struct st_tx_result* result,
                           size_t size, uint64_t timeout_ns);

/* ---- One thread for many sessions, state, live changes --------------------------- */

/** A descriptor for poll() or epoll, see st20p_tx_get_event_fd(). */
int mtl_session_get_event_fd(mtl_session_handle session);
int mtl_session_get_status(mtl_session_handle session, struct st_session_status* status,
                           size_t size);
int mtl_session_get_info(mtl_session_handle session, struct st_session_info* info,
                         size_t size);

/** New addresses and ports for all legs while the session runs. The network ports, the
 * number of legs, udp_src_port, dst_mac and the format stay: -EINVAL if they differ. A
 * unicast TX waits for ARP. */
int mtl_session_update(mtl_session_handle session, const struct mtl_session_leg* leg,
                       uint8_t num_leg);

#if defined(__cplusplus)
}
#endif

#endif
