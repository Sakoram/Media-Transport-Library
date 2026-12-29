/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright(c) 2026 Intel Corporation
 */

/**
 * @file mtl_session.h
 *
 * DESIGN SKETCH, not installed and not implemented. See doc/session_api/session_api.md.
 *
 * Two things: a SESSION is one stream in one direction, a FRAME is one piece of it. The
 * calls are the same for video, compressed video, audio, ancillary data and metadata.
 *
 *   send:     acquire(tx) -> fill it -> submit(tx, frame, time) -> release
 *   receive:  acquire(rx) -> read it                            -> release
 *   forward:  acquire(rx)            -> submit(tx, frame, time) -> release
 *
 * 1. Calls return 0 or a negative errno value. mtl_last_error() says it in words.
 * 2. A wait ends after its timeout in ns. 0 does not wait.
 * 3. Every frame you acquire, you release exactly once. In between you may submit it as
 *    often as you like, to any sender of the same format. If a submit fails, nothing
 *    else changes: the frame is still yours, to release.
 * 4. Write into a frame only before you submit it. Read it until you release it.
 * 5. MTL frees its memory and you free yours, after mtl_session_free().
 * 6. Times are ns on the clock of MTL, mtl_ptp_read_time(). With PTP that is TAI.
 * 7. Any thread may call, also two at once. Only mtl_session_free() must be the last call
 *    of its session. MTL never calls your code.
 */

#ifndef _MTL_SESSION_H_
#define _MTL_SESSION_H_

#include <errno.h>
#include <mtl/st30_pipeline_api.h>
#include <mtl/st40_pipeline_api.h>
#include <mtl/st_pipeline_api.h>

#include "mtl_state.h"
#include "mtl_time.h"

