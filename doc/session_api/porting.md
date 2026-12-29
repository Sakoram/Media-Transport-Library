# From the Pipeline API to mtl_session.h

This guide is for a program that uses `st20p`, `st22p`, `st30p` or `st40p` and moves to [mtl_session.h](sketch/mtl_session.h). [One Session API for ST 2110](session_api.md) explains the new API, and this guide does not repeat it.
The second reader is a maintainer. The old headers leave only when no row here says **open**: each such row needs a decision, and the text behind it is a proposal. As in the other documents, the present tense describes the goal, and "today" means the pipelines in this tree.

## 1. What to expect

The loop stays: get a frame, fill or read it, give it back. Three things are new.

- **Submit and release are two calls.** Submit sends the frame, and it stays yours. You release every frame that you acquired, exactly once, also after a submit.
- **One configuration** replaces eight ops structs. Addresses are text.
- **There are no callbacks.** The code in them moves to your own thread, and most of it goes away.

Move one session at a time. Old and new sessions work side by side in one process, on the same `mtl_handle`. Start with a receiver, because a mistake there disturbs nobody else. Then move the senders, and those that must stay in sync together.
Read [chapter 6](#6-what-behaves-differently-without-an-error) before you start, and [chapter 5](#5-flags-and-callbacks) for every flag you set.

## 2. The same loop, before and after

```c
while (!stop) { /* today */
  struct st_frame* frame = st20p_tx_get_frame(old_tx);
  if (!frame) continue;
  draw(frame->addr[0], frame->linesize[0]);
  st20p_tx_put_frame(old_tx, frame);
}
while (!stop) { /* new */
  struct mtl_frame* frame;
  int ret = mtl_frame_acquire(tx, &frame, MTL_MS(100));
  if (ret == -ETIMEDOUT) continue;
  if (ret < 0) break;              /* the session has failed */
  draw(frame->addr[0], frame->linesize[0]);
  mtl_frame_submit(tx, frame, 0);  /* 0: the next free moment */
  mtl_frame_release(frame);        /* always, also if the submit failed */
}
mtl_session_free(tx, MTL_MS(1000)); /* sends what is queued */
```

A receiver has the same loop without the submit: acquire, read, release. A complete configuration is in [the first program](session_api.md#4-the-first-program).

## 3. Calls

`st*p` stands for the four pipelines, and `*` alone for `tx` or `rx`.

| Today | New |
|---|---|
| `st*p_*_create()`, NULL on failure | `mtl_session_create()`, a negative errno value; the text is in `mtl_last_error()` |
| `st*p_*_free()` | `mtl_session_free()` with a timeout. A sender first sends what is queued |
| `st*p_*_get_frame()`, `st*p_*_set_block_timeout()` | `mtl_frame_acquire()`; the timeout is its last argument |
| `st*p_*_wake_block()` | wait at most 100 ms at a time and look at your stop variable, or wait in `poll()` on your `wake_fd` and write to it. Writing does not end an acquire |
| `st*p_tx_put_frame()` | `mtl_frame_submit()` and then `mtl_frame_release()` |
| `st*p_rx_put_frame()`, `st*p_rx_put_frame_abort()` | `mtl_frame_release()` |
| `st*p_tx_put_frame_abort()` | `mtl_frame_release()` without a submit |
| `st20p_tx_put_ext_frame()`, `st22p_tx_put_ext_frame()` | set `frame->addr[]`, then submit and release. For compressed video see chapter 5 |
| `st20p_tx_notify_ext_frame_free()` | none needed: your memory is yours again when acquire gives you the frame |
| `st*p_tx_update_destination()`, `st*p_rx_update_source()` | `mtl_session_update()` with the whole configuration |
| `st*p_*_frame_size()`, `st40p_*_max_udw_buff_size()` | `frame->buffer_size`; before create `st_frame_size()` |
| `st*p_*_get_fb_addr()`, `st40p_*_get_udw_buff_addr()` | `frame->addr[]` of a frame you hold. For a table of your own use `frame->index` |
| `st{20,30,40}p_*_get_session_stats()`, `st{20,30,40}p_*_reset_session_stats()` | `mtl_session_get_status()` for decisions, `mtl_get_values()` for all numbers. There is no reset: remember the old value and subtract |
| `st_frame_is_late()`, `st30_frame_is_late()`, `st40_frame_is_late()` | compare with `mtl_ptp_read_time()`; for a sent frame read `frame->margin_ns` |
| `st_txp_para_{port,dip,udp_port}_set()`, `st_rxp_para_{port,ip,udp_port}_set()` | none needed: write the fields of `config.leg[]` |
| `st20p_rx_timing_parser_critical()` | not needed, because `frame->timing[i]->compliant` has the verdict. The call only gives its limits |
| `st20p_rx_get_queue_meta()`, `st22p_rx_get_queue_meta()`, `st40p_rx_get_queue_meta()` | the session-level API, as `DATA_PATH_ONLY` in chapter 5. Only tests call them |
| `st20p_tx_get_sch_idx()`, `st20p_rx_get_sch_idx()` | `cpu` in `mtl_session_get_info()`. For `mtl_sch_enable_sleep()` the session-level API; only MTL's tests do this |
| `st20p_tx_get_pacing_params()` | `start_offset_ns` in `mtl_session_get_info()`. The other values: the session-level API; only MTL's tests read them |
| `st20p_rx_pcapng_dump()`, `st22p_rx_pcapng_dump()` | open: leave it in the session-level API, and add a call when a user asks. RxTxApp has an option for it |
| `st20p_tx_convert_block()` | open: set `frame_fmt` to the wire format and call `st_frame_convert()` for a few lines at a time. It does not write past the cache as the old call does. Measure first; RxTxApp uses it |

These functions stay, with the same names. Only their header changes.

| Today | New |
|---|---|
| `st_frame_convert()`, `st_frame_downsample()`, `st_field_merge()`, `st_field_split()`, `st_draw_logo()`, `st_frame_addr()`, `st_frame_addr_cpuva()`, `st_frame_iova()`, `st_frame_tp_meta()`, `st_frame_plane_size()`, `st_frame_data_height()`, `st_frame_sanity_check()` | stay. They take a `struct st_frame`: fill one from your `struct mtl_frame` |
| `st_frame_create()`, `st_frame_create_by_malloc()`, `st_frame_free()`, `ST_FRAME_FLAG_{EXT_BUF,SINGLE_MALLOC,RTE_MALLOC}` | stay, for frames outside of a session |
| `st_frame_size()`, `st_frame_least_linesize()`, `st_frame_name_to_fmt()`, `st_frame_fmt_{name,planes,is_codestream,to_transport,from_transport,equal_transport}()`, `st_name_to_codec()` | stay |
| `st_plugin_{register,unregister}()`, `st_get_plugins_nb()`, `st_plugin_{get_meta,create,free}_fn`, `st20_converter_{register,unregister,get_frame,put_frame}()` | stay, for plugins |
| `st22_{encoder,decoder}_{register,unregister,get_frame,put_frame,wake_block,set_block_timeout}()`, `ST22_{ENCODER,DECODER}_RESP_FLAG_BLOCK_GET`; `create_session`, `free_session`, `notify_frame_available` of a plugin | stay, for plugins |

## 4. Fields with another name or form

Fields with the same name and meaning, such as `width` or `fps`, are not listed. `config` is `struct mtl_session_config`.

| Today, in the ops | New, in `config` |
|---|---|
| `port.port[i]`, `port.num_port` | `leg[i].port`; no number: a leg with an `ip` exists |
| `port.dip_addr[i]` (TX), `port.ip_addr[i]` or `sip_addr[i]` (RX), `port.mcast_sip_addr[i]` | `leg[i].ip`, `leg[i].ip`, `leg[i].source_ip`, all as text and not as 4 bytes |
| `port.udp_port[i]`, `port.payload_type`, `port.ssrc` | `leg[i].udp_port`, `payload_type`, `ssrc`; other defaults, chapter 6 |
| `port.udp_src_port[i]` | not needed: MTL chooses, and `mtl_session_get_info()` tells it. No pipeline program sets it |
| `input_fmt` (TX), `output_fmt` (RX) | `video.frame_fmt` |
| `transport_fmt`, `transport_pacing`, `transport_packing`, `transport_linesize` | `video.wire_fmt`, `video.pacing`, `video.packing`, `video.linesize` |
| `codestream_size` (TX), `max_codestream_size` (RX), `codec_thread_cnt` | `codec.codestream_size` for both, `codec.threads` |
| `channel`, `framebuff_size` (audio), `max_udw_buff_size` (ANC) | `audio.channels`, `audio.frame_samples`, `anc.max_size`. The second counts samples of each channel, not bytes |
| none (`st40p_rx_ops` has no `fps`) | `anc.fps`, needed on RX too |
| `framebuff_cnt` | `frame_count`; 0 is a default, and video can have 64 instead of 8 |
| `rtp_timestamp_delta_us` | `delay_ns`, if the delta was there for a camera. It moves the sending, not the timestamp |
| `ext_frames` | `memory`, `frame_count` pointers for each plane one |
| `priv`, `pack_type`, `rtp_ring_size` | not needed, because there are no callbacks, only `ST22_PACK_CODESTREAM` works, and `st40p` ignores the last one |
| `device` | not needed: MTL takes the first plugin that fits, as with `ST_PLUGIN_DEVICE_AUTO`. All programs in the tree use that. MTL's own tests choose a plugin; they can register only this one |
| `pacing_way`, `fifo_size`, `rl_accuracy_ns`, `rl_offset_ns` (audio), `tx_hang_detect_ms` | the defaults of MTL, or the session-level API. No program in the tree sets them in a pipeline |
| `rx_burst_size` | open: drop, and use the default. RxTxApp and one sample have an option for it |
| `test` (`st40p_tx_ops`) | open: the session-level API. It damages packets for tests. The GStreamer plugin has it in a test build, and needs another way |
| `rtcp`, `tx_dst_mac`, `socket_id`, `gpu_context`, `start_vrx`, `pad_interval` | with their flags in chapter 5 |

| Today, in the frame | New, in `struct mtl_frame` |
|---|---|
| `timestamp`, `tfmt` (TX) | the third argument of `mtl_frame_submit()`, in ns. Convert ticks of the media clock with `st10_media_clk_to_tai()` |
| `timestamp`, `tfmt` (RX) | `media_time`, always in ns |
| `epoch`, `receive_timestamp` | `media_index`, `packet_time` |
| `status` | `cause`: 0 is complete, `MTL_CAUSE_PACKET_LOSS` is corrupted. For "reconstructed" compare `pkts_recv[]` with `pkts_total` |
| `addr` of `st30_frame`; `udw_buff_addr`, `udw_buffer_size`, `udw_buffer_fill`, `meta`, `meta_num` | `addr[0]`; `addr[0]`, `buffer_size`, `data_size`, `anc_meta`, `anc_meta_num` |
| `tp[]` | `timing[]` |
| `addr[]`, `linesize[]`, `size`, `opaque` of `st_ext_frame` | `addr[]`, `linesize[]` and `opaque` of the frame; the size is `buffer_size` |
| `fmt`, `width`, `height`, `interlaced`, `channel`, `sampling`, `ptime` | not needed, because they are in your configuration |
| `iova[]`, `flags`, `priv` | not needed: MTL finds the address itself. Tell MTL about your memory once with `mtl_memory_add()` |
| `seq_lost`, `seq_discont`, `port_seq_lost[]`, `port_seq_discont[]`, `rtp_marker` | not needed: `cause` says that packets are missing. For one leg subtract `pkts_recv[i]` from `pkts_total`; the sum is `pkts_missing` in the status. RxTxApp and the GStreamer plugin print the old values, and a test reads them |
| `user_meta`, `user_meta_size` | open: the session-level API. Only another MTL can read this data. Five samples and RxTxApp use it |

## 5. Flags and callbacks

Braces mean one flag for each number: `ST{20,22}P_TX_FLAG_EXT_FRAME` is `ST20P_TX_FLAG_EXT_FRAME` and `ST22P_TX_FLAG_EXT_FRAME`. The new flags are written without `MTL_SESSION_FLAG_`.

| Today | In `mtl_session.h` | If there is none, or more to know |
|---|---|---|
| **Waiting and ending** | | |
| `ST{20,22,30,40}P_TX_FLAG_BLOCK_GET`, `ST{20,22,30,40}P_RX_FLAG_BLOCK_GET` | the timeout of acquire | without the flag: timeout 0 |
| `notify_frame_available` | a waiting acquire, or `config.wake_fd` | one eventfd can serve many sessions |
| `notify_event`: `ST_EVENT_FATAL_ERROR`, `ST_EVENT_RECOVERY_ERROR` | `-EIO`, and the state FAILED; cause `queue` | `mtl_get_event()` tells when |
| `ST{20,22}P_TX_FLAG_ENABLE_VSYNC`, `ST{20,22}P_RX_FLAG_ENABLE_VSYNC`, `notify_event`: `ST_EVENT_VSYNC` | none | not needed: `st_frame_index_at()` and `st_frame_media_time()` give the next frame start for a timer |
| **What happened to a frame** | | |
| `notify_frame_done` | the next acquire: `cause` and `opaque` of the frame | the callback also came for a late frame, as complete |
| `notify_frame_late` | `MTL_CAUSE_LATE`, or a negative `margin_ns` | `frames_skipped` counts frame times without a frame |
| `ST{20,22,30,40}P_TX_FLAG_DROP_WHEN_LATE` | a media time in submit | always on, and stricter: chapter 6 |
| `ST{20,22,30}P_RX_FLAG_RECEIVE_INCOMPLETE_FRAME` | `INCOMPLETE` | |
| `ST20P_RX_FLAG_TIMING_PARSER_META`, `ST20P_RX_FLAG_TIMING_PARSER_STAT` | `TIMING_PARSER`, read in `frame->timing[]` | for the numbers in the log count `compliant` yourself |
| **Time** | | |
| `ST{20,22,30,40}P_TX_FLAG_USER_PACING` | the media time in submit | also together with `USER_TIMESTAMP`: one time gives both |
| `ST{20,22,40}P_TX_FLAG_USER_TIMESTAMP` without `USER_PACING` | the media time, and `delay_ns = MTL_DELAY_ANY` | for a forwarder: `mtl_frame_submit(tx, frame, frame->media_time)` |
| `ST20P_TX_FLAG_RTP_TIMESTAMP_EPOCH` | always so | |
| `ST{20,40}P_TX_FLAG_EXACT_USER_PACING` | `SOURCE_CLOCK`; it works without `IPMX` too, for video only | |
| **Your own memory** | | |
| `ST20P_TX_FLAG_EXT_FRAME`, `ST20P_TX_FLAG_EXT_FRAME_MANUAL_RELEASE` | `OWN_MEMORY`, or `config.memory` for a fixed set; set `frame->addr[]` before the submit | when acquire gives you the frame again, the memory is free |
| `ST20P_RX_FLAG_EXT_FRAME`, `query_ext_frame` | `config.memory`; put the next buffer into `frame->addr[]` before the release | you choose it when you release a frame, not when the next one arrives |
| `ST22P_TX_FLAG_EXT_FRAME`, `ST22P_RX_FLAG_EXT_FRAME` | `config.memory`, for the pixels and not for the compressed data | |
| `ST20P_RX_FLAG_USE_GPU_DIRECT_FRAMEBUFFERS`, `gpu_context` | `config.memory` with shared memory of the GPU | open: try it. Can `mtl_memory_add()` take it, or must a receiver not need that? The FFmpeg plugin uses the flag in a special build |
| **Network** | | |
| `ST{20,22,30,40}P_TX_FLAG_USER_P_MAC`, `ST{20,22,30,40}P_TX_FLAG_USER_R_MAC`, `tx_dst_mac` | none; MTL asks with ARP | open: the session-level API. Add a field to `leg[]` if a user sends to a device that does not answer ARP. RxTxApp and a sample have options for it. A performance test uses it, but falls back to ARP |
| `ST{20,22}P_TX_FLAG_ENABLE_RTCP`, `ST{20,22}P_RX_FLAG_ENABLE_RTCP`, `rtcp` | `RETRANSMIT` | MTL chooses the values of `rtcp` |
| `ST40P_TX_FLAG_ENABLE_RTCP`, `ST40P_RX_FLAG_ENABLE_RTCP` | none | not needed, because MTL ignores them |
| `ST{20,22,30,40}P_RX_FLAG_DATA_PATH_ONLY` | none | the session-level API, because the program sets up queue rules and multicast itself. Nobody in the tree sets it in a pipeline |
| `ST{30,40}P_TX_FLAG_DEDICATE_QUEUE` | none | open: a later flag, if a measurement shows a gain. RxTxApp has an option for it |
| **What is in the stream** | | |
| `ST22P_TX_FLAG_DISABLE_BOXES`, `ST22P_RX_FLAG_DISABLE_BOXES` | `codec.no_boxes` | |
| `ST40P_TX_FLAG_SPLIT_ANC_BY_PKT` | none; MTL splits only a frame that is too large for one RTP packet | open: drop. The flag gives each ANC packet its own RTP packet, and a receiver must accept both forms. One sample and the GStreamer plugin have an option for it |
| `ST40P_RX_FLAG_DISABLE_AUTO_DETECT` | `anc.interlaced` | not needed: `second_field` of each frame comes from its packets |
| `ST20P_RX_FLAG_AUTO_DETECT`, `notify_detected` | `mtl_session_config_from_sdp()` | open: without an SDP, a later flag. Until then the session-level API. One sample uses it |
| **Speed and tests** | | |
| `ST20P_RX_FLAG_DMA_OFFLOAD` | always, if `mtl_init()` got a DMA engine | |
| `ST20P_RX_FLAG_USE_MULTI_THREADS` | none | open: drop. MTL takes a second core by itself above 40 Gb/s without DMA. RxTxApp has an option |
| `ST20P_RX_FLAG_PKT_CONVERT` | none | open: drop, if a measurement agrees. MTL converts the whole frame in your thread. RxTxApp has an option |
| `ST20P_RX_FLAG_HDR_SPLIT` | none | open: the session-level API. It needs a patched DPDK. RxTxApp and a GPU sample use it |
| `ST20P_TX_FLAG_ENABLE_STATIC_PAD_P`, `pad_interval`, `start_vrx` | none | open: drop, because MTL finds the values itself. RxTxApp has options |
| `ST{20,22}P_TX_FLAG_DISABLE_BULK` | none | not needed, because it only makes sending slower |
| `ST20P_TX_FLAG_DISABLE_NT_CONVERT`, `ST20P_RX_FLAG_DISABLE_NT_CONVERT` | none | not needed, because MTL looks at the CPU. `MTL_FLAG_SPR_TUNING_OFF` turns it off for all sessions |
| `ST{20,22,30,40}P_TX_FLAG_FORCE_NUMA`, `ST{20,22,30,40}P_RX_FLAG_FORCE_NUMA`, `socket_id` | none | not needed: `MTL_PORT_FLAG_FORCE_NUMA` in `mtl_init()` does it for a port |
| `ST20P_RX_FLAG_DISABLE_MIGRATE` | none | not needed: sessions move only with `MTL_FLAG_RX_VIDEO_MIGRATE`. Leave that out |
| `ST{20,22,30}P_RX_FLAG_SIMULATE_PKT_LOSS` | none | the session-level API. Only MTL's own tests use it |

## 6. What behaves differently without an error

- **A forgotten release stops the stream.** Today put ends your use of a frame. Submit does not. Without the release each frame stays yours, and after `frame_count` frames acquire returns only `-ETIMEDOUT`. In the status `frames_yours` is then equal to `frame_count`.
- **A release alone sends nothing.** If you replace put by release and forget the submit, the program runs and the receiver sees no picture.
- **Do not write after the submit.** You still hold the frame, so it looks allowed, but MTL may be sending it. The picture is then torn, and nobody reports it. This is also true between two submits of one frame.
- **`cause` tells about the past.** On TX it belongs to the last submit of this frame, not to the one you have just made. Read it right after acquire. Your memory comes back with the same acquire. A program that stops acquiring does not get its buffers back until it frees the session.
- **The media time is an argument.** Writing to `frame->media_time` before the submit has no effect. With 0 MTL takes the next free moment, also if you had set `USER_PACING` before.
- **Late frames.** With a media time a frame that misses its start is not sent. Today it is sent late, or with `DROP_WHEN_LATE` dropped when it is a whole frame time late. A program that is always a little late can lose every frame. Watch `margin_ns`, or set `delay_ns`.
- **Two frames with one media time.** Only the first is sent, the other has the cause `same_time`. Today `USER_PACING` sends both, with the same RTP timestamp. The RTP timestamp is that of the nearest frame. Today `USER_TIMESTAMP` puts your time into the packets as it is.
- **RTP timestamps of old video beside new ANC.** Today's default timestamp of `st20p` comes from the send time, the new one from the frame start. At 1080p59.94 they differ by about 56 ticks, and a receiver does not find the captions of a picture. In the old session set
  `ST20P_TX_FLAG_RTP_TIMESTAMP_EPOCH` and `USER_PACING`. `st22p` does not have the first flag: use `USER_PACING` and `USER_TIMESTAMP`.
- **Defaults on the wire.** With `payload_type` 0 a sender uses 96, today 111, 112 or 113 for audio, video and ANC. With `udp_port` 0 every session uses 20000, today each has another port. With `ssrc` 0 MTL chooses, today it is a fixed number plus the number of the session. Set all three if the receiver does not read an SDP.
- **Numbers with another meaning.** This code compiles and is wrong if you copy the number. `framebuff_size` is in bytes, `frame_samples` in samples of each channel. On RX `timestamp` is in ticks of the media clock, `media_time` in ns. `pkts_total` counts the packets that arrived; the new one is the number of a complete frame.
- **Incomplete ANC frames.** `st40p` delivers every frame today, also with lost packets. A new receiver gets only complete frames, unless you set `INCOMPLETE`. For the other media the default is as today.
- **Second field.** Today `st20p` and `st40p` change the field by themselves with each frame, and `st40p` ignores what you set. In the new API you set `second_field` for every frame of interlaced video and ANC.
- **Audio with a small `data_size`.** `st30p` sends the whole buffer today. The new API sends silence after `data_size`.
- **Free with a held frame.** `mtl_session_free()` returns `-EBUSY` and frees nothing. Today free goes on. A program that ignores the return value keeps the session, with its memory and queues. A receiver also waits for the senders of its frames, so free those first. With timeout 0 it drops what is queued, and the end of the stream is missing. Today a free of a sender waits a while by itself.
- **Your code runs elsewhere.** A callback runs on the pinned core of MTL, right after the event. Your own thread runs when the system lets it. In return it may wait and take locks.

## 7. What stays

- The session-level API (`st20_tx_*`, `st30_rx_*` and so on) stays for programs that build or read RTP packets. It has no pixel conversion and no codec plugins, so a row above that points to it is a real loss for a program that needs both.
- `mtl_init()`, PTP and all calls of the instance stay. `mtl_memory_add()` is `mtl_dma_map()` for all ports, without the address of the card. `mtl_open()` is a short form of `mtl_init()` for programs that need no other settings.
