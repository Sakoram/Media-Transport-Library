# One Session API for ST 2110

The Media Transport Library (MTL) sends and receives ST 2110 media over IP. This document describes the goal for its API: one small set of calls for video, compressed video, audio, ancillary data and fast metadata.
A program gets a frame, fills or reads it, and puts it back, as it does with MTL today. New are clear answers to the questions a live program asks.

This is a design, and MTL does not contain it yet. The present tense describes the goal, and the word "today" marks what MTL does now. The headers in [sketch/](sketch/) compile. Prototypes tested the riskiest parts; [evolution.md](evolution.md) tells what they showed.

Part 1, [The idea](#part-1-the-idea), is for everyone who writes a program with MTL, and is complete without Part 2. It needs no knowledge of MTL. Part 2, [Details](#part-2-details), is for looking things up.
The way from today's API to this goal is in [From Today's Pipelines to the Session API](evolution.md). Every number is for 1080p59.94, 4:2:2 10-bit, paced by the network card, unless a format is named.

## Part 1: The idea

### 1. Three questions MTL cannot answer today

**Did my frame go out on time?** Today MTL tells the program when a frame is done. Done means that the program can use the memory again. A frame that left almost one frame time late is reported as complete. So is a frame that was lost because the network cable was pulled.

**How do I keep audio, video and captions in sync?** Today it is possible, but each kind of media needs another set of flags, and the program must calculate the times itself. With the default flags, the video and the captions of the same frame carry different timestamps.

**Why did this call return nothing?** Today a call that finds no frame returns NULL. NULL can mean "try again", "you asked me to stop" or "this session is dead". The program cannot tell which, so it cannot react correctly.

The goal answers each question with one small addition. A program that does not ask the question does not see the addition.

### 2. What is good and stays, what is missing

Today's API for whole frames is the **pipeline API**: `st20p` for video, `st22p` for compressed video, `st30p` for audio and `st40p` for ancillary data. All four work the same way. A program gets a frame, fills or reads it, and puts it back. MTL does the packets, the timing on the wire and the conversion of pixel formats. This model is good, and it stays.

What is missing are single features in single places. Compressed video has no statistics. Audio and ancillary data cannot report that a session has failed. Fast metadata has no pipeline.
A user who needs one of these must go down to the **session-level API** (`st20_tx_create()` and its relatives), the lower layer with callbacks and packets, or do without.

![The four pipelines share one model, but many features exist in only some of them](../png/session_api/holes.svg)

### 3. One session for everything

A **session** is one stream in one direction, for example "send this video". A **frame** is what one call moves: one picture of video (one field if the video is interlaced), the ancillary data of one picture, or a short run of audio samples, 10 ms by default.
A **leg** is one network path of a session. A session with two legs sends every packet on both paths, as ST 2022-7 describes. The receiver takes each packet from the leg that delivers it.

All sessions have the same type, `mtl_session_handle`, and the same calls. The direction and the kind of media are two fields of the configuration. Whoever has sent video can send audio: only the description of the media changes.

![One session type stands between your threads and MTL, for five kinds of media and two directions](../png/session_api/goal_overview.svg)

If you know `st20p`, you know most of it already. A program that uses none of the new things looks like today's program.

| If you know st20p | In the goal |
|---|---|
| Get a frame, fill or read it, put it back | the same |
| A get call that blocks until there is a frame | the same; the longest wait is now an argument of the call |
| Frame fields `addr`, `linesize`, `data_size`, `status`, `pkts_recv`, `opaque` | the same; `timestamp` is now `media_time`, and `receive_timestamp` is `receive_time` |
| Enums such as `st_fps`, `st_frame_fmt`, `st20_fmt` | the same |
| 0 for success, a negative errno value for an error | the same, now also for create and get, which return NULL today |
| Callbacks | none; what they told you, you now read with a call |
| New: one result per frame you send | optional, chapter 6 |
| New: one time for the timestamp and for sending | optional, chapters 7 to 10 |
| New: a wait you can end, a descriptor for `poll()`, a state, a clean stop, a change of address on all legs at once | optional, chapters 11 and 13 |

### 4. The first sender and receiver

A program that sends does three things in a loop. It gets an empty frame from MTL, draws into it, and puts it back. MTL sends the frame at the next free moment of its frame rate. A program that receives does the same with full frames.