#if defined(__cplusplus)
extern "C" {
#endif

/* ---- Start ----------------------------------------------------------------------- */

/**
 * Open the network ports and start MTL. Every part of a process may call it: the first
 * call starts MTL, later ones join. Each needs one mtl_close().
 *
 * @param ports
 *   One or more, with commas between them. NULL: the environment variable MTL_PORTS.
 *   "kernel:lo"                      this computer only, to try things out
 *   "kernel:eth0"                    any network card, but the packet timing is poor
 *   "0000:af:01.0=192.168.85.60/24"  a card that is set up for MTL, and its address;
 *                                    "=dhcp" asks the network for one
 * @return
 *   0. If it fails, mtl_last_error() says what to do and lists the ports of the computer.
 *   Programs that need more settings call mtl_init() instead, as today.
 */
int mtl_open(const char* ports, mtl_handle* mt);
int mtl_close(mtl_handle mt);

/**
 * Let MTL and the network cards use memory of yours: huge pages, a mapped file, shared
 * memory, memory of a GPU that this process can address. Once for each region, not for
 * each frame, because it is slow. Memory from mtl_hp_malloc() needs no call.
 */
int mtl_memory_add(mtl_handle mt, void* addr, size_t size);
/** 0: nobody in MTL or in a card uses it any more, and you may free it. -EBUSY: a session
 * or a card still can. */
int mtl_memory_remove(mtl_handle mt, void* addr);

/* ---- What to send or receive. A field that is 0 has its default ------------------ */

enum mtl_session_dir {
  MTL_SESSION_TX = 1,
  MTL_SESSION_RX = 2,
};

enum mtl_session_media {
  MTL_SESSION_VIDEO = 1,  /**< ST 2110-20. Fill in: video */
  MTL_SESSION_COMPRESSED, /**< ST 2110-22. Fill in: video and codec */
  MTL_SESSION_AUDIO,      /**< ST 2110-30. Fill in: audio */
  MTL_SESSION_ANC,        /**< ST 2110-40. Fill in: anc */
  MTL_SESSION_FASTMETA,   /**< ST 2110-41. Fill in: anc */
};

/** One network path. Two of them carry the same packets (ST 2022-7). */
struct mtl_session_leg {
  char ip[MTL_IP_TEXT_LEN];        /**< TX: destination. RX: group, or the sender.
                                        "": there is no such leg */
  uint16_t udp_port;               /**< 0: 20000 */
  char source_ip[MTL_IP_TEXT_LEN]; /**< RX: only from this sender of the group */
  char port[MTL_PORT_MAX_LEN];     /**< the card. "": the first one for leg 0, the
                                        second one, if there is one, for leg 1 */
};

struct mtl_session_video {
  uint32_t width;
  uint32_t height;             /**< of the whole picture, also if interlaced */
  enum st_fps fps;             /**< interlaced: fields */
  bool interlaced;             /**< a frame is one field */
  enum st_frame_fmt frame_fmt; /**< in memory. 0 is planar 4:2:2, 10 bit */
  enum st20_fmt wire_fmt;      /**< on the network. MTL converts if they differ */
  size_t linesize;             /**< bytes from line to line in memory. 0: no gap */
  enum st21_pacing pacing;
  enum st20_packing packing;
  uint32_t slice_lines; /**< not 0: slices, in steps of so many lines */
};

struct mtl_session_codec {
  enum st22_codec codec;
  size_t codestream_size; /**< bytes of one compressed frame: TX size, RX maximum */
  enum st22_quality_mode quality;
  uint32_t threads;
  bool no_boxes; /**< without the boxes of ST 2110-22. Both sides must agree */
};

struct mtl_session_audio {
  enum st30_fmt fmt; /**< big-endian in memory, as on the network */
  uint16_t channels;
  enum st30_sampling sampling;
  enum st30_ptime ptime;
  uint32_t frame_samples; /**< of each channel, whole packets. 0: about 10 ms */
};

struct mtl_session_anc {
  enum st_fps fps; /**< of the video it belongs to */
  bool interlaced;
  size_t max_size;         /**< bytes of data in one frame */
  uint32_t data_item_type; /**< fast metadata */
  bool k_bit;              /**< fast metadata */
};

/** RX: give me frames with lost packets too: mtl_frame.cause. Not needed with slices. */
#define MTL_SESSION_FLAG_INCOMPLETE (MTL_BIT32(0))
/** RX video: measure the packet timing of the sender: mtl_frame.timing. */
#define MTL_SESSION_FLAG_TIMING_PARSER (MTL_BIT32(1))
/** Video: lost packets are sent again. Both sides must be MTL. Not with IPMX. */
#define MTL_SESSION_FLAG_RETRANSMIT (MTL_BIT32(2))
/** Video: see mtl_session_ipmx.h. */
#define MTL_SESSION_FLAG_IPMX (MTL_BIT32(3))
/** TX video: the source has a clock of its own. MTL sends each frame exactly delay_ns
 * after its media_time and does not move it to a frame start. For IPMX. In plain
 * ST 2110 receivers expect frame starts. */
#define MTL_SESSION_FLAG_SOURCE_CLOCK (MTL_BIT32(4))

/** TX video: frames come without memory. Set addr[] before the submit. */
#define MTL_SESSION_FLAG_OWN_MEMORY (MTL_BIT32(5))

/** For delay_ns: as soon as possible. media_time makes the RTP timestamp only. */
#define MTL_DELAY_ANY UINT64_MAX

struct mtl_session_config {
  size_t size; /**< sizeof(struct mtl_session_config) */
  enum mtl_session_dir dir;
  enum mtl_session_media media;
  const char* name; /**< for the log and the statistics */
  uint32_t flags;

  struct mtl_session_leg leg[MTL_SESSION_PORT_MAX];
  uint8_t payload_type; /**< 0: TX: 96. RX: any */
  uint32_t ssrc;        /**< 0: TX: MTL chooses. RX: any */

  struct mtl_session_video video;
  struct mtl_session_codec codec;
  struct mtl_session_audio audio;
  struct mtl_session_anc anc;

  /** TX: a frame leaves this long after its media_time. 0: a file. A camera: one or two
   * frame times. It does not change the RTP timestamp. */
  uint64_t delay_ns;
  uint32_t frame_count; /**< video: up to 64 */
  /**
   * Video in memory of yours, see mtl_memory_add(): frame_count pointers, for each plane
   * one. NULL: MTL's memory, or OWN_MEMORY. With memory of yours you may change addr[] of
   * a frame while it is yours, and with conversion linesize[] too:
   * - TX: before the first submit, to send that memory. When acquire gives you the frame
   *   again, addr[] is what you set, and you may write into the memory again.
   * - RX: before the release. MTL fills the new memory next, and the old is yours.
   * Never change addr[] after a submit: a sender still reads it.
   */
  void* const* memory;
  /**
   * An eventfd of yours, made with EFD_NONBLOCK. MTL adds 1 when a call may have
   * something new or the state has changed. Many sessions can share one, but only one
   * thread may read it, or it takes the news of the others. You can write to it too, to
   * wake your thread. MTL keeps a duplicate: close yours when you like. 0: none.
   */
  int wake_fd;
};

/**
 * Fill in what an SDP text says about its first stream of config->media: legs, payload
 * type and format. The rest stays. -EINVAL: mtl_last_error() names the line.
 */
int mtl_session_config_from_sdp(struct mtl_session_config* config, const char* sdp);

/* ---- Session --------------------------------------------------------------------- */

/** MTL copies the configuration. On failure *session is NULL. */
int mtl_session_create(mtl_handle mt, const struct mtl_session_config* config,
                       mtl_session_handle* session);

/**
 * TX: wait until all is sent, at most timeout_ns, and drop the rest. Then wait until no
 * other sender reads frames of this session any more. Then free. So free the outputs of a
 * forwarder before its input.
 *
 * @return
 *   0: the session is gone.
 *   -ETIMEDOUT: TX: the same, but frames were dropped.
 *   -EBUSY: you hold a frame, or another sender still reads one after the timeout. The
 *   session is still there, but what it had to send may be dropped.
 *   Memory of yours: write into it again now, free it after mtl_memory_remove().
 */
int mtl_session_free(mtl_session_handle session, uint64_t timeout_ns);

/** Throw away what waits: TX: submitted and not begun. RX: received and not acquired. */
int mtl_session_flush(mtl_session_handle session);

/** Change addresses, UDP ports and the payload type, at once. -ENOTSUP: something else
 * differs too, and nothing was changed: free the session and create a new one. */
int mtl_session_update(mtl_session_handle session,
                       const struct mtl_session_config* config);

/** What MTL chose for you. For SDP, NMOS and logs. */
struct mtl_session_info {
  uint32_t frame_count;
  uint32_t ssrc;
  char src_ip[MTL_SESSION_PORT_MAX][MTL_IP_TEXT_LEN]; /**< of the network port */
  uint16_t udp_src_port[MTL_SESSION_PORT_MAX];
  uint8_t src_mac[MTL_SESSION_PORT_MAX][6];
  uint64_t bits_per_second; /**< of one leg, with headers */
  uint64_t start_offset_ns; /**< TX: from the frame start to the first packet. Not the
                                 TROFF of the SDP */
  uint64_t lead_ns;         /**< TX: submit so long before the first packet */
  bool converts;            /**< the CPU changes the pixel format */
  bool zero_copy;           /**< TX: the card reads the frame itself */
  bool hw_pacing;           /**< TX: the card times the packets */
  int numa_node;            /**< of the card */
  int cpu;                  /**< the core that serves this session */
};
int mtl_session_get_info(mtl_session_handle session, struct mtl_session_info* info,
                         size_t size);

/* ---- Frames ---------------------------------------------------------------------- */

struct mtl_frame {
  /* The content. You may change it before the first submit. */
  void* addr[ST_MAX_PLANES];
  size_t linesize[ST_MAX_PLANES];
  size_t data_size;           /**< bytes used. TX: starts as buffer_size, for ANC as 0 */
  bool second_field;          /**< interlaced */
  struct st40_meta* anc_meta; /**< ANC: ST40_MAX_META entries, their data in addr[0] */
  uint32_t anc_meta_num;

  void* opaque; /**< yours. MTL never changes it */

  /* What MTL tells you. RX: about this frame. TX: how it went after the last submit of
   * this frame. Each result is told once: all 0 if there is no new one. */
  enum mtl_cause cause; /**< NONE: complete, or sent. Else the reason */
  uint64_t media_time;  /**< the moment that the content belongs to */
  uint64_t media_index; /**< number of the frame, or of its first audio sample */
  uint32_t rtp_timestamp;
  uint64_t packet_time; /**< of the first packet. RX: it arrived. TX: it was due */
  int64_t margin_ns;    /**< TX: how long before the last moment you submitted.
                             Negative: too late */
  uint32_t pkts_total;  /**< RX: of a complete frame */
  uint32_t pkts_recv[MTL_SESSION_PORT_MAX];                   /**< RX */
  const struct st20_rx_tp_meta* timing[MTL_SESSION_PORT_MAX]; /**< TIMING_PARSER */

  size_t buffer_size; /**< in MTL's memory of video: whole pages, from a page start */
  uint32_t index;     /**< 0 to frame_count - 1, for tables of yours */
};

/**
 * RX: the next received frame; with slices, when its first lines are there. TX: a frame
 * to fill. The one that ended first comes first, and tells how it went.
 *
 * @return
 *   0. -ETIMEDOUT: nothing in time. -EIO: the session has failed, free it.
 */
int mtl_frame_acquire(mtl_session_handle session, struct mtl_frame** frame,
                      uint64_t timeout_ns);

/**
 * Send a frame, of this or of another session. Does not wait. Frames leave in the order
 * of the submits, so submit them in the order of their times.
 *
 * @param media_time
 *   The moment that the content belongs to. It makes the RTP timestamp, and the frame
 *   leaves delay_ns later. If that moment has passed, the frame is not sent: cause LATE.
 *   With slices it is LATE only a whole frame time later. 0: the next free moment.
 *   When the turn of a frame comes, its time may be at most 1 s ahead, or it is sent at
 *   once, as today.
 * @return
 *   0. -EAGAIN: `tx` has no room: all its frames are in use, or came back and wait for
 *   your acquire. Also if the receiver of this frame would have fewer than two free
 *   frames. It counts as lost with the cause NO_ROOM. The first submit of a frame of `tx`
 *   itself never gets this. -EINVAL: it does not fit `tx`, it is not yours, or MTL does
 *   not know the memory. -ENOTSUP: it is still arriving in slices. -EIO: `tx` has failed.
 */
int mtl_frame_submit(mtl_session_handle tx, struct mtl_frame* frame, uint64_t media_time);

/**
 * You are done with it. MTL uses it again after the last sending. With slices it also
 * says that all lines are there. A thread or a GPU callback that finishes the picture
 * later can call it. Until then the sender waits for the lines, and free returns -EBUSY.
 *
 * @return
 *   0. On TX and for frames without a new addr[] always, if the frame is yours.
 *   -EINVAL: not your frame, or RX: you set addr[] to memory that MTL does not know.
 *   -EBUSY: RX: you set addr[] to memory that a sender still reads, or changed it after a
 *   submit. After an error the frame is still yours: put the old address back.
 */
int mtl_frame_release(struct mtl_frame* frame);

/**
 * TX, slices: submit the frame first, then say how far it is filled: lines 0 to
 * lines - 1. MTL sends them at once. Release says that all lines are there.
 */
int mtl_frame_set_lines(struct mtl_frame* frame, uint32_t lines);

/**
 * RX, slices: wait for lines 0 to lines - 1. cause and the packet counts are final after
 * the last line, and after -ENODATA.
 *
 * @return
 *   0. -ETIMEDOUT: not yet. -ENODATA: the frame ended without them. -EIO: the session
 *   has failed.
 */
int mtl_frame_wait_lines(struct mtl_frame* frame, uint32_t lines, uint64_t timeout_ns);

#if defined(__cplusplus)
}
#endif

#endif
