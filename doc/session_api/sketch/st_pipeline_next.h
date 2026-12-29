/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright(c) 2026 Intel Corporation
 */

/**
 * @file st_pipeline_next.h
 *
 * DESIGN SKETCH, not installed and not implemented, except the inline time helpers.
 *
 * What steps 3 to 9 of doc/session_api/evolution.md add to today's pipeline API. Every
 * line here is an addition: no existing function, field or default changes. The functions
 * are written out for st20p; st22p, st30p and st40p get the same ones (end of file).
 *
 * All calls return 0 or a negative errno value, as today. All times are in ns on the
 * clock of MTL, mtl_ptp_read_time().
 */

#ifndef _ST_PIPELINE_NEXT_H_
#define _ST_PIPELINE_NEXT_H_

#include <errno.h>
#include <mtl/st30_pipeline_api.h>
#include <mtl/st40_pipeline_api.h>
#include <mtl/st_pipeline_api.h>

#if defined(__cplusplus)
extern "C" {
#endif

/* ---- Step 3: room to grow ------------------------------------------------------- */

/**
 * Flag of every st*p_*_ops: the new last field, `size_t ops_size`, is valid. The library
 * then reads ops_size bytes and takes the rest as 0. Without the flag it reads today's
 * size, so an old binary keeps working.
 */
#define ST_PIPELINE_FLAG_OPS_SIZE (MTL_BIT32(30))

/** The version of the running library, to compare with MTL_VERSION_NUM(). */
uint32_t mtl_version_num(void);

/** Why the last init or create of this thread failed, as text. "" if none did. */
const char* mtl_last_error(void);

/* ---- Step 4: clear answers from a wait ------------------------------------------- */

/**
 * Get a frame, or the reason why there is none. It does not need BLOCK_GET.
 *
 * @param timeout_ns
 *   The longest wait, for this call only. 0: do not wait. UINT64_MAX: no limit.
 * @return
 *   - 0: *frame is yours until you put it.
 *   - -ETIMEDOUT: nothing in time. Try again.
 *   - -ENOBUFS: TX with results only. No frame is free, and a result waits to be read.
 *     Read it in this thread, then get again.
 *   - -ECANCELED: the session is interrupted.
 *   - -EIO: the session failed and does not recover. Free it.
 */
int st20p_tx_get_frame_timed(st20p_tx_handle handle, struct st_frame** frame,
                             uint64_t timeout_ns);
int st20p_rx_get_frame_timed(st20p_rx_handle handle, struct st_frame** frame,
                             uint64_t timeout_ns);

/**
 * on = true: no thread waits in this session any more, now and later, until on = false.
 * get_frame_timed() returns -ECANCELED, also if there is a frame. get_result() does so
 * when no result is left.
 */
int st20p_tx_interrupt(st20p_tx_handle handle, bool on);
int st20p_rx_interrupt(st20p_rx_handle handle, bool on);

/**
 * A descriptor for poll() or epoll. It gets readable when there may be a new frame or
 * result, or an update is done, and it stays readable while the session is interrupted or
 * failed. Read its 8 bytes, which never blocks. Then call with timeout 0 until nothing
 * is left, on TX the results first, and poll again. The session owns it.
 */
int st20p_tx_get_event_fd(st20p_tx_handle handle);
int st20p_rx_get_event_fd(st20p_rx_handle handle);

enum st_session_state {
  ST_SESSION_STATE_RUNNING = 0,
  ST_SESSION_STATE_RECOVERING, /**< a queue or link problem, MTL works on it */
  ST_SESSION_STATE_STOPPED,    /**< every leg is off (step 9) */
  ST_SESSION_STATE_FAILED,     /**< does not come back: free the session */
};

struct st_session_status {
  enum st_session_state state;
  uint32_t frames_free;    /**< MTL has them, empty */
  uint32_t frames_yours;   /**< you got them and did not put them yet */
  uint32_t frames_queued;  /**< TX: put, not sent yet. RX: received, not read yet */
  uint32_t results_unread; /**< TX with results */
  uint64_t updated_time;   /**< first media time with the last update (step 9), 0: none */
  /* TX: outcomes since create, also without results (step 5) */
  uint64_t frames_sent;
  uint64_t frames_late;
  uint64_t frames_flushed;
  uint64_t frames_failed;
};

/** size is sizeof(*status), so the struct can grow. */
int st20p_tx_get_status(st20p_tx_handle handle, struct st_session_status* status,
                        size_t size);
int st20p_rx_get_status(st20p_rx_handle handle, struct st_session_status* status,
                        size_t size);

/* ---- Step 5: one result per frame ------------------------------------------------ */

/** Flag of every st*p_tx_ops: each frame you put gives one result to read. */
#define ST_PIPELINE_TX_FLAG_RESULTS (MTL_BIT32(26))

enum st_tx_outcome {
  ST_TX_SENT = 0, /**< MTL gave every packet to the NIC, on one leg at least */
  ST_TX_LATE,     /**< not sent: its time had passed */
  ST_TX_FLUSHED,  /**< not sent: a drain ran out of time */
  ST_TX_FAILED,   /**< not or not fully sent: link, queue, codec or bad content */
};

struct st_tx_result {
  uint64_t seq; /**< counts your puts. Results can come in another order */
  void* opaque; /**< frame->opaque as you set it, also after put_ext_frame */
  enum st_tx_outcome outcome;
  uint32_t rtp_timestamp;
  uint64_t media_time; /**< the time that the RTP timestamp stands for */
  uint64_t start_time; /**< when the first packet was due on the wire */
  /**
   * How long before the last possible moment MTL found the frame, in ns. Negative: too
   * late by that much. Without MEDIA_TIME a late frame can still be sent. The CPU
   * measures it, not the wire.
   */
  int64_t margin_ns;
};

/**
 * Read one result. MTL uses the frame again only after this call. A result comes when the
 * NIC reads the frame no more, so memory of yours (st20p_tx_put_ext_frame) is free again
 * with any outcome.
 *
 * @param size
 *   sizeof(*result), so the struct can grow.
 * @return
 *   0, or -ETIMEDOUT, -ECANCELED, -EIO as st20p_tx_get_frame_timed(), but only when no
 *   result is left.
 */
int st20p_tx_get_result(st20p_tx_handle handle, struct st_tx_result* result, size_t size,
                        uint64_t timeout_ns);

/* ---- Step 6: one meaning of time ------------------------------------------------- */

/**
 * Flag of every st*p_tx_ops: frame->timestamp is the media time in ns. MTL derives the
 * RTP timestamp and the send time from it. A frame that misses its send time is not
 * sent, and the next one stays on time. Put returns -ERANGE for a send time over 1 s
 * ahead.
 */
#define ST_PIPELINE_TX_FLAG_MEDIA_TIME (MTL_BIT32(27))

/* The new ops field `uint64_t min_tx_delay_ns` goes with it: send no earlier than this
 * long after the media time. 0: content from a file. One or two frame times: a camera.
 * It lies behind ops_size, so it needs ST_PIPELINE_FLAG_OPS_SIZE too. */

#define ST_NS_PER_S UINT64_C(1000000000)

/** The exact frame rate, num / den frames (interlaced: fields) per second. */
static inline void st_fps_rational(enum st_fps fps, uint32_t* num, uint32_t* den) {
  /* in the order of enum st_fps */
  static const uint16_t rate[ST_FPS_MAX] = {60,  50, 30, 25, 120, 120,
                                            100, 60, 30, 24, 24};
  bool ntsc = fps == ST_FPS_P59_94 || fps == ST_FPS_P29_97 || fps == ST_FPS_P119_88 ||
              fps == ST_FPS_P23_98;
  *num = rate[fps] * (ntsc ? 1000u : 1u);
  *den = ntsc ? 1001u : 1u;
}

/** Media time of frame `index`, counted from the TAI epoch: floor(index / fps). */
static inline uint64_t st_frame_media_time(enum st_fps fps, uint64_t index) {
  uint32_t num, den;
  st_fps_rational(fps, &num, &den);
  /* split, as index * den * 10^9 does not fit 64 bits */
  return index / num * den * ST_NS_PER_S + index % num * den * ST_NS_PER_S / num;
}

/**
 * The first frame whose media time is not before `time`. Use it to plan. It is not for a
 * time made from an RTP timestamp, which is rounded: a received frame has its index
 * already.
 */
static inline uint64_t st_frame_index_at(enum st_fps fps, uint64_t time) {
  uint32_t num, den;
  st_fps_rational(fps, &num, &den);
  uint64_t period = den * ST_NS_PER_S; /* of num frames */
  uint64_t index = time / period * num + time % period * num / period;
  return st_frame_media_time(fps, index) < time ? index + 1 : index;
}

/** Media time of audio sample `index`, counted from the TAI epoch. */
static inline uint64_t st_sample_media_time(uint32_t sample_rate, uint64_t index) {
  return index / sample_rate * ST_NS_PER_S +
         index % sample_rate * ST_NS_PER_S / sample_rate;
}

/**
 * The first moment not before `time` at which a frame and a 48 or 96 kHz audio sample
 * start together: the common start of the streams of one programme. If fps counts
 * fields, a first field starts there.
 */
static inline uint64_t st_common_start(enum st_fps fps, uint64_t time) {
  uint32_t num, den;
  st_fps_rational(fps, &num, &den);
  uint64_t step = den == 1001 ? 500500000 : (num % 25 == 0 ? 200000000 : 500000000);
  return (time + step - 1) / step * step;
}

/* ---- Step 7: no holes ------------------------------------------------------------ */

/* Mostly existing st20p functions and fields that the others lack: evolution.md, step 7.
 * New are the two that replace a reason to use the session API or to write a loop. */

/** Slices: lines 0 to lines - 1 of a frame are ready to send. The last call puts it. */
int st20p_tx_put_lines(st20p_tx_handle handle, struct st_frame* frame, uint32_t lines);

/**
 * Audio in any amount; MTL cuts it into frames. media_time is that of the first sample.
 * *taken: the bytes that MTL took, fewer than `bytes` after a timeout.
 */
int st30p_tx_write(st30p_tx_handle handle, const void* samples, size_t bytes,
                   uint64_t media_time, uint64_t timeout_ns, size_t* taken);

/* ---- Step 8: memory and frameworks ----------------------------------------------- */

/**
 * mtl_init() on the first call of the process; later calls take the running instance if
 * their ports are part of it. Each call needs one mtl_uninit(), and the last one stops
 * MTL.
 */
mtl_handle mtl_init_shared(struct mtl_init_params* p);

/* No new function for memory: mtl_dma_map() once, then st_ext_frame.iova may stay 0. MTL
 * finds it, and mtl_dma_unmap() returns -EBUSY while a frame uses the memory. The RX ops
 * get a callback that returns a buffer of query_ext_frame which MTL did not use. */

/* ---- Step 9: live control -------------------------------------------------------- */

/**
 * Send what is queued. 0: all sent. -ETIMEDOUT: the time was over, or the session is
 * stopped, and MTL flushed what it had not begun to send. For the frame on the wire the
 * call takes one frame time more, or the time to stop a queue that hangs. -EIO: the
 * session failed. MTL is then done with every frame: read the results, then free. An
 * interrupt does not end it.
 */
int st20p_tx_drain(st20p_tx_handle handle, uint64_t timeout_ns);

struct st_session_update {
  size_t size;          /**< sizeof(struct st_session_update) */
  uint32_t leg_enabled; /**< bit i: leg i sends or receives. 0: the session is stopped */
  uint8_t ip[MTL_SESSION_PORT_MAX][MTL_IP_ADDR_LEN];
  uint8_t source_ip[MTL_SESSION_PORT_MAX][MTL_IP_ADDR_LEN]; /**< RX: source filter */
  uint16_t udp_port[MTL_SESSION_PORT_MAX];
  uint64_t when; /**< from the first frame with this media time or later. 0: now */
};

/** Flag of every st*p_*_ops: create the session stopped. An update starts it. */
#define ST_PIPELINE_FLAG_STOPPED (MTL_BIT32(29))

/**
 * All legs at one frame boundary, or none. If no frame comes, it takes effect when the
 * clock passes `when` (TX: + min_tx_delay_ns), and never before the end of a frame that
 * is queued or arriving. It replaces an update that still waits. Every field counts: take
 * st_session_info.active, change it, pass it on.
 */
int st20p_tx_update(st20p_tx_handle handle, const struct st_session_update* update);
int st20p_rx_update(st20p_rx_handle handle, const struct st_session_update* update);

/** What is in use, and what MTL chose for you. For SDP, NMOS and logs. */
struct st_session_info {
  struct st_session_update active;
  uint32_t ssrc;
  uint8_t src_ip[MTL_SESSION_PORT_MAX][MTL_IP_ADDR_LEN]; /**< TX: of the NIC port */
  uint16_t udp_src_port[MTL_SESSION_PORT_MAX];
  uint64_t bits_per_second;  /**< of one leg, with headers */
  uint64_t start_offset_ns;  /**< TX: from the media time to the first packet */
  uint64_t handover_lead_ns; /**< TX: put a frame this long before its first packet */
  bool zero_copy;            /**< TX: the NIC reads the frame memory itself */
  bool hw_pacing;            /**< TX: the NIC times the packets */
};
int st20p_tx_get_info(st20p_tx_handle handle, struct st_session_info* info, size_t size);
int st20p_rx_get_info(st20p_rx_handle handle, struct st_session_info* info, size_t size);

/* ---- IPMX: evolution.md, chapter "IPMX beside the steps" ------------------------- */

/**
 * TX, with MEDIA_TIME and the IPMX flag: the source has a clock of its own, as an HDMI
 * input has. frame->timestamp is the moment the source began the frame, read on MTL's
 * clock. MTL does not move it to a frame start. The RTP timestamp counts the frames of
 * the source, and the Sender Report of each frame ties it to the time.
 */
#define ST_PIPELINE_TX_FLAG_MEDIACLK_SENDER (MTL_BIT32(28))

/**
 * RX: the time of an RTP timestamp on the clock of the sender. sr_time (ns) and sr_rtp
 * are from a recent Sender Report. Streams of one sender align on it, without PTP.
 * rate: 90000, or the audio sample rate.
 */
static inline uint64_t st_sender_media_time(uint64_t sr_time, uint32_t sr_rtp,
                                            uint32_t rtp, uint32_t rate) {
  int64_t ticks = (int32_t)(rtp - sr_rtp); /* the report may be older or newer */
  return sr_time + (uint64_t)(ticks * INT64_C(1000000000) / (int64_t)rate);
}

/* ---- The same for the other pipelines -------------------------------------------- */

#define ST_PIPELINE_NEXT(p, frame_type)                                              \
  int p##_tx_get_frame_timed(p##_tx_handle, frame_type**, uint64_t timeout_ns);      \
  int p##_rx_get_frame_timed(p##_rx_handle, frame_type**, uint64_t timeout_ns);      \
  int p##_tx_interrupt(p##_tx_handle, bool on);                                      \
  int p##_rx_interrupt(p##_rx_handle, bool on);                                      \
  int p##_tx_get_event_fd(p##_tx_handle);                                            \
  int p##_rx_get_event_fd(p##_rx_handle);                                            \
  int p##_tx_get_status(p##_tx_handle, struct st_session_status*, size_t size);      \
  int p##_rx_get_status(p##_rx_handle, struct st_session_status*, size_t size);      \
  int p##_tx_get_result(p##_tx_handle, struct st_tx_result*, size_t size, uint64_t); \
  int p##_tx_drain(p##_tx_handle, uint64_t timeout_ns);                              \
  int p##_tx_update(p##_tx_handle, const struct st_session_update*);                 \
  int p##_rx_update(p##_rx_handle, const struct st_session_update*);                 \
  int p##_tx_get_info(p##_tx_handle, struct st_session_info*, size_t size);          \
  int p##_rx_get_info(p##_rx_handle, struct st_session_info*, size_t size)

ST_PIPELINE_NEXT(st22p, struct st_frame);
ST_PIPELINE_NEXT(st30p, struct st30_frame);
ST_PIPELINE_NEXT(st40p, struct st40_frame_info);

#if defined(__cplusplus)
}
#endif

#endif