![A frame goes round: it is free, then yours, then MTL's, and free again; sending and receiving differ only in who fills it](../png/session_api/ownership.svg)

This is a complete sender. `mt` is the MTL instance: `mtl_init()` opens the network ports once per program, as today.

```c
int send_video(mtl_handle mt) {
  struct mtl_session_config config;
  mtl_session_config_init(&config);
  config.dir = MTL_SESSION_TX;
  config.media = MTL_SESSION_VIDEO;
  config.num_leg = 1;
  strcpy(config.leg[0].port, "0000:af:01.0"); /* the network port */
  inet_pton(AF_INET, "239.168.85.20", config.leg[0].ip);
  config.leg[0].udp_port = 20000;
  config.payload_type = 112;
  config.video.width = 1920;
  config.video.height = 1080;
  config.video.fps = ST_FPS_P59_94;
  config.video.frame_fmt = ST_FRAME_FMT_V210;     /* in memory */
  config.video.wire_fmt = ST20_FMT_YUV_422_10BIT; /* on the network */

  mtl_session_handle session;
  int ret = mtl_session_create(mt, &config, &session);
  if (ret < 0) return ret;
  struct mtl_frame* frame;
  while (mtl_session_get_frame(session, &frame, UINT64_MAX) == 0) {
    draw(frame->addr[0], frame->linesize[0]);
    mtl_session_put_frame(session, frame);
  }
  return mtl_session_free(session);
}
```

| Call | What it does |
|---|---|
| `mtl_session_config_init()` | sets every field to 0, which means "the default" |
| `mtl_session_create()` | reserves the memory and the network queues and starts the session |
| `mtl_session_get_frame()` | gives you an empty frame; if all are in use, it waits until one is free |
| `mtl_session_put_frame()` | gives the frame to MTL, which sends it; the call does not wait for that |
| `mtl_session_free()` | stops the session and gives everything back |

The loop needs no timer. MTL sends 59.94 frames per second, so frames get free at that rate, and the get call waits in between. The loop ends when another thread calls `mtl_session_interrupt()`. The last frames, which are still queued then, are dropped. Chapter 11 shows how to send them first.
To stay short, the examples in this part do not check every return value. The programs in [sketch/samples/](sketch/samples/) do.

A receiver has the same configuration with `config.dir = MTL_SESSION_RX`. Here `ip` is the multicast group to join, or the address of the sender. Its loop waits at most 100 ms, so that it notices when the sender is gone.

```c
for (;;) {
  int ret = mtl_session_get_frame(session, &frame, 100000000); /* ns */
  if (ret == -ETIMEDOUT) {
    show_no_signal();
    continue;
  }
  if (ret < 0) break;
  show(frame->addr[0], frame->linesize[0]);
  mtl_session_put_frame(session, frame);
}
```

By default a receiver gets only complete frames. With `MTL_SESSION_FLAG_INCOMPLETE` it also gets frames with lost packets. Their `frame->status` is `ST_FRAME_STATUS_CORRUPTED`.

These two programs are the whole model. Everything else is added to them, one thing at a time and in any order.

| You want | Add this to the first program | Chapter |
|---|---|---|
| to know whether each frame was sent on time | the flag `RESULTS`, and a call that reads the results | 6 |
| audio, video and captions in sync | the flag `MEDIA_TIME`, and one line per frame | 7 to 10 |
| a second network path | `config.leg[1]`, and `num_leg = 2`; the loop does not change | 3 |
| to send from your own memory | an array of buffers in the configuration, or another put call | 12 |
| to send or receive IPMX | the flag `IPMX`; the loop does not change | 20 |

Complete programs with error handling are [samples/tx_video_3_goal.c](sketch/samples/tx_video_3_goal.c) and [samples/rx_video.c](sketch/samples/rx_video.c).

### 5. Whose frame is it

At any moment a frame belongs to one side. After the **get** call it is **yours**: you read and write it, and MTL does not touch it. After the **put** call it is **MTL's**: MTL sends it or fills it, and you do not touch it. No lock is needed, because the two sides never use the frame at the same time.
Three rules follow.

- You can hold several frames at once. Frames that you hold are missing in MTL's supply. If a receiving program holds all of them, MTL has nowhere to put the next picture and drops it.
- You can put a frame from another thread than the one that got it.
- If a put call fails, the frame is still yours. Give it back unused with `mtl_session_put_frame_abort()`.

### 6. One result per frame

A sending program can ask what happened to each frame. With the flag `MTL_SESSION_FLAG_RESULTS`, every frame that you put gives exactly one **result**. The result contains the **outcome**, one of four words.

| Outcome | What happened | What to do |
|---|---|---|
| sent | MTL gave every packet to the network card, on at least one leg | nothing |
| late | the frame came too late and was not sent | hand over earlier, or do less work per frame |
| flushed | a drain ran out of time before the frame was sent | nothing, or allow a longer drain (chapter 11) |
| failed | the frame was not sent, or only in part: the link, the queue, the codec or the content is bad | look at the state of the session (chapter 11) |

The result also contains the **margin**, the time that the program had to spare. Each frame has a last moment at which MTL must find it, to send it on time. A margin of +3 ms means that MTL found the frame 3 ms before that moment. A margin of -5 ms means that it came 5 ms too late.
Watch the margin, not only the outcome. When it shrinks from frame to frame, the program is getting slower, and you see it before the first frame is lost.

![Four frames on a time axis: two are sent, one with a small margin, one is late and one fails, and each gives one result](../png/session_api/outcomes.svg)

In the first program, set `config.flags = MTL_SESSION_FLAG_RESULTS` and read the results at the top of the loop.

```c
for (;;) {
  struct st_tx_result result;
  while (mtl_session_get_result(session, &result, sizeof(result), 0) == 0)
    log_frame(result.seq, result.outcome, result.margin_ns);

  int ret = mtl_session_get_frame(session, &frame, UINT64_MAX);
  if (ret == -ENOBUFS) continue; /* no frame is free, but a result waits */
  if (ret < 0) break;
  draw(frame->addr[0], frame->linesize[0]);
  mtl_session_put_frame(session, frame);
}
```

MTL keeps the result together with the frame, and uses the frame again only after you have read the result. No result can get lost. The price is that a program that never reads its results runs out of frames. The get call then returns `-ENOBUFS` instead of waiting for ever: no frame is free, and at least one result is unread.
Results do not always come in the order of your puts, because a late frame ends while the one before it is still being sent. `result.seq` counts your puts. To find your own data again, set `frame->opaque` to a pointer of yours before you put the frame. It comes back in the result.
"Sent" is not a measurement on the wire. MTL knows when it gave the packets to the network card, and not what a switch did to them later.

### 7. Two times of one frame

Each packet carries an **RTP timestamp**, a number that tells the receiver which moment the content belongs to. To make it, and to send at the right moment, MTL needs two times for every frame. The **media time** is the moment the content belongs to: when the camera took the picture, or the frame's position in a programme. The **send time** is the moment at which the first packet is due on the wire.

They have different jobs. The RTP timestamp comes from the media time only, and the receiver uses it to show the picture together with the right sound. The send time decides the latency, and whether the stream obeys the timing rules of ST 2110-21.

For video the two times are never equal. ST 2110-21 spreads a frame over its frame time: the first packet leaves 0.62 ms after the media time, and the last one 16.63 ms after it.
Today the default RTP timestamp of video is made from the send time, and that of captions from the media time. So a picture and its captions carry different numbers.

![One frame has a media time, which gives the RTP timestamp, and a send time, 0.62 ms later, at which the first packet leaves](../png/session_api/two_times.svg)

With the flag `MTL_SESSION_FLAG_MEDIA_TIME`, the program writes the media time into `frame->media_time`, and MTL calculates the rest. Without the flag, MTL chooses the time itself, as in the first program.
Frames of video can start only at fixed moments, one frame time apart, counted from the epoch. This document calls them **frame starts**. The media time of a picture is a frame start.
All times are in ns on the clock of MTL, which `mtl_ptp_read_time()` reads. With PTP, the protocol that sets the clocks of a plant to the same time, that clock shows **TAI**. TAI counts from the **epoch**, 1970-01-01 00:00:00 TAI, and has no leap seconds.

### 8. Audio, video and captions in sync

A receiver aligns streams by their timestamps. Streams are therefore in sync when their media times come from the same start. Nothing has to be started together, and the sessions do not know about each other.
The start must be a moment at which a video frame and an audio sample begin together. At 59.94 frames per second a frame lasts 800.8 samples, so most frames begin in the middle of a sample. `st_common_start()` finds the next moment at which both begin. The media time of everything else is the start plus its position in the programme.

```c
/* once, for all sessions: at least 100 ms from now, to have the first frames ready */
uint64_t start = st_common_start(ST_FPS_P59_94, mtl_ptp_read_time(mt) + 100000000);

/* video frame number i, and the captions that belong to it */
uint64_t time = start + st_frame_media_time(ST_FPS_P59_94, i);
video_frame->media_time = time;
captions_frame->media_time = time;

/* the audio frame that begins with sample number n of the programme */
audio_frame->media_time = start + st_sample_media_time(48000, n);
```

Captions get the same media time as their video frame, so they carry the same RTP timestamp. A receiver finds the captions of a picture by comparing the two.

![Video, captions and audio get their media times from one common start, and a frame and a sample meet again every five frames](../png/session_api/common_start.svg)

Always calculate the time from the frame number, as above. A frame lasts 16,683.33 µs. A program that adds 16,683 µs for every frame is wrong by 1.7 s after one day.

For sync with other devices, the clock of MTL must show real TAI. Use PTP, or give `mtl_init()` a time function of your own. Without either, MTL today reads the system clock, which is UTC and therefore 37 s behind TAI. Sessions on one computer still agree with each other, but not with the rest of the plant.

### 9. File or camera

A frame from a file exists before its media time, so MTL can send it at once. A frame from a camera does not. The media time is the moment the picture begins, and the last line is ready only one frame time later.

`config.min_tx_delay_ns` tells MTL about this. It means: send no earlier than this long after the media time. MTL then takes the first frame start that is late enough. The RTP timestamp does not change, because it comes from the media time.

![The same media time with a delay of zero, one and two frames: the frame leaves later, and its RTP timestamp stays the same](../png/session_api/file_or_camera.svg)

| Content | `min_tx_delay_ns` | Result |
|---|---|---|
| from a file, or drawn ahead of time | 0 | the shortest latency |
| from a camera, sent as it is | one frame time | the frame must be with MTL 0.12 ms after the last line is ready |
| from a camera, with processing | two frame times | about one frame time for the processing |

Why 0.12 ms? The first packet is due 0.62 ms after the frame start, and MTL needs about 0.5 ms before it to prepare the network card. A camera program with any work to do should take two frame times.
Give the captions and the audio the same delay as the video. They would stay in sync without it, but the receiver would have to store the early streams until the video arrives.

### 10. A late frame

The packets of a video frame fill 16.02 ms of its 16.68 ms. There is almost no gap before the next frame. A late frame that is sent anyway is still on the wire when the next one should start. If frame 1 starts 5 ms late, its packets and those of frame 2 overlap by 4.33 ms.

With `MEDIA_TIME` the rule is: a late frame is not sent, and the next frame goes out on time. The receiver misses one picture and can repeat the one before. The stream itself stays correct. The same rule holds for audio and captions, which would otherwise come after the picture they belong to.

![Today a frame that is 5 ms late overlaps the next one; with a media time it is not sent, and the next frame is on time](../png/session_api/late_frame.svg)

The result tells the program: the outcome is "late", and the margin says by how much. A program that is behind by several frames should not put them all. It asks `st_frame_index_at()` which frame is next, and continues there.
Without `MEDIA_TIME` a frame has no time that it could miss. It takes the next free frame start. The receiver sees a gap of one frame, and everything after it is one frame later. The result says "sent"; the gap shows as a step of two frame times between two values of `result.start_time`.

### 11. Waiting, stopping, failing

**A wait has an end.** Every **wait**, which is a call that takes a timeout, says how long it may last: 0 for "do not wait", `UINT64_MAX` for "no limit". Its return value says why it ended. `-ETIMEDOUT` means try again, `-ECANCELED` means that somebody asked you to stop, `-EIO` means that the session has failed.

**Stopping.** To stop a thread that waits, another thread calls `mtl_session_interrupt(session, true)`. The get call then returns `-ECANCELED`, now and later, until the interrupt is switched off. It does so even if a frame is free, so a busy loop stops as well. An interrupt that comes just before the wait is not missed. Results that are left can still be read.

**Sending the rest.** `mtl_session_free()` drops what is still queued. To send it first, call `mtl_session_drain()` before. It also has a timeout, and frames that are left when it runs out are flushed. An interrupt does not end a drain.
So a program that sends stops in this order:

```c
/* another thread: */
mtl_session_interrupt(session, true);

/* the sending thread, after get returned -ECANCELED and it has put its last frame: */
mtl_session_drain(session, 1000000000);
read_results(session); /* with RESULTS: every frame now has its outcome */
mtl_session_free(session);
```

**One thread for many sessions.** `mtl_session_get_event_fd()` gives a file descriptor for `poll()` or `epoll`. It becomes readable when there may be a new frame or result, or when an update is done, and it stays readable while the session is interrupted or failed. One thread can then serve several sessions, a socket and a timer.

**Failing.** `mtl_session_get_status()` tells whether a session is running, recovering, stopped or failed. A recovering session has a problem with the link or a queue, and MTL works on it; keep going. A failed session does not come back; free it and create a new one. If create itself fails, `mtl_last_error()` gives the reason as text.

**No callbacks.** MTL runs its packet work in **tasklets**, small functions on a CPU core reserved for them. Today a callback of the program runs there too, and a slow one delays the packets of every session on that core. In the goal no session has a callback, so your code cannot disturb the timing. The only exception is the time function that you may give to `mtl_init()`.

### 12. Memory

By default MTL owns the memory of the frames. The program draws straight into it, and there is nothing to set up. Own memory pays off when the picture already exists somewhere else, for example in a buffer of a graphics or media framework. There are three ways.

![Three ways to use memory: copy into MTL's frame, give MTL your own memory, or work inside MTL's frame](../png/session_api/memory.svg)

**Copy into MTL's frame.** This always works. It costs one copy of the picture.

**Give MTL your memory.** Make the memory known once with `mtl_dma_map()`, so that the network card can read it. Then there are two choices.
For a fixed set of buffers, put them into `config.ext_frames`, and the get call gives you your own buffers. For a buffer that changes with every frame, set the flag `MTL_SESSION_FLAG_EXT_FRAME`. Get a frame as usual, but put it with `mtl_session_put_ext_frame()`: MTL then sends your buffer instead.
The buffer is MTL's until the result of the frame arrives, whatever the outcome is, so switch the results on. See [samples/your_memory.c](sketch/samples/your_memory.c).

**Work inside MTL's frame.** A decoder can write its picture straight into the frame. A receiver can hand the frame on to a framework, and put it back when the framework is done, from any thread and in any order. Set `config.frame_count` high enough for the frames that are under way.

If your format in memory differs from the one on the network, MTL converts, and that is a copy as well. For a video sender, `mtl_session_get_info()` tells whether the network card reads the frame memory directly. With `MTL_SESSION_FLAG_ZERO_COPY`, create fails if it cannot.
A receiver has no such choice: MTL always copies the packets into the frame, because they arrive with headers and in any order.

### 13. Changing a running session

A session can get a new address while it runs, for example when an operator switches a receiver to another camera. `mtl_session_update()` changes the addresses and ports, and switches single legs on or off. The change takes effect on all legs at the same frame boundary, or not at all.

![An update moves both legs at the same frame boundary; today the legs move one by one, with a gap in between](../png/session_api/live_update.svg)

Today the legs change one after the other. If the second one fails, the first has already moved. For a sender to a unicast address, the stream can also stop for up to 60 s while MTL looks for the new receiver.

An update replaces all addresses and leg settings; a field that is 0 is not "as before". So take the present values, change what you want, and pass them on.

```c
struct st_session_info info;
mtl_session_get_info(session, &info, sizeof(info));
struct st_session_update update = info.active;
inet_pton(AF_INET, "239.168.85.30", update.ip[0]); /* leg 0 */
inet_pton(AF_INET, "239.168.86.30", update.ip[1]); /* leg 1 */
update.when = 0;                                   /* now: from the next frame */
int ret = mtl_session_update(session, &update);
```

`when` can also give the media time of the first frame that uses the new addresses. If no frame comes, for example because the old camera is dead, the change takes effect when the clock passes that time. Frames that you have put before keep the old address. A new update replaces one that still waits.
`mtl_session_get_status()` tells which update is in use. See [samples/switch_live.c](sketch/samples/switch_live.c).
If no leg is enabled, the session is stopped. A session created with `MTL_SESSION_FLAG_STOPPED` waits for its first update, so a receiver can be prepared without joining its multicast group.
An update does not change the format. For another resolution or frame rate, free the session and create a new one.

### 14. What is not part of it

| Topic | Why not | Where it goes |
|---|---|---|
| Your own RTP packets, ST 2022-6 | needs packets, not frames | the session-level API, which stays for experts |
| Lines of a video frame before it is complete (slices), audio in pieces of any size | useful for one kind of media only | `st20p_tx_put_lines()` and `st30p_tx_write()`, [evolution.md](evolution.md), step 7 |
| SDP | a text format, not transport | your program; `mtl_session_get_info()` gives the values. MTL writes it for IPMX only, chapter 20 |
| NMOS | a control protocol, not transport | a separate program that uses update, status and info |
| Encrypted streams: HDCP, and the privacy protocol of IPMX | need keys, and work on every packet | the session-level API today, a call of its own later |
| User metadata in the packets of a video frame | an extension of MTL that no other receiver knows | stays in `st20p` |
| Containers, start and stop of the whole instance | concerns `mtl_init()`, not a session | separate work on the instance |
| Frame rates that are not in `enum st_fps` | no change to the model, one more field | later, when a user needs it |
| Memory of a GPU, detection of an unknown video format | exist for receiving in `st20p` | stay in `st20p` |

## Part 2: Details

The headers are the reference: [mtl_session.h](sketch/mtl_session.h) for the session, [st_pipeline_next.h](sketch/st_pipeline_next.h) for the result, status, info and update structs and the time helpers, and [mtl_session_ipmx.h](sketch/mtl_session_ipmx.h) for IPMX.

### 15. The rules

These rules hold for every call that starts with `mtl_session_`.

1. The return value is 0 or a negative errno value.
2. Every wait has a timeout in ns, and 0 means "do not wait".
3. Between get and put the frame is yours. Otherwise it is MTL's.
4. Every TX frame you put has exactly one outcome. A frame given back with `mtl_session_put_frame_abort()` has none.
5. Every time is in ns on the clock of MTL. With PTP that is TAI. Without PTP it is good inside this computer only.
6. No session has a callback.
7. A call works from any thread, and two threads may use one session at the same time.
8. `mtl_session_free()` is the exception to rule 7. Call it last, when no other thread uses the session and every frame is put back. While you still hold a frame it returns `-EBUSY` and changes nothing.

Two more rules hold for the structs. A field that is 0 means the default. The configuration and the update contain their size, and the calls that fill a struct take it as an argument. A later MTL can therefore add fields to them, and a program built before still works.

### 16. The calls

The last column names the step of [evolution.md](evolution.md) that brings the function to the four pipelines. Step 10 then gives it the name in the first column.

| Goal | Today in st20p | Step |
|---|---|---|
| `mtl_session_create()` | `st20p_tx_create()`, `st20p_rx_create()`; NULL on failure | exists; the reason, `mtl_last_error()`: 3 |
| `mtl_session_free()` | `st20p_tx_free()`, `st20p_rx_free()` | exists; `-EBUSY`: 10 |
| `mtl_session_get_frame()` | `st20p_tx_get_frame()` with `BLOCK_GET`, and `st20p_tx_set_block_timeout()` | 4 |
| `mtl_session_put_frame()` | `st20p_tx_put_frame()`, `st20p_rx_put_frame()` | exists; from any thread: 8 |
| `mtl_session_put_frame_abort()` | `st20p_tx_put_frame_abort()` | exists |
| `mtl_session_put_ext_frame()` | `st20p_tx_put_ext_frame()`, where you calculate the IO address yourself | exists; with a result: 5; without the IO address: 8 |
| `mtl_session_get_result()` | callbacks `notify_frame_done`, `notify_frame_late` | 5 |
| `mtl_session_interrupt()` | `st20p_tx_wake_block()`, which ends one wait | 4 |
| `mtl_session_get_event_fd()` | none; callback `notify_frame_available` | 4 |
| `mtl_session_get_status()` | none; callback `notify_event` | 4 |
| `mtl_session_drain()` | none; free waits a fixed time | 9 |
| `mtl_session_update()` | `st20p_tx_update_destination()`, `st20p_rx_update_source()` | 9 |
| `mtl_session_get_info()` | none; parts are in the log | 9 |

### 17. Configuration by media

Every session needs `dir`, `media`, `num_leg`, `payload_type` and, per leg, `port`, `ip` and `udp_port`. The rest depends on the media.

| `media` | Standard | Fill in | One frame is | Content in the frame |
|---|---|---|---|---|
| `MTL_SESSION_VIDEO` | ST 2110-20 | `video` | a picture, or a field if `interlaced` | `addr[]` and `linesize[]` per plane |
| `MTL_SESSION_COMPRESSED` | ST 2110-22 | `video`, `codec` | a picture, or a field | pixels, or the compressed data if `frame_fmt` is a codestream format; then set `data_size` |
| `MTL_SESSION_AUDIO` | ST 2110-30 | `audio` | `frame_size` bytes, whole packets, 10 ms by default | samples of all channels in `addr[0]`, `data_size` bytes |
| `MTL_SESSION_ANC` | ST 2110-40 | `anc` | all ANC packets of one picture or field | one `anc_meta` entry per ANC packet, data in `addr[0]` |
| `MTL_SESSION_FASTMETA` | ST 2110-41 | `anc` | the metadata of one picture or field | `data_size` bytes in `addr[0]` |

For interlaced video, `fps` counts fields and `height` is that of the whole picture. A sender sets `second_field` to true for the odd fields; `st_common_start()` always finds an even one, a first field.
The flags are the same for all media. The last four are for video.

| Flag | Direction | With the flag | Without it |
|---|---|---|---|
| `MTL_SESSION_FLAG_MEDIA_TIME` | TX | you set `frame->media_time`; late frames are not sent | each frame takes the next free frame start |
| `MTL_SESSION_FLAG_RESULTS` | TX | each frame gives one result to read | the outcomes are only counted |
| `MTL_SESSION_FLAG_INCOMPLETE` | RX | frames with lost packets are delivered too | only complete frames are delivered |
| `MTL_SESSION_FLAG_EXT_FRAME` | TX | you put every frame with `mtl_session_put_ext_frame()`; needs `RESULTS` | MTL gives you the memory |
| `MTL_SESSION_FLAG_STOPPED` | both | the session starts with an update | the session starts at create |
| `MTL_SESSION_FLAG_ZERO_COPY` | TX | create fails if the network card cannot read the frame memory | MTL copies when it must |
| `MTL_SESSION_FLAG_TIMING_PARSER` | RX | MTL measures the packet timing of the sender | not measured |
| `MTL_SESSION_FLAG_IPMX` | both | an IPMX session, chapter 20 | plain ST 2110 |
| `MTL_SESSION_FLAG_MEDIACLK_SENDER` | TX | the source has a clock of its own, chapter 20; needs `IPMX` and `MEDIA_TIME` | frames start at MTL's frame starts |

More fields have a default that is right for most programs: `frame_count` (0: chosen for the media), `ssrc` (0: chosen by MTL for TX, any for RX), `leg[].source_ip` (0: any sender of the group), `video.pacing` (0: narrow), `video.packing` (0: block packing) and `video.linesize` (0: no gap between the lines).

### 18. Return codes, and what to do

| Code | From | Meaning | What to do |
|---|---|---|---|
| `-ETIMEDOUT` | get frame, get result | nothing in time; after a timeout of 0 this is normal | try again |
| `-ETIMEDOUT` | drain | the time is over, and the rest is flushed | read the results, free the session |
| `-ENOBUFS` | get frame, TX with `RESULTS` | no frame is free, and a result waits to be read | read the results in this thread, then try again |
| `-ECANCELED` | get frame, get result | the session is interrupted; for get result also: no result is left | leave the loop, or switch the interrupt off |
| `-EIO` | get frame, get result, drain | the session has failed; for get result also: no result is left | free it, and create a new one |
| `-EBUSY` | free | you still hold a frame | put it back, then free again |
| `-EINVAL` | put | not your frame, or a field is wrong | the frame is still yours: correct it, or abort it |
| `-ERANGE` | put, with `MEDIA_TIME` | the send time is more than 1 s ahead | the frame is still yours: put it later |
| another negative value | create, update | the arguments are wrong, or a resource is missing | after create, print `mtl_last_error()` |

A loop that handles 0, `-ETIMEDOUT`, `-ENOBUFS` and "everything else ends the loop" is correct for every session.

### 19. Time arithmetic

A frame rate is a fraction *num/den*: 59.94 is 60000/1001. The **frame index** *k* counts frames from the epoch (fields, if the video is interlaced). Two programs that agree on the time also agree on *k*, without talking to each other.

| Value | Formula | Helper |
|---|---|---|
| media time of frame *k*, ns | floor(*k* · 10⁹ · *den* / *num*) | `st_frame_media_time()` |
| first frame at or after a time | the smallest *k* whose media time is not before it | `st_frame_index_at()` |
| media time of audio sample *s*, ns | floor(*s* · 10⁹ / *rate*) | `st_sample_media_time()` |
| RTP timestamp, video and ANC | floor(*k* · *den* · 90000 / *num*) mod 2³² | MTL does it |
| RTP timestamp, audio | *s* mod 2³² | MTL does it |
| common start | the next multiple of the step below | `st_common_start()` |

The RTP timestamp comes from *k*, not from the rounded ns value. MTL finds *k* as the frame whose media time is nearest to the time you give. At 59.94 the steps of the RTP timestamp alternate between 1501 and 1502.
A common start is a whole number of ns, of frames and of samples at 48 and 96 kHz. Its step is 500.5 ms for the rates with *den* = 1001, 200 ms for 25, 50 and 100 fps, and 500 ms for all others.
Because the start fits all three grids, `start + st_frame_media_time(fps, i)` is exactly the media time of the *i*-th frame after it, and the same holds for samples.

**Example.** It is 2026-12-29 00:00:00 UTC, which is 1798502437 s TAI. The program asks for a start at least 100 ms ahead and gets 1798502437.231500000 s. This is frame index 107,802,343,890 and sample 86,328,116,987,112.

| Frame | After the start | `media_time` (ns) | RTP, video and captions | Begins in audio sample | RTP of that sample |
|---|---|---|---|---|---|
| 0 | 0 | 1798502437231500000 | 786866483 | 0, exactly | 3569304808 |
| 1 | 16.683 ms | 1798502437248183333 | 786867984 | 800 | 3569305608 |
| 2 | 33.367 ms | 1798502437264866666 | 786869486 | 1601 | 3569306409 |
| 5 | 83.417 ms | 1798502437314916666 | 786873990 | 4004, exactly | 3569308812 |

**When a frame is sent.** Take the media time *M* of frame *k*. MTL looks for the first frame start that is not before *M* + `min_tx_delay_ns`, with a tolerance of 1 ns because the values are rounded down. With a delay of one frame time this is *k* + 1. The frame is sent from there and keeps the RTP timestamp of *k*.
The first packet of a video frame leaves 618.2 µs after the frame start. The receiver of ST 2110-21 starts to read at 637.7 µs, and MTL sends 5 packets of 3.892 µs ahead of it. MTL needs the frame 498 µs before the first packet, to prepare the network card ([RL pacing](../performance/rl_pacing.md) explains why). The last possible moment is therefore 0.12 ms after the frame start.
The first packet of audio is due at the media time of its first sample, plus the delay. Captions are due at the frame start. `mtl_session_get_info()` gives the two numbers for your format as `start_offset_ns` and `handover_lead_ns`.

**When a frame is received.** An RTP timestamp has 32 bits, so it starts again at 0 every 13 hours for video. MTL uses the time of arrival to find the right round, and then calculates `media_time` and `media_index`. The clock of the receiver may be wrong by up to 6 hours without harm. But if the clock of the sender is wrong, `media_time` is wrong by the same amount, because it is the sender's time.
Use `media_index` as it is, and do not calculate it from `rtp_timestamp`. That number is rounded, so a division gives the frame before in half of the cases at 59.94.

### 20. IPMX

**IPMX** (VSF TR-10) is ST 2110 for conference rooms, screens and computers. The media packets are the same. Two things are new for a program.

**The clock.** IPMX does not need PTP, and a source such as an HDMI input may have a clock of its own. So a timestamp alone does not say when a picture was taken. An IPMX sender adds a **Sender Report**, a small packet before each frame, on the next UDP port. It says "RTP timestamp *x* was at time *y* on my clock". A receiver uses it to align audio and video of one sender.

![The Sender Report before each frame ties its RTP timestamp to the clock of the sender, also when the source has a clock of its own](../png/session_api/ipmx_clocks.svg)

**The description.** The SDP must say the same as the reports, so MTL writes both.

The flag `MTL_SESSION_FLAG_IPMX` switches this on. MTL then sends the reports, and create refuses what IPMX forbids, for example an odd UDP port. The loop stays as it is. Six more calls have a header of their own, [mtl_session_ipmx.h](sketch/mtl_session_ipmx.h).

| You want | Sender | Receiver |
|---|---|---|
| the SDP, to publish it | `mtl_session_get_ipmx_sdp()` | |
| what the reports say | `mtl_session_get_ipmx_info()` | `mtl_session_get_ipmx_sr_info()` |
| to know whether the packet timing is good | | `mtl_session_get_ipmx_tp_stat()`, with the flag `TIMING_PARSER` |
| to run PTP yourself | `mtl_session_set_ipmx_ts_refclk()` | |
| to continue the stream of an earlier session | `mtl_session_set_ipmx_block_version()` | |

**A source with its own clock.** MTL lets frames begin only at its own frame starts. A source that is 50 ppm faster has one frame too many every 5.6 minutes, and it would be lost. With `MTL_SESSION_FLAG_MEDIACLK_SENDER`, `media_time` is the moment the source began the frame, read on MTL's clock. MTL sends the frame `min_tx_delay_ns` later and does not move it to a frame start.

**A receiver without PTP.** Do not use `media_time` to align streams, because the sender's clock is not yours. `st_sender_media_time()` calculates the time on the sender's clock from the last report.

```c
struct ipmx_rx_sr_info sr;
if (mtl_session_get_ipmx_sr_info(session, MTL_SESSION_PORT_P, &sr, sizeof(sr)) == 0)
  time = st_sender_media_time(sr.ptp_sec * ST_NS_PER_S + sr.ptp_ns, sr.rtp_timestamp,
                              frame->rtp_timestamp, 90000); /* audio: 48000 */
```

The packets, the reports and the SDP come from pull request [#1953](https://github.com/OpenVisualCloud/Media-Transport-Library/pull/1953), which covers progressive video and JPEG XS. Audio, ancillary data and sources with their own clock are not in it.

### 21. Ideas left out, and why

Each of these ideas solves a real problem. Each has a smaller answer that is enough for the programs we know.

| Idea | What it would give | Why it is left out | What does the job |
|---|---|---|---|
| Numbered tokens instead of pointers for frames and sessions | a call with an old frame or session fails safely | every program that keeps a pointer changes. With pointers most of these mistakes are caught, but a second put is not if the frame has been handed out again meanwhile | pointers, checks in put, and `-EBUSY` from free |
| Separate queue objects for results and events | one thread reads the news of many sessions | a second set of calls and rules for what `epoll` already does | a file descriptor per session |
| A result list beside the frames | a frame can be used again before its result is read | a second store for each session, with its own rules for when it is full | the result stays with the frame; add one frame if needed |
| Several media modes (next time, index, instant, own clock) | the program gives a frame number or a time, as it likes | an index becomes a time with one helper | with or without `MEDIA_TIME`; one more flag for IPMX |
| Groups of sessions that start together | one start call for video, audio and captions | sync needs the same start value, not the same start call | `st_common_start()`, also between processes |
| A choice of rules for late frames | send late, move or drop | sending late breaks the next frame | one rule with `MEDIA_TIME`, one without |
| Packets as a further kind of frame | RTP packets through the same calls | the frame calls get many fields that frame users never need | the session-level API |
| Memory objects with layouts and holds | one path for all memory, forwarding without a copy | many calls for cases that few programs have | `mtl_dma_map()`, `ext_frames`, `mtl_session_put_ext_frame()` |
| An own set of error numbers | the same numbers on every system | programs already use errno | errno, and a text from `mtl_last_error()` |
| A symbol version for each release step | old and new binaries in one library file | heavy work at every release | a library version number, and structs with a size |
