# From the Pipeline API to mtl_session.h

This guide is for a program that uses `st20p`, `st22p`, `st30p` or `st40p` and moves to [mtl_session.h](sketch/mtl_session.h). [One Session API for ST 2110](session_api.md) explains the new API, and this guide does not repeat it.
The second reader is a maintainer. The old headers leave only when no row here says **open**: each such row needs a decision, and the text behind it is a proposal. As in the other documents, the present tense describes the goal, and "today" means the pipelines in this tree.

## 1. What to expect

The loop stays: get a frame, fill or read it, give it back. Create changes most, because one configuration replaces eight ops structs. Callbacks go away, and the code in them moves to your own thread.
Move one session at a time. Old and new sessions work side by side in one process, on the same `mtl_handle`. Start with a receiver, because a mistake there disturbs nobody else. Then move the senders, and those that must stay in sync together. Read [chapter 6](#6-what-behaves-differently-without-an-error) before you start, and [chapter 5](#5-flags-and-callbacks) for every flag you set.

## 2. The same loop, before and after

Sending:

```c
/* today, with BLOCK_GET */
while (!stop) {
  struct st_frame* frame = st20p_tx_get_frame(tx);
  if (!frame) continue;
  draw(frame->addr[0], frame->linesize[0]);
  st20p_tx_put_frame(tx, frame);
}
/* new */
struct mtl_frame* frame;
while (mtl_session_acquire_frame(tx, &frame, UINT64_MAX) == 0) { /* ends after stop */
  draw(frame->addr[0], frame->linesize[0]);
  if (mtl_session_submit_frame(tx, frame) < 0) mtl_session_release_frame(tx, frame);
}
```

Receiving:

```c
/* today */
while (!stop) {
  struct st_frame* frame = st20p_rx_get_frame(rx);
  if (!frame) continue;
  show(frame->addr[0], frame->linesize[0]);
  st20p_rx_put_frame(rx, frame);
}
/* new */
while (true) {
  int ret = mtl_session_acquire_frame(rx, &frame, 100000000); /* ns */
  if (ret == -ETIMEDOUT) continue; /* no signal */
  if (ret < 0) break;              /* stopped or failed */
  show(frame->addr[0], frame->linesize[0]);
  mtl_session_release_frame(rx, frame);
}
```

## 3. Calls

`st*p` stands for the four pipelines, and `*` alone for `tx` or `rx`.

| Today | New |
|---|---|
| `st*p_*_create()`, NULL on failure | `mtl_session_create()`, a negative errno value; the text is in `mtl_last_error()` |
| `st*p_*_free()` | `mtl_session_free()`; on TX call `mtl_session_drain()` before it |
| `st*p_*_get_frame()`, `st*p_*_set_block_timeout()` | `mtl_session_acquire_frame()`; the timeout is its last argument |
| `st*p_*_wake_block()` | `mtl_session_stop()`; it lasts until `mtl_session_start()` |
| `st*p_tx_put_frame()` | `mtl_session_submit_frame()` |
| `st20p_tx_put_ext_frame()`, `st22p_tx_put_ext_frame()` | `mtl_session_submit_ext_frame()` |
| `st*p_rx_put_frame()`, `st*p_*_put_frame_abort()` | `mtl_session_release_frame()` |
| `st20p_tx_notify_ext_frame_free()` | `mtl_session_get_result()`: after it your buffer is free |
| `st*p_tx_update_destination()`, `st*p_rx_update_source()` | `mtl_session_update()` |
| `st*p_*_frame_size()`, `st40p_*_max_udw_buff_size()`, `st*p_*_get_fb_addr()`, `st40p_*_get_udw_buff_addr()` | `buffer_size` and `addr[]` of the frame you hold |
| `st_frame_is_late()`, `st30_frame_is_late()`, `st40_frame_is_late()` | compare with `mtl_ptp_read_time()`; for a sent frame read the margin in the result |
| `st_txp_para_*()`, `st_rxp_para_*()` | not needed: write the fields of `config.leg[]` |

These functions have no counterpart:

| Today | State |
|---|---|
| `*_get_session_stats()`, `*_reset_session_stats()` of `st20p`, `st30p`, `st40p` | frames: `mtl_session_get_status()`, without a reset; packets of each leg are there too |
| `st20p_rx_timing_parser_critical()` | not needed, because `frame->timing[i]->compliant` has the verdict. The call only gives its limits |
| `st20p_rx_pcapng_dump()`, `st22p_rx_pcapng_dump()` | open: stays in the session-level API; add a call when a user asks |
| `st20p_rx_get_queue_meta()`, `st22p_rx_get_queue_meta()`, `st40p_rx_get_queue_meta()` | open: see `DATA_PATH_ONLY` in chapter 5 |
| `st20p_tx_get_sch_idx()`, `st20p_rx_get_sch_idx()` | open: a field in `struct st_session_info` |
| `st20p_tx_get_pacing_params()` | open: drop. `mtl_session_get_info()` says when the first packet leaves; the other values are for tests |
| `st30p_tx_write()` of step 8 | open: a call of `mtl_session.h`, or a helper on top of it |
| `st20p_tx_convert_block()` | open: a later step, conversion of lines together with slices |

The helpers of `st_pipeline_api.h` stay as they are, in the header of the shared types: `st_frame_convert()`, `st_frame_size()`, `st_frame_least_linesize()`, `st_field_merge()`, `st_field_split()` and the other `st_frame_*()`, `st_draw_logo()` and `st_name_to_codec()`.

## 4. Fields with another name or form

Fields with the same name, such as `width` or `fps`, are not listed. `config` is `struct mtl_session_config`.

| Today, in the ops | New, in `config` |
|---|---|
| `port.port[i]`, `port.num_port` | `leg[i].port`, `num_leg` |
| `port.dip_addr[i]` (TX), `port.ip_addr[i]` (RX), `port.mcast_sip_addr[i]` | `leg[i].ip`, `leg[i].ip`, `leg[i].source_ip` |
| `port.udp_port[i]`, `port.udp_src_port[i]`, `port.payload_type`, `port.ssrc` | `leg[i].udp_port`, `leg[i].udp_src_port`, `payload_type`, `ssrc` |
| `input_fmt` (TX), `output_fmt` (RX) | `video.frame_fmt` |
| `transport_fmt`, `transport_pacing`, `transport_packing`, `transport_linesize` | `video.wire_fmt`, `video.pacing`, `video.packing`, `video.linesize` |
| `codestream_size` (TX), `max_codestream_size` (RX), `codec_thread_cnt` | `codec.codestream_size` for both, `codec.threads` |
| `channel`, `framebuff_size` (audio), `max_udw_buff_size` (ANC) | `audio.channels`, `audio.frame_size`, `anc.max_size`; for both sizes 0 is a default |
| none (`st40p_rx_ops` has no `fps`) | `anc.fps`, needed on RX too |
| `framebuff_cnt` | `frame_count`; 0 is a default |
| `rtp_timestamp_delta_us` | `min_tx_delay_ns` with `MEDIA_TIME`, if the delta was there for a camera. It moves the sending, not the timestamp |
| `priv`, `pack_type`, `rtp_ring_size` | not needed, because there are no callbacks, only `ST22_PACK_CODESTREAM` works, and `st40p` ignores the last one |
| `rtcp`, `tx_dst_mac`, `socket_id`, `gpu_context`, `start_vrx`, `pad_interval` | with their flags in chapter 5 |
| `device` | `codec.device` |
| `rx_burst_size`, `tx_hang_detect_ms`; audio `pacing_way`, `fifo_size`, `rl_accuracy_ns`, `rl_offset_ns` | open: drop, and use the defaults of MTL. The session-level API keeps these fields |
| `test` (`st40p_tx_ops`) | open: the session-level API. It damages packets for tests, in debug builds only |

| Today, in the frame | New, in `struct mtl_frame` |
|---|---|
| `timestamp`, `tfmt` | `media_time`, always in ns. Convert ticks of the media clock with `st10_media_clk_to_tai()` |
| `epoch`, `receive_timestamp` | RX: `media_index`, `receive_time`. TX: `media_time` in the result |
| `udw_buff_addr`, `udw_buffer_size`, `udw_buffer_fill`, `meta`, `meta_num` | `addr[0]`, `buffer_size`, `data_size`, `anc_meta`, `anc_meta_num` |
| `tp[]` | `timing[]` |
| `fmt`, `width`, `height`, `interlaced`, `channel`, `sampling`, `ptime` | not needed, because they are in your configuration. For `st_frame_convert()` fill a `struct st_frame` |
| `iova[]`, `flags` | not needed, because MTL finds the address itself |
| `user_meta`, `user_meta_size` | open: the session-level API. Only another MTL can read this data |
| `interlaced` (`st40_frame_info`, RX, read from the packets) | `interlaced` |
| `seq_lost`, `seq_discont`, `port_seq_lost[]`, `port_seq_discont[]`, `rtp_marker` | open: drop. `status`, `pkts_recv[]` and `pkts_lost` in the session status tell nearly the same |

## 5. Flags and callbacks

Braces mean one flag for each number: `ST{20,22}P_TX_FLAG_EXT_FRAME` is `ST20P_TX_FLAG_EXT_FRAME` and `ST22P_TX_FLAG_EXT_FRAME`. The new flags are written without `MTL_SESSION_FLAG_`. "Drop" means that nobody seems to need it.

| Today | In `mtl_session.h` | If there is none |
|---|---|---|
| **Waiting and ending** | | |
| `ST{20,22,30,40}P_TX_FLAG_BLOCK_GET`, `ST{20,22,30,40}P_RX_FLAG_BLOCK_GET` | the timeout of acquire | |
| `notify_frame_available` | a waiting acquire, or `mtl_session_get_event_fd()` | |
| `notify_event`: `ST_EVENT_FATAL_ERROR`, `ST_EVENT_RECOVERY_ERROR` | `-EIO` and `state` in the status; outcome "failed" for the lost frames | |
| `ST{20,22}P_TX_FLAG_ENABLE_VSYNC`, `ST{20,22}P_RX_FLAG_ENABLE_VSYNC`, `notify_event`: `ST_EVENT_VSYNC` | none | not needed, because `st_frame_index_at()` and `st_frame_media_time()` give the next frame start for a timer |
| **What happened to a frame** | | |
| `notify_frame_done` | `RESULTS` and `mtl_session_get_result()` | |
| `notify_frame_late` | outcome "late", or a negative margin, and which frame it was | |
| `ST{20,22,30,40}P_TX_FLAG_DROP_WHEN_LATE` | `MEDIA_TIME`; the limit is stricter, chapter 6 | |
| `ST20P_RX_FLAG_RECEIVE_INCOMPLETE_FRAME`, `ST22P_RX_FLAG_RECEIVE_INCOMPLETE_FRAME`, `ST30P_RX_FLAG_RECEIVE_INCOMPLETE_FRAME` | `INCOMPLETE` | |
| `ST20P_RX_FLAG_TIMING_PARSER_META` | `TIMING_PARSER`, read in `frame->timing[]` | |
| `ST20P_RX_FLAG_TIMING_PARSER_STAT` | `TIMING_PARSER`; it also prints to the log | |
| **Time** | | |
| `ST{20,22,30,40}P_TX_FLAG_USER_PACING` | `MEDIA_TIME` | |
| `ST{20,22,40}P_TX_FLAG_USER_TIMESTAMP` | `MEDIA_TIME`; one time gives the timestamp and the sending | |
| `ST20P_TX_FLAG_RTP_TIMESTAMP_EPOCH` | always so, with and without `MEDIA_TIME` | |
| `ST{20,40}P_TX_FLAG_EXACT_USER_PACING` | `MEDIACLK_SENDER`, for IPMX only | open: a later step, allow that flag without IPMX |
| **Your own memory** | | |
| `ST{20,22}P_TX_FLAG_EXT_FRAME`, `ext_frames` (`st20p_rx_ops`) | `EXT_FRAME`, or `config.ext_frames` for a fixed set; RX: `config.ext_frames` | |
| `ST20P_TX_FLAG_EXT_FRAME_MANUAL_RELEASE` | `RESULTS`; the frame waits until you read its result | |
| `ST{20,22}P_RX_FLAG_EXT_FRAME`, `query_ext_frame` | `config.ext_frames`, a fixed set | open: a buffer chosen per frame. Later a call that hands MTL buffers. `st22p` has no fixed set yet |
| `ST20P_RX_FLAG_USE_GPU_DIRECT_FRAMEBUFFERS`, `gpu_context` | none | open: a field for the kind of memory. The FFmpeg plugin uses it, in a special build |
| **Network** | | |
| `ST{20,22,30,40}P_TX_FLAG_USER_P_MAC`, `ST{20,22,30,40}P_TX_FLAG_USER_R_MAC` | `leg[].dst_mac` | |
| `ST{20,22}P_TX_FLAG_ENABLE_RTCP`, `ST{20,22}P_RX_FLAG_ENABLE_RTCP`, `rtcp` | `RETRANSMIT`, with the default values of today | |
| `ST40P_TX_FLAG_ENABLE_RTCP`, `ST40P_RX_FLAG_ENABLE_RTCP` | none | not needed, because MTL ignores them |
| `ST{20,22,30,40}P_RX_FLAG_DATA_PATH_ONLY` | none | open: the session-level API. The program sets up queue rules and multicast itself |
| `ST{30,40}P_TX_FLAG_DEDICATE_QUEUE` | none | open: a later flag, if a measurement shows a gain. Audio and ANC share a queue by default |
| **What is in the stream** | | |
| `ST22P_TX_FLAG_DISABLE_BOXES`, `ST22P_RX_FLAG_DISABLE_BOXES` | `codec.no_boxes` | |
| `ST40P_TX_FLAG_SPLIT_ANC_BY_PKT` | MTL splits by itself if a frame needs more than one packet | |
| `ST40P_RX_FLAG_DISABLE_AUTO_DETECT` | none | not needed, because the field of each frame comes from its packets either way. The flag changes only the log |
| `ST20P_RX_FLAG_AUTO_DETECT`, `notify_detected` | none | open: a later step, a flag, and the format in `mtl_session_get_info()` |
| **Speed and tests** | | |
| `ST20P_RX_FLAG_DMA_OFFLOAD` | `DMA` | |
| `ST20P_RX_FLAG_USE_MULTI_THREADS` | none | open: drop. MTL takes a second core by itself above 40 Gb/s without DMA |
| `ST20P_RX_FLAG_PKT_CONVERT` | none | open: drop, if a measurement agrees. MTL converts the whole frame in your thread |
| `ST20P_RX_FLAG_HDR_SPLIT`; `ST20P_TX_FLAG_ENABLE_STATIC_PAD_P`, `pad_interval`, `start_vrx` | none | open: the session-level API. The first needs a patched DPDK; MTL finds the other values itself |
| `ST{20,22}P_TX_FLAG_DISABLE_BULK` | none | not needed, because it only makes sending slower |
| `ST20P_TX_FLAG_DISABLE_NT_CONVERT`, `ST20P_RX_FLAG_DISABLE_NT_CONVERT` | none | not needed, because MTL looks at the CPU. `MTL_FLAG_SPR_TUNING_OFF` turns it off for all sessions |
| `ST{20,22,30,40}P_TX_FLAG_FORCE_NUMA`, `ST{20,22,30,40}P_RX_FLAG_FORCE_NUMA`, `socket_id` | none | not needed, because `MTL_PORT_FLAG_FORCE_NUMA` in `mtl_init()` does it for a port. `st40p` refuses the flag today |
| `ST20P_RX_FLAG_DISABLE_MIGRATE` | none | not needed, because sessions move only with `MTL_FLAG_RX_VIDEO_MIGRATE`. Leave that out |
| `ST{20,22,30}P_RX_FLAG_SIMULATE_PKT_LOSS` | none | open: the session-level API, which MTL's own tests use anyway |

## 6. What behaves differently without an error

- **Incomplete ANC frames.** `st40p` delivers every frame today, also with lost packets. A new receiver gets only complete frames, unless you set `INCOMPLETE`. For the other media the default is as today.
- **SSRC.** With `ssrc` 0 a sender uses a random number. Today it is a fixed number plus the number of the session. A receiver or a capture filter that expects the old value gets nothing. Set `ssrc` in this case.
- **Late frames.** With `MEDIA_TIME` a frame that misses its start is not sent. Today a frame with `USER_PACING` is sent late, and with `DROP_WHEN_LATE` it is dropped only when it is a whole frame time late. A program that is always a little late can lose every frame after the move. Watch the margin, or set `min_tx_delay_ns`.
- **RTP timestamps of old video beside new ANC.** The default timestamp of `st20p` comes from the send time. The new API always takes the frame start, for video and for ANC. At 1080p59.94 they differ by about 56 ticks, and a receiver does not find the captions of a picture. On old video beside new sessions, set `ST20P_TX_FLAG_RTP_TIMESTAMP_EPOCH`, and `USER_PACING` with the same media time.
  `st22p` does not have the first flag: use `USER_PACING` and `USER_TIMESTAMP`, or move it together with ANC.
- **RTP timestamps between two frames.** `USER_TIMESTAMP` puts your time into the packets as it is. `MEDIA_TIME` takes the nearest frame. A program that passes on odd timestamps gets others.
- **Free with a held frame.** `mtl_session_free()` returns `-EBUSY` and frees nothing. Today free goes on. A program that ignores the return value keeps the session, and it goes on using memory and queues.
  Free also drops the frames that are still queued. Today a TX free waits a while for them. Call `mtl_session_drain()` first, or the end of each stream is missing.
- **Wait and stop.** Today a get with `BLOCK_GET` returns after 1 s, unless you set another time. With `UINT64_MAX` acquire has no limit, so a loop with a `stop` variable of its own also needs `mtl_session_stop()`. `wake_block()` ends one wait; after a stop every acquire fails until `mtl_session_start()`.
- **No free frame with `RESULTS`.** A frame stays in use until you read its result. A loop that does not read them gets `-ENOBUFS`. You may need one frame more than today.
- **Unit of the time on RX.** Today `timestamp` of a received frame is in ticks of the media clock. `media_time` is in ns. Code that copies the number compiles and is wrong.
- **Second field.** `st40p` ignores `second_field` on TX and changes the field with each frame. The new API sends what you set. Set it for every ANC frame of interlaced video.
- **Audio with a small `data_size`.** `st30p` sends the whole buffer today. The new API sends silence after `data_size`.
- **Your code runs elsewhere.** A callback runs on the pinned core of MTL, right after the event. Your own thread runs when the system lets it. In return it may wait and take locks.

## 7. What stays

- Codec and converter plugins stay as they are: `st_plugin_register()`, `st22_encoder_register()`, `st22_decoder_register()`, `st20_converter_register()` and the calls between plugin and MTL. Only their header changes.
- The session-level API (`st20_tx_*`, `st30_rx_*` and so on) stays for programs that build or read RTP packets. It has no pixel conversion and no codec plugins, so a row above that points to it is a real loss for a program that needs both.
- `mtl_init()`, PTP, `mtl_dma_map()` and all calls of the instance do not change.
