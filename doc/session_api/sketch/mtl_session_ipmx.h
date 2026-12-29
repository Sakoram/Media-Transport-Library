/* SPDX-License-Identifier: BSD-3-Clause
 * Copyright(c) 2026 Intel Corporation
 */

/**
 * @file mtl_session_ipmx.h
 *
 * DESIGN SKETCH, not installed and not implemented.
 *
 * What an IPMX program (VSF TR-10) needs beyond mtl_session.h. The calls work on sessions
 * with MTL_SESSION_FLAG_IPMX and return -ENOTSUP on others. They put one name on the
 * functions of mtl/ipmx/ipmx_api.h (upstream pull request #1953), which also defines the
 * structs. `size` is the sizeof of the struct: MTL fills at most that much and sets
 * fields that it does not know to 0. NULL or a size of 0 is -EINVAL.
 */

#ifndef _MTL_SESSION_IPMX_H_
#define _MTL_SESSION_IPMX_H_

#include "mtl_session.h"

#if defined(__cplusplus)
extern "C" {
#endif

struct ipmx_tx_info;
struct ipmx_rx_sr_info;
struct ipmx_rx_tp_stat;

/** TX: the SDP as text. It says the same as the Sender Reports, and changes with them:
 * read it from time to time and publish it again. IPMX_SDP_MAX bytes are enough. -EBUSY:
 * try again. */
int mtl_session_get_ipmx_sdp(mtl_session_handle session, char* buf, size_t len);

/** TX: what the Sender Reports say about the stream. */
int mtl_session_get_ipmx_info(mtl_session_handle session, struct ipmx_tx_info* info,
                              size_t size);

/** TX: for a session that replaces another one: its last version + 1, before the first
 * submit. MTL raises it when the content changes. */
int mtl_session_set_ipmx_block_version(mtl_session_handle session, uint8_t version);

/** TX: "ptp=..." or "localmac=...", if your program runs PTP itself. NULL: MTL decides.
 */
int mtl_session_set_ipmx_ts_refclk(mtl_session_handle session, const char* ts_refclk);

/** RX: the last Sender Report of one leg, and counters. -EBUSY: none yet. */
int mtl_session_get_ipmx_sr_info(mtl_session_handle session, enum mtl_session_port leg,
                                 struct ipmx_rx_sr_info* info, size_t size);

/** RX with TIMING_PARSER: is the packet timing of the sender good? -EBUSY: not known yet.
 */
int mtl_session_get_ipmx_tp_stat(mtl_session_handle session, enum mtl_session_port leg,
                                 struct ipmx_rx_tp_stat* stat, size_t size);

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

#if defined(__cplusplus)
}
#endif

#endif
