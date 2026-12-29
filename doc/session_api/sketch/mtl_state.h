/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright(c) 2026 Intel Corporation
 */

/**
 * @file mtl_state.h
 *
 * DESIGN SKETCH, not installed and not implemented. What a program can know about MTL.
 *
 *   How is it?                mtl_health()              one state and one sentence
 *   What shall I do now?      mtl_session_get_status()  fields to decide on
 *   Tell me everything        mtl_get_values()          a list of named numbers
 *   What happened, and when?  mtl_get_event()           the last 256 changes of a state
 *   Why did this call fail?   mtl_last_error()          one sentence
 *   What about this frame?    mtl_frame.cause
 *
 * 1. Every loss has one cause of enum mtl_cause. Frames, packets, states, events and
 *    numbers all use this one list.
 * 2. Losses add up, see struct mtl_session_status and struct mtl_leg_status.
 * 3. A counter starts at 0 with its object and never goes back. There is no reset: keep
 *    the old value and subtract. So any number of readers can look.
 * 4. Any thread may call, and no call here delays a packet.
 */

#ifndef _MTL_STATE_H_
#define _MTL_STATE_H_

#include <mtl/mtl_api.h>

#if defined(__cplusplus)
extern "C" {
#endif

typedef struct mtl_session_impl* mtl_session_handle;

/** Length of an IP address as text, with the 0 at its end. */
#define MTL_IP_TEXT_LEN (46)

/* ---- Why ------------------------------------------------------------------------- */

/** The one list of reasons. New ones are added behind the last. */
enum mtl_cause {
  MTL_CAUSE_NONE = 0, /**< all is well */

  /* your program */
  MTL_CAUSE_LATE,      /**< TX: submitted after the last possible moment */
  MTL_CAUSE_SAME_TIME, /**< TX: another frame already has this moment */
  MTL_CAUSE_FLUSHED,   /**< a flush or the free threw it away */
  MTL_CAUSE_CONTENT,   /**< TX: cannot be sent as it is filled */
  MTL_CAUSE_NO_BUFFER, /**< RX: you held all frames */
  MTL_CAUSE_NO_FRAMES, /**< TX: you submit nothing */
  MTL_CAUSE_NO_ROOM,   /**< TX: submitted, but the sender had no room: it is stuck, or you
                            submit more than it can send */

  /* the settings do not fit the sender */
  MTL_CAUSE_PAYLOAD_TYPE, /**< RX packet: another payload type than configured */
  MTL_CAUSE_SSRC,         /**< RX packet: another SSRC than configured */
  MTL_CAUSE_FORMAT,       /**< RX packet: does not fit the configured format */

  /* the network, or the other side */
  MTL_CAUSE_NO_PACKETS,  /**< RX: nothing arrived */
  MTL_CAUSE_PACKET_LOSS, /**< RX: packets are missing on all legs */
  MTL_CAUSE_TOO_OLD,     /**< RX packet: its frame had already ended */
  MTL_CAUSE_NO_ARP,      /**< TX: the receiver does not answer ARP */

  /* this computer */
  MTL_CAUSE_LINK_DOWN,  /**< no link: cable, switch or driver */
  MTL_CAUSE_NIC_FULL,   /**< RX: the card dropped packets, a core is too slow */
  MTL_CAUSE_QUEUE,      /**< TX: the queue of the card hung and was replaced */
  MTL_CAUSE_FILTER,     /**< RX: the card lost the filter of this session */
  MTL_CAUSE_CODEC,      /**< the codec or the converter refused the frame */
  MTL_CAUSE_CORE_BUSY,  /**< a core of MTL has more work than time */
  MTL_CAUSE_CLOCK,      /**< the clock is not synchronized */
  MTL_CAUSE_CLOCK_JUMP, /**< the clock jumped */
  MTL_CAUSE_NO_MEMORY,  /**< MTL ran out of memory */
  MTL_CAUSE_FALLBACK,   /**< works, but slower or less exact than you asked for */

  MTL_CAUSE_SLOTS = 32, /**< length of the arrays below, also in later versions */
};

struct mtl_cause_text {
  const char* name;    /**< "no_buffer". Never changes: for metrics and tests */
  const char* where;   /**< where to look: "program", "settings", "network", "computer" */
  const char* meaning; /**< one sentence */
  const char* action;  /**< what to do, one sentence */
};
/** Never NULL. A cause of a newer MTL gives "unknown". */
const struct mtl_cause_text* mtl_cause_text(enum mtl_cause cause);

/**
 * Why the last MTL call of this thread failed, in one sentence: the field, its value, and
 * what is right. -ETIMEDOUT is an answer and no failure. Read it before the next call.
 */
const char* mtl_last_error(void);

/* ---- How is it ------------------------------------------------------------------- */

/** A larger number is worse. A receiver is DOWN until its first frame. A sender that gets
 * no frames from you is OK, with the cause NO_FRAMES. */
enum mtl_state {
  MTL_STATE_OK = 0,
  MTL_STATE_DEGRADED, /**< works, but: a loss in the last 10 s, one leg of two down,
                           PTP is switched on and not ready */
  MTL_STATE_DOWN,     /**< nothing gets through. Goes on by itself when the cause ends */
  MTL_STATE_FAILED,   /**< does not come back. Free it and create a new one */
};

/**
 * The state, and why, in one sentence for a person.
 *
 * @param session  NULL: everything, the worst of clock, ports, cores and sessions.
 * @param text     May be NULL. Always ends with 0.
 */
enum mtl_state mtl_health(mtl_handle mt, mtl_session_handle session, char* text,
                          size_t size);

/* ---- One session ----------------------------------------------------------------- */

struct mtl_leg_status {
  enum mtl_state state;
  enum mtl_cause cause;
  bool link_up;
  uint64_t last_packet_time; /**< 0: none yet */
  uint64_t bytes;
  /** TX: taken by the card. RX: used for a frame.
   * RX: arrived on this leg = pkts_ok + pkts_duplicate + all pkts_dropped[] */
  uint64_t pkts_ok;
  uint64_t pkts_duplicate;                /**< RX: the other leg was first */
  uint64_t pkts_missing;                  /**< RX: did not arrive on this leg */
  uint64_t pkts_dropped[MTL_CAUSE_SLOTS]; /**< by enum mtl_cause */
};

/**
 * What a program decides on.
 *
 *   frames_total = frames_ok + frames_damaged + all frames_lost[] + frames_under_way
 *   frame_count  = frames_free + frames_ready + frames_yours + frames_sending
 */
struct mtl_session_status {
  enum mtl_state state;
  enum mtl_cause cause; /**< of the state */
  uint64_t since;       /**< of the state */

  /* where the frames of this session are now */
  uint32_t frames_free;    /**< with MTL: empty, or just being filled by it */
  uint32_t frames_ready;   /**< RX: received, and not acquired yet */
  uint32_t frames_yours;   /**< acquired, and not released yet */
  uint32_t frames_sending; /**< used for a sending, and not held by you */
  uint64_t yours_since;    /**< the time you acquired the oldest of yours. 0: none */

  /* what became of them. TX: each submit counts, also of frames of another session, and
   * those that got -EAGAIN */
  uint64_t frames_total; /**< TX: submitted. RX: a packet arrived, and the gaps between */
  uint64_t frames_ok;    /**< TX: sent. RX: complete, and you acquired them */
  uint64_t frames_damaged; /**< RX with INCOMPLETE or slices: you acquired them */
  uint64_t frames_lost[MTL_CAUSE_SLOTS]; /**< by enum mtl_cause */
  uint64_t frames_under_way; /**< TX: queued or being sent. RX: arriving, or ready */
  uint64_t frames_skipped;   /**< TX: frame times without a frame from you. Not a part of
                                  the sum */

  enum mtl_cause last_loss; /**< the cause of the newest lost or damaged frame */
  uint64_t last_loss_time;

  uint32_t num_leg;
  struct mtl_leg_status leg[MTL_SESSION_PORT_MAX];
};
/** size: sizeof(*status), so the struct can grow at its end. The same for all below. */
int mtl_session_get_status(mtl_session_handle session, struct mtl_session_status* status,
                           size_t size);

/* ---- The clock and the ports ------------------------------------------------------ */

enum mtl_clock_source {
  MTL_CLOCK_SYSTEM = 1, /**< the system clock: good inside this computer only */
  MTL_CLOCK_PTP,        /**< MTL's PTP client */
  MTL_CLOCK_USER,       /**< your function in mtl_init(). MTL cannot judge it */
};

struct mtl_port_state {
  char name[MTL_PORT_MAX_LEN];
  enum mtl_state state;
  enum mtl_cause cause;
  uint64_t since;
  bool link_up;
};

struct mtl_status {
  enum mtl_state state; /**< the worst of all */
  enum mtl_cause cause;
  uint64_t since;

  enum mtl_clock_source clock;
  bool clock_ready;        /**< PTP: locked, and the master is still there */
  int64_t clock_offset_ns; /**< PTP: the last measured one */
  uint64_t clock_jumps;    /**< take a new common start when it grows */

  uint32_t num_session;
  uint32_t num_port;
  struct mtl_port_state port[MTL_PORT_MAX];
};
int mtl_get_status(mtl_handle mt, struct mtl_status* status, size_t size);

/* ---- Everything, by name ---------------------------------------------------------- */

enum mtl_value_kind {
  MTL_VALUE_COUNTER = 1, /**< only grows */
  MTL_VALUE_GAUGE,       /**< the value now */
  MTL_VALUE_PEAK, /**< the worst of the last 10 to 20 s, the same for all readers */
};

struct mtl_value {
  const char* name; /**< "session_frames_lost", "port_rx_nic_full", "core_busy_percent" */
  const char* help; /**< one sentence, with the unit */
  enum mtl_value_kind kind;
  enum mtl_cause cause; /**< of a counter that is split by cause, else NONE */
  int32_t leg;          /**< -1: not of a leg */
  char object[64];      /**< name of the session, port or core */
  int64_t value;
};

/**
 * All numbers, those with the same name behind each other. Names stay, new ones come.
 *
 * @param session  NULL: of everything. Else of this session and its legs only.
 * @param size     sizeof(struct mtl_value)
 * @return         How many there are; the first `max` of them are in values[]. Or < 0.
 */
int mtl_get_values(mtl_handle mt, mtl_session_handle session, struct mtl_value* values,
                   uint32_t max, size_t size);

/* ---- What happened ---------------------------------------------------------------- */

/** A state changed. MTL writes the same sentence to its log. */
struct mtl_event {
  uint64_t number; /**< counts from 1. A gap: you were too slow, and lost some */
  uint64_t time;
  enum mtl_state before, state;
  enum mtl_cause cause;
  char object[64];
  char text[192];
};

/**
 * The first event with number >= *next. *next is then the one behind it: start with 0.
 * Reading takes nothing away, so everybody sees all. -ENODATA: nothing new.
 */
int mtl_get_event(mtl_handle mt, uint64_t* next, struct mtl_event* event, size_t size);

#if defined(__cplusplus)
}
#endif

#endif
