# One Session API for ST 2110

The Media Transport Library (MTL) sends and receives ST 2110 media over IP. This document describes the goal for its API: one small set of calls for video, compressed video, audio, ancillary data and fast metadata.
A program takes a frame, fills or reads it, and gives it back, as it does with MTL today. It can also work on slices, the lines of a frame that are ready first. New are clear answers to the questions a live program asks.

This is a design, and MTL does not contain it yet. The present tense describes the goal, and the word "today" marks what MTL does now. The headers in [sketch/](sketch/) compile. Prototypes tested the riskiest parts; [evolution.md](evolution.md) tells what they showed.

Part 1, [The idea](#part-1-the-idea), is for everyone who writes a program with MTL, and is complete without Part 2. It needs no knowledge of MTL. Part 2, [Details](#part-2-details), is for looking things up.
The way from today's API to this goal is in [From Today's Pipelines to the Session API](evolution.md), and [porting.md](porting.md) helps to move a program. Every number is for 1080p59.94, 4:2:2 10-bit, paced by the network card, unless a format is named.

## Part 1: The idea

### 1. Three questions MTL cannot answer today

**Did my frame go out on time?** Today MTL tells the program when a frame is done. Done means that the program can use the memory again. A frame that left almost one frame time late is reported as complete. So is a frame that was lost because the network cable was pulled.

**How do I keep audio, video and captions in sync?** Today it is possible, but each kind of media needs another set of flags, and the program must calculate the times itself. With the default flags, the video and the captions of the same frame carry different timestamps.

**Why did this call return nothing?** Today a call that finds no frame returns NULL. NULL can mean "try again", "you asked me to stop" or "this session is dead". The program cannot tell which, so it cannot react correctly.

The goal answers each question with one small addition. A program that does not ask the question does not see the addition.

### 2. What is good and stays, what is missing

Today's API for whole frames is the **pipeline API**: `st20p` for video, `st22p` for compressed video, `st30p` for audio and `st40p` for ancillary data. All four work the same way. A program gets a frame, fills or reads it, and puts it back. MTL does the packets, the timing on the wire and the conversion of pixel formats. This model is good, and it stays.

What is missing are single features in single places. Compressed video has no statistics. No pipeline can send or receive a video frame in slices. Audio and ancillary data cannot report that a session has failed. Fast metadata has no pipeline.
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
| Get a frame, fill it, put it | the same, called acquire and submit |
| Get a frame, read it, put it | the same, called acquire and release |
| A call that blocks until there is a frame | the same; the longest wait is now an argument of the call |
| Frame fields `addr`, `linesize`, `data_size`, `status`, `pkts_recv`, `opaque` | the same; `receive_timestamp` is now `receive_time`, and `timestamp` is `media_time`, always in ns |
| Enums such as `st_fps`, `st_frame_fmt`, `st20_fmt` | the same |
| 0 for success, a negative errno value for an error | the same, now also for create and acquire, which return NULL today |
| Callbacks | none; what they told you, you now read with a call |
| New: one result per frame you send | optional, chapter 6 |
| New: one time for the timestamp and for sending | optional, chapters 7 to 10 |
| New: slices, for less latency | optional, chapter 12 |
| New: a clean stop, a descriptor for `poll()`, a state | optional, chapter 11 |

The words changed because "put" means two things today: "send this" when sending, and "I am done" when receiving. The new words are common in other APIs: **acquire** a frame, **submit** it for sending, **release** it when done. The pipelines keep get and put. One release has both APIs, so there is time to move a program ([evolution.md](evolution.md#17-one-release-with-both-apis)).

### 4. The first sender and receiver

A program that sends does three things in a loop. It acquires an empty frame from MTL, draws into it, and submits it. MTL sends the frame at the next free moment of its frame rate. A program that receives does the same with full frames.

![A frame goes round: it is free, then yours, then MTL's, and free again; sending and receiving differ only in who fills it](../png/session_api/ownership.svg)

This is a complete sender. `mt` is the MTL instance: `mtl_init()` opens the network ports once per program, as today. With the flag `MTL_FLAG_DEV_AUTO_START_STOP` it also starts them; without it, call `mtl_start()`.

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
  while (mtl_session_acquire_frame(session, &frame, UINT64_MAX) == 0) {
    draw(frame->addr[0], frame->linesize[0]);
    mtl_session_submit_frame(session, frame);
  }
  return mtl_session_free(session);
}
```

| Call | What it does |
|---|---|
| `mtl_session_config_init()` | sets every field to 0, which means "the default" |
| `mtl_session_create()` | reserves the memory and the network queues and starts the session |
| `mtl_session_acquire_frame()` | gives you an empty frame; if all are in use, it waits until one is free |
| `mtl_session_submit_frame()` | gives the frame to MTL, which sends it; the call does not wait for that |
| `mtl_session_free()` | ends the session and gives everything back |

The loop needs no timer. MTL sends 59.94 frames per second, so frames get free at that rate, and the acquire call waits in between. The loop ends when another thread calls `mtl_session_stop()`. The last frames, which are still queued then, are dropped. Chapter 11 shows how to send them first.
To stay short, the examples in this part do not check every return value. The programs in [sketch/samples/](sketch/samples/) do.

A receiver has the same configuration with `config.dir = MTL_SESSION_RX`. Here `ip` is the multicast group to join, or the address of the sender. Its loop waits at most 100 ms, so that it notices when the sender is gone.

```c
for (;;) {
  int ret = mtl_session_acquire_frame(session, &frame, 100000000); /* ns */
  if (ret == -ETIMEDOUT) {
    show_no_signal();
    continue;
  }
  if (ret < 0) break;
  show(frame->addr[0], frame->linesize[0]);
  mtl_session_release_frame(session, frame);
}
```

By default a receiver gets only complete frames. With `MTL_SESSION_FLAG_INCOMPLETE` it also gets frames with lost packets. Their `frame->status` is `ST_FRAME_STATUS_CORRUPTED`. Where packets are missing, a video frame still holds parts of an older picture.
To try a program without a network card, use the port name `kernel:lo`. It sends to the same computer, but shows nothing about the packet timing.

These two programs are the whole model. Everything else is added to them, one thing at a time and in any order.

| You want | Add this to the first program | Chapter |
|---|---|---|
| to know whether each frame was sent on time | the flag `RESULTS`, and a call that reads the results | 6 |
| audio, video and captions in sync | the flag `MEDIA_TIME`, and one line per frame | 7 to 10 |
| less latency than one frame | the flag `SLICES`, and one call per group of lines | 12 |
| a second network path | `config.leg[1]`, and `num_leg = 2`; the loop does not change | 3 |
| to send from your own memory | an array of buffers in the configuration, or another submit call | 13 |
| to send or receive IPMX | the flag `IPMX`; the loop does not change | 21 |

Complete programs with error handling are [samples/tx_video_3_goal.c](sketch/samples/tx_video_3_goal.c) and [samples/rx_video.c](sketch/samples/rx_video.c).

### 5. Whose frame is it

At any moment a frame belongs to one side. After **acquire** it is **yours**: you read and write it, and MTL does not touch it. After **submit** or **release** it is **MTL's**: MTL sends it or fills it, and you do not touch it. No lock is needed, because the two sides never use the frame at the same time. Only with slices they share it, line by line (chapter 12).
Four rules follow.

- You can hold several frames at once. Frames that you hold are missing in MTL's supply. If a receiving program holds all of them, MTL has nowhere to put the next picture and drops it.
- A receiver that only wants the newest picture acquires with timeout 0 until nothing is left, and releases all but the last.
- You can submit or release a frame from another thread than the one that acquired it.
- If a submit call fails, the frame is still yours. Give it back unused with `mtl_session_release_frame()`.

### 6. One result per frame

A sending program can ask what happened to each frame. With the flag `MTL_SESSION_FLAG_RESULTS`, every frame that you submit gives exactly one **result**. The result contains the **outcome**, one of four words.

| Outcome | What happened | What to do |
|---|---|---|
| sent | MTL is done with the frame and knows of no loss | nothing |
| late | the frame came too late and was not sent | hand over earlier, or do less work per frame |
| flushed | a drain ran out of time before the frame was sent | nothing, or allow a longer drain (chapter 11) |
| failed | packets of the frame may be lost: the link, the queue, the codec or the content is bad | look at the state of the session (chapter 11) |

The result also contains the **margin**, the time that the program had to spare. Each frame has a last moment at which MTL must find it, to send it on time. A margin of +3 ms means that MTL found the frame 3 ms before that moment. A margin of -5 ms means that it came 5 ms too late.
A frame is also late if there was already one for the same moment; its margin can then be positive.
Watch the margin, not only the outcome. When it shrinks from frame to frame, the program is getting slower, and you see it before the first frame is lost.

![Four frames on a time axis: two are sent, one with a small margin, one is late and one fails, and each gives one result](../png/session_api/outcomes.svg)

In the first program, set `config.flags = MTL_SESSION_FLAG_RESULTS` and read the results at the top of the loop.

```c
for (;;) {
  struct st_tx_result result;
  while (mtl_session_get_result(session, &result, sizeof(result), 0) == 0)
    log_frame(result.seq, result.outcome, result.margin_ns);

  int ret = mtl_session_acquire_frame(session, &frame, UINT64_MAX);
  if (ret == -ENOBUFS) continue; /* no frame is free, but a result waits */
  if (ret < 0) break;
  draw(frame->addr[0], frame->linesize[0]);
  mtl_session_submit_frame(session, frame);
}
```

MTL keeps the result together with the frame, and uses the frame again only after you have read the result. No result can get lost. The price is that a program that never reads its results runs out of frames. The acquire call then returns `-ENOBUFS` instead of waiting for ever: no frame is free, and at least one result is unread.
Results do not always come in the order in which you submit, because a late frame ends while the one before it is still being sent. `result.seq` counts your frames. To find your own data again, set `frame->opaque` to a pointer of yours before you submit the frame. It comes back in the result.
With two legs it is enough if one leg sends. Only at the moment a leg fails, MTL throws away what waits for both, and these frames are "failed".
"Sent" is not a measurement on the wire. MTL knows that it handed over the packets, and not what a switch did to them later. For compressed video, audio and captions it means that the packets are built and on their way to the network card.
The last video frame before a pause gives its result only with the next frame, because the network card reports late. At the end of a stream, drain takes care of it (chapter 11).

### 7. Two times of one frame

Each packet carries an **RTP timestamp**, a number that tells the receiver which moment the content belongs to. To make it, and to send at the right moment, MTL needs two times for every frame. The **media time** is the moment the content belongs to: when the camera took the picture, or the frame's position in a programme.
The **send time** is the moment at which the first packet is due on the wire.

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
Streams in several processes need the same start value, so calculate it once and pass it on.

**Is the clock right?** Take the common start only when the clock is ready. With MTL's own PTP client, wait until the function `ptp_sync_notify` that you give to `mtl_init()` has reported a `delta` below 100 ns ten times in a row.
With `ptp4l` and `phc2sys` on the computer, give `mtl_init()` a function that reads `CLOCK_TAI`, and check with `adjtimex()` that the TAI offset is set. Without it this clock shows UTC too.
If the clock jumps while you send, all frames are suddenly late by the same large amount, or go out at once. Take a new common start then.

**On the receiving side,** show everything at its media time plus one fixed delay, the same for all streams. The delay must be longer than the slowest stream needs, for example two frame times. Chapter 20 tells which audio sample belongs to a picture.

Submit a frame at most 1 s before it is due. As today, MTL sends a video frame that comes earlier at once.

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

Where the media time comes from depends on the program.

| Your program | Media time |
|---|---|
| plays a file | the common start plus the position in the file |
| sends a camera or a sound card | `st_frame_index_follow()` gives the frame number for the time of each picture. The times jitter, and without it two pictures could get the same moment. Call it once per picture, for video and captions together |
| is a sink of a framework, with times on another clock | the time on MTL's clock plus one latency, the same for all streams, see [samples/live_sink.c](sketch/samples/live_sink.c) |
| receives, changes and sends a picture | copy it from the received frame. The delay is that of the input plus your work. The picture stays in sync with sound that goes another way |

Test tools such as EBU LIST expect the first packet within 1 ms of the RTP timestamp, and mark a camera with a delay. For a camera the larger value is right.

### 10. A late frame

The packets of a video frame fill 16.02 ms of its 16.68 ms. There is almost no gap before the next frame. A late frame that is sent anyway is still on the wire when the next one should start. If frame 1 starts 5 ms late, its packets and those of frame 2 overlap by 4.33 ms.

With `MEDIA_TIME` the rule is: a late frame is not sent, and the next frame goes out on time. The receiver misses one picture and can repeat the one before. The stream itself stays correct. The same rule holds for audio and captions, which would otherwise come after the picture they belong to.

![Today a frame that is 5 ms late overlaps the next one; with a media time it is not sent, and the next frame is on time](../png/session_api/late_frame.svg)

The result tells the program: the outcome is "late", and the margin says by how much. A program that is behind by several frames should not submit them all. It asks `st_frame_index_at()` which frame is next, and continues there.
If you submit nothing, MTL sends nothing. To hold a picture, submit it again. For audio send silence, and for captions an empty frame.
Without `MEDIA_TIME` it is as today. A frame that comes a little too late is sent at once, and can overlap the next one. The result says "sent", and the margin is negative.
With slices a frame counts as late only when it begins a whole frame time late, because the lines of a live camera always come after the frame start.

### 11. Waiting, stopping, failing

**A wait has an end.** Every **wait**, which is a call that takes a timeout, says how long it may last: 0 for "do not wait", `UINT64_MAX` for "no limit". Its return value says why it ended. `-ETIMEDOUT` means try again, `-ECANCELED` means that somebody asked you to stop, `-EIO` means that the session has failed.

**Stopping.** Another thread calls `mtl_session_stop()`. The acquire call then returns `-ECANCELED`, now and later, until `mtl_session_start()`. It does so even if a frame is free, so a busy loop stops as well. A stop that comes just before the wait is not missed.
A sender goes on to send what is queued. A receiver drops what arrives, and stays in its multicast group.
Do not call stop from a signal handler: set a flag there, or read the signal with `signalfd()` in your `poll()` loop.

**A clean end.** `mtl_session_free()` drops what is still queued. To send it first, call `mtl_session_drain()`. It waits until MTL is done with every frame. When its timeout is over, MTL flushes the frames that it has not begun to send.
Always give it a timeout, for the case that the link is down.
The session can go on after a drain. So a player that jumps to another place calls it with timeout 0 to throw away what is queued.
So a program that sends ends in this order:

```c
/* another thread: */
mtl_session_stop(session);

/* the sending thread, after acquire returned -ECANCELED: */
mtl_session_drain(session, 1000000000);
read_results(session); /* with RESULTS */
mtl_session_free(session);
```

**One thread for many sessions.** `mtl_session_get_event_fd()` gives a file descriptor for `poll()` or `epoll`. It becomes readable when there may be a new frame or result, and it stays readable while the session is stopped or failed. One thread can then serve several sessions, a socket and a timer. It does not report a change of the link; ask for the status once a second.

**Failing.** `mtl_session_get_status()` tells whether a session is running, stopped, without a link, or failed. When the link is back, MTL goes on by itself. With two legs a session runs on when one link is down, but it has lost its protection. `link_up` in the status shows it.
A failed session does not come back; free it and create a new one. Today only video senders can tell that they have failed. If create itself fails, `mtl_last_error()` gives the reason as text.

**No callbacks.** MTL runs its packet work in **tasklets**, small functions on a CPU core reserved for them. Today a callback of the program runs there too, and a slow one delays the packets of every session on that core.
In the goal no session has a callback, and a tasklet takes no lock to hand over or report a frame. So your code cannot disturb the timing. The only exceptions are the two functions for the clock that you may give to `mtl_init()`.

### 12. Slices

A program that works on whole frames is always at least one frame behind: a camera needs a frame time to deliver the picture, and only then its first packet can leave. With **slices** a program works on the lines that are ready, while the rest of the frame is still on its way.

![With whole frames the packets wait until the picture is complete; with slices they follow the lines, and the receiver reads while the rest arrives](../png/session_api/slices.svg)

It is the same session and the same frame. Set the flag `MTL_SESSION_FLAG_SLICES`, and tell MTL how far you are.

```c
mtl_session_acquire_frame(session, &frame, UINT64_MAX);
for (uint32_t lines = 36; lines < 1080; lines += 36) {
  camera_wait(frame->addr[0], lines);                /* lines 0 to lines - 1 are here */
  mtl_session_submit_lines(session, frame, lines);   /* and may be sent */
}
camera_wait(frame->addr[0], 1080);
mtl_session_submit_frame(session, frame);            /* the rest too */
```

A receiver acquires the frame when its first lines are there, and waits for the next ones.

```c
mtl_session_acquire_frame(session, &frame, UINT64_MAX);
for (uint32_t lines = 36; lines <= 1080; lines += 36) {
  ret = mtl_session_wait_lines(session, frame, lines, 100000000);
  if (ret < 0) break; /* -ENODATA: packets were lost. -ETIMEDOUT: no signal */
  process(frame->addr[0], lines - 36, 36);
}
mtl_session_release_frame(session, frame);
```

In a test on an E810 and an E830 with a simulated camera, a line was at the receiver 0.6 ms after it was ready, instead of 17 to 33 ms with whole frames. The packets had the timing of whole frames, except about 1 frame in 100 that started late.

Three things are different from whole frames.

- **The first `submit_lines` starts the frame.** From then on it is sent to its end, with whatever is in the memory. You cannot take it back: release then does the same as submit. Its result tells about the first lines only.
- **Late lines are late packets.** MTL waits for them, and up to three frames after it are late too. Other sessions go on. Keep the groups small: the first one must be ready before the first packet is due, about 0.6 ms after the frame start. 36 of 1080 lines take a camera 0.53 ms. If the first group is later, every frame starts late.
- **A receiver gets a frame before anyone knows that it is complete.** So `wait_lines` can end with `-ENODATA`, and `frame->status` is final only after the last line. `slice_lines` in the configuration sets the steps in which MTL reports lines.

A session with the flag also takes whole frames. Slices work for uncompressed video, without conversion and in MTL's memory. Compressed video needs the whole picture before it can be sent. See [samples/slices.c](sketch/samples/slices.c).

### 13. Memory

By default MTL owns the memory of the frames. The program draws straight into it, and there is nothing to set up. Own memory pays off when the picture already exists somewhere else, for example in a buffer of a graphics or media framework. There are three ways.

![Three ways to use memory: copy into MTL's frame, give MTL your own memory, or work inside MTL's frame](../png/session_api/memory.svg)

**Copy into MTL's frame.** This always works. It costs one copy of the picture.

**Give MTL your memory.** Make the memory known once with `mtl_dma_map()`, so that the network card can read it. Then there are two choices.
For a fixed set of buffers, put them into `config.ext_frames`, and the acquire call gives you your own buffers. For a buffer that changes with every frame, set the flag `MTL_SESSION_FLAG_EXT_FRAME`. Acquire a frame as usual, but submit it with `mtl_session_submit_ext_frame()`: MTL then sends your buffer instead.
The buffer is MTL's until the result of the frame arrives, so switch the results on. After the result you can draw into it again. The buffer of the last frame before a pause is different: it is free after the next frame. Unmap or free it only after `mtl_session_free()`, because after a problem with the link the network card may still read it. See [samples/your_memory.c](sketch/samples/your_memory.c).

**Work inside MTL's frame.** A decoder can write its picture straight into the frame. A receiver can hand the frame on to a framework, and release it when the framework is done, from any thread and in any order. Set `config.frame_count` to the number of frames that you hold at most, plus 2. Video allows 8 frames. If the framework holds more, copy.
A framework can hold a frame after your part of it has ended. Then the last one to release a frame also calls `mtl_session_free()`.

If your format in memory differs from the one on the network, MTL converts, and that is a copy as well. Without a converter plugin this runs in your thread, inside submit or acquire. For a video sender, `mtl_session_get_info()` tells whether the network card reads the frame memory directly. With `MTL_SESSION_FLAG_ZERO_COPY`, create fails if it cannot.
A receiver has no such choice: MTL always copies the packets into the frame, because they arrive with headers and in any order.

### 14. A new address

A session can get new addresses while it runs, for example when an operator switches a receiver to another camera. `mtl_session_update()` takes the legs as in the configuration. The format does not change; for another resolution, free the session and create a new one.

```c
inet_pton(AF_INET, "239.168.85.30", config.leg[0].ip);
inet_pton(AF_INET, "239.168.86.30", config.leg[1].ip);
int ret = mtl_session_update(session, config.leg, 2);
```

A new sender can use another payload type. A receiver with `payload_type` 0 takes any.
The change takes effect at once, and that can be in the middle of a frame. The receiver loses this frame, and a receiver that changes its group also those that come until the network has switched. If the call fails for a receiver, call it again or free the session.
To hide the gap, a receiver can use a second session: create it for the new address, and free the old one when the first new frame is there.

For a sender with a unicast address the call waits until the receiver answers, up to `arp_timeout_s` of `mtl_init()`, 60 s by default. Use a thread that may wait. Today the stream can stop during this time. Multicast does not wait.

A controller such as an NMOS node needs these calls:

| The controller says | You call |
|---|---|
| a new address, now | `mtl_session_update()` |
| a new address at a given time | the same, from a timer of yours |
| sender off, on | `mtl_session_stop()`, `mtl_session_start()` |
| receiver off, on | `mtl_session_free()`, `mtl_session_create()`; after a stop the network would still deliver the stream |
| another format or another number of legs | free and create |

### 15. What is not part of it

| Topic | Why not | Where it goes |
|---|---|---|
| Your own RTP packets, ST 2022-6 | needs packets, not frames | the session-level API, which stays for experts |
| Audio in pieces of any size | useful for one kind of media only | `st30p_tx_write()`, [evolution.md](evolution.md), step 8; open for the time after the switch |
| A change of address at an exact frame | needs new work in the tasklets that send | later, if a user cannot live with one incomplete frame |
| One leg switched off | works below the pipelines | pull requests [#2038](https://github.com/OpenVisualCloud/Media-Transport-Library/pull/2038) and [#2039](https://github.com/OpenVisualCloud/Media-Transport-Library/pull/2039) |
| SDP | a text format, not transport | your program; `mtl_session_get_info()` gives the values that only MTL knows. MTL writes it for IPMX only, chapter 21 |
| NMOS | a control protocol, not transport | a separate program, for example that of pull request [#2040](https://github.com/OpenVisualCloud/Media-Transport-Library/pull/2040); chapter 14 lists the calls |
| Encrypted streams: HDCP, and the privacy protocol of IPMX | need keys, and work on every packet | the session-level API today, a call of its own later |
| User metadata in the packets of a video frame | an extension of MTL that no other receiver knows | the session-level API |
| Containers, start and stop of the whole instance | concerns `mtl_init()`, not a session | separate work on the instance |
| Frame rates that are not in `enum st_fps` | no change to the model, one more field | later, when a user needs it |
| Options for few programs, for example memory of a GPU or a fixed MAC address | exist in the pipelines | [porting.md](porting.md) lists each of them |

## Part 2: Details

The headers are the reference: [mtl_session.h](sketch/mtl_session.h) for the session, [st_pipeline_next.h](sketch/st_pipeline_next.h) for the result, status and info structs and the time helpers, and [mtl_session_ipmx.h](sketch/mtl_session_ipmx.h) for IPMX.

### 16. The rules

These rules hold for every call that starts with `mtl_session_`.

1. The return value is 0 or a negative errno value.
2. Every wait has a timeout in ns, and 0 means "do not wait".
3. A frame is yours from acquire until submit or release. Otherwise it is MTL's.
4. Every TX frame you submit has exactly one outcome. A frame that you release unused has none.
5. Every time is in ns on the clock of MTL. With PTP that is TAI. Without PTP it is good inside this computer only.
6. No session has a callback.
7. A call works from any thread, and two threads may use one session at the same time.
8. `mtl_session_free()` is the exception to rule 7. Call it last, when no other thread uses the session and every frame is submitted or released. While you still hold a frame it returns `-EBUSY` and changes nothing.

Two more rules hold for the structs. A field that is 0 means the default. The configuration contains its size, and the calls that fill a struct take it as an argument. New fields come only at the end of these structs. MTL sets fields that it does not know to 0. So a later MTL can add fields, and a program built before still works.
Create refuses a flag that it does not know, and a field behind the end of its own struct that is not 0. So a new program on an old MTL gets an error, and not a feature that silently does nothing.

### 17. The calls

The last column names the step of [evolution.md](evolution.md) that brings the function to the four pipelines. Step 10 then gives it the name in the first column.

| Goal | Today in st20p | Step |
|---|---|---|
| `mtl_session_create()` | `st20p_tx_create()`, `st20p_rx_create()`; NULL on failure | exists; the reason, `mtl_last_error()`: 3 |
| `mtl_session_free()` | `st20p_tx_free()`, `st20p_rx_free()` | exists; `-EBUSY`: 10 |
| `mtl_session_acquire_frame()` | `st20p_tx_get_frame()` with `BLOCK_GET`, and `st20p_tx_set_block_timeout()` | 4 |
| `mtl_session_submit_frame()` | `st20p_tx_put_frame()` | exists; from any thread: 9 |
| `mtl_session_release_frame()` | `st20p_rx_put_frame()`, `st20p_tx_put_frame_abort()` | exists; from any thread: 9 |
| `mtl_session_submit_lines()`, `mtl_session_wait_lines()` | none; callbacks of the session-level API | 7 |
| `mtl_session_submit_ext_frame()` | `st20p_tx_put_ext_frame()`, where you calculate the IO address yourself | exists; with a result: 5; without the IO address: 9 |
| `mtl_session_get_result()` | callbacks `notify_frame_done`, `notify_frame_late` | 5 |
| `mtl_session_stop()`, `mtl_session_start()` | `st20p_tx_wake_block()`, which ends one wait | 4 |
| `mtl_session_get_event_fd()` | none; callback `notify_frame_available` | 4 |
| `mtl_session_get_status()` | none; callback `notify_event` | 4 |
| `mtl_session_drain()` | none; free waits a fixed time | 5 |
| `mtl_session_update()` | `st20p_tx_update_destination()`, `st20p_rx_update_source()` | exists |
| `mtl_session_get_info()` | none; parts are in the log | 8 |

### 18. Configuration by media

Every session needs `dir`, `media`, `num_leg` and, per leg, `port`, `ip` and `udp_port`. A sender also needs `payload_type`; for a receiver 0 means any. The rest depends on the media.

| `media` | Standard | Fill in | One frame is | Content in the frame |
|---|---|---|---|---|
| `MTL_SESSION_VIDEO` | ST 2110-20 | `video` | a picture, or a field if `interlaced` | `addr[]` and `linesize[]` per plane |
| `MTL_SESSION_COMPRESSED` | ST 2110-22 | `video`, `codec` | a picture, or a field | pixels, or the compressed data if `frame_fmt` is a codestream format; then set `data_size` |
| `MTL_SESSION_AUDIO` | ST 2110-30 | `audio` | `frame_size` bytes, whole packets, 10 ms by default | samples of all channels in `addr[0]`, `data_size` bytes, big-endian as on the network |
| `MTL_SESSION_ANC` | ST 2110-40 | `anc` | all ANC packets of one picture or field | one `anc_meta` entry per ANC packet, data in `addr[0]` |
| `MTL_SESSION_FASTMETA` | ST 2110-41 | `anc` | the metadata of one picture or field | `data_size` bytes in `addr[0]` |

For interlaced video, `fps` counts fields and `height` is that of the whole picture. A sender sets `second_field` to true for the odd fields; `st_common_start()` always finds an even one, a first field.
Captions need a packet for every picture, also when there is no caption: submit a frame with `anc_meta_num` 0. Fast metadata needs one at least every 500 ms.
The flags are the same for all media. The last seven are for video, and of these only `RETRANSMIT` and the two for IPMX also for compressed video.

| Flag | Direction | With the flag | Without it |
|---|---|---|---|
| `MTL_SESSION_FLAG_MEDIA_TIME` | TX | you set `frame->media_time`; late frames are not sent | MTL gives each frame the next time; a late frame is sent at once. The RTP timestamp is that of a frame start too |
| `MTL_SESSION_FLAG_RESULTS` | TX | each frame gives one result to read | the outcomes are only counted |
| `MTL_SESSION_FLAG_INCOMPLETE` | RX | frames with lost packets are delivered too | only complete frames are delivered (with slices: all) |
| `MTL_SESSION_FLAG_EXT_FRAME` | TX | you submit every frame with `mtl_session_submit_ext_frame()`; needs `RESULTS` | MTL gives you the memory |
| `MTL_SESSION_FLAG_SLICES` | both | you work on lines of a frame, chapter 12 | whole frames |
| `MTL_SESSION_FLAG_ZERO_COPY` | TX | create fails if the network card cannot read the frame memory | MTL copies when it must |
| `MTL_SESSION_FLAG_TIMING_PARSER` | RX | MTL measures the packet timing of the sender, in `frame->timing[]` | not measured |
| `MTL_SESSION_FLAG_RETRANSMIT` | both | the receiver asks for lost packets, and the sender sends them again. Both must be MTL; not with `IPMX` | lost packets stay lost |
| `MTL_SESSION_FLAG_DMA` | RX | a DMA engine copies the packets; if none is free, the CPU does, and the log says so | the CPU copies them |
| `MTL_SESSION_FLAG_IPMX` | both | an IPMX session, chapter 21 | plain ST 2110 |
| `MTL_SESSION_FLAG_MEDIACLK_SENDER` | TX | the source has a clock of its own, chapter 21; needs `IPMX` and `MEDIA_TIME` | frames start at MTL's frame starts |

More fields have a default that is right for most programs: `frame_count` (0: chosen for the media), `ssrc` (0: chosen by MTL for TX, any for RX), `leg[].source_ip` (0: any sender of the group), `video.pacing` (0: narrow), `video.packing` (0: block packing) and `video.linesize` (0: no gap between the lines).

### 19. Return codes, and what to do

| Code | From | Meaning | What to do |
|---|---|---|---|
| `-ETIMEDOUT` | acquire frame, wait lines, get result | nothing in time; after a timeout of 0 this is normal | try again |
| `-ETIMEDOUT` | drain | the time is over, and what was not begun is flushed | read the results, free the session |
| `-ENODATA` | wait lines | the frame ended without these lines | use what is there, or drop it; release the frame |
| `-ENOBUFS` | acquire frame, TX with `RESULTS` | no frame is free, and a result waits to be read | read the results in this thread, then try again |
| `-ECANCELED` | acquire frame, wait lines, get result | the session is stopped; for get result also: no result is left | leave the loop |
| `-EIO` | acquire frame, wait lines, get result, drain, update | the session has failed (today only video senders tell it); for get result also: no result is left | free it, and create a new one |
| `-EBUSY` | free | you still hold a frame | submit or release it, then free again |
| `-EINVAL` | submit | not your frame, or a field is wrong | the frame is still yours: correct it, or release it |
| another negative value | create, update | the arguments are wrong, or a resource is missing | after create, print `mtl_last_error()` |

A loop that handles 0, `-ETIMEDOUT`, `-ENOBUFS` and "everything else ends the loop" is correct for every session.

**After stop, and after a failure.** The calls behave like this:

| Call | Running | Stopped | Failed |
|---|---|---|---|
| acquire, wait lines | a frame, or a timeout | `-ECANCELED` | `-EIO` |
| submit | the frame is sent | the frame is sent | accepted; the outcome is "failed" |
| release | works | works | works |
| get result | a result, or a timeout | all results of the frames that are still sent, then `-ECANCELED` | what is left, then `-EIO` |
| drain | waits | waits | `-EIO` |
| update | works | works | `-EIO` |

**What do the numbers tell me?** `mtl_session_get_status()` has the counters.

| You see | It means |
|---|---|
| `-ETIMEDOUT`, and the state is "running" | the link is good, but nothing arrives for this session: look at the sender, the address and the payload type |
| gaps in `media_index`, and `frames_incomplete` grows | the network loses packets; `pkts_recv` of a frame shows on which leg |
| gaps in `media_index`, and `frames_no_buffer` grows | your program holds all frames: release earlier, or raise `frame_count` |
| `link_up` is false for one leg | the stream runs on, without protection |
| the margin shrinks | your program is getting slower |
| "late" with a positive margin | two frames for one moment |
| all frames late by the same large amount | the clock has jumped: take a new common start |
| more than one frame time between the `start_time` of two results | no frame was there for the time between |
| "failed", and the state is "running" | the codec or the content of this frame is bad, or packets were lost at a short problem of the link |

### 20. Time arithmetic

A frame rate is a fraction *num/den*: 59.94 is 60000/1001. The **frame index** *k* counts frames from the epoch (fields, if the video is interlaced). Two programs that agree on the time also agree on *k*, without talking to each other.

| Value | Formula | Helper |
|---|---|---|
| media time of frame *k*, ns | floor(*k* · 10⁹ · *den* / *num*) | `st_frame_media_time()` |
| first frame at or after a time | the smallest *k* whose media time is not before it | `st_frame_index_at()` |
| media time of audio sample *s*, ns | floor(*s* · 10⁹ / *rate*) | `st_sample_media_time()` |
| RTP timestamp, video and ANC | floor(*k* · *den* · 90000 / *num*) mod 2³² | MTL does it |
| RTP timestamp, audio | *s* mod 2³² | MTL does it |
| first audio sample of frame *k* | floor(*k* · *den* · *rate* / *num*); subtract `media_index` of an audio frame to find its place in it | |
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

**When a frame is sent.** Take the media time *M* of frame *k*. MTL looks for the first frame start that is not before *M* + `min_tx_delay_ns`, with a tolerance of 1 µs because such values are rounded. With a delay of one frame time this is *k* + 1.
For interlaced video a field keeps its place: a delay of an odd number of fields becomes one field longer. The frame is sent from there and keeps the RTP timestamp of *k*.
The first packet of a video frame leaves 618.2 µs after the frame start. The receiver of ST 2110-21 starts to read at 637.7 µs, and MTL sends 5 packets of 3.892 µs ahead of it. MTL needs the frame 498 µs before the first packet, to prepare the network card ([RL pacing](../performance/rl_pacing.md) explains why). The last possible moment is therefore 0.12 ms after the frame start.
The first packet of audio is due at the media time of its first sample, plus the delay. Captions are due at the frame start. `mtl_session_get_info()` gives the two numbers for your format as `start_offset_ns` and `handover_lead_ns`.

**When a frame is received.** An RTP timestamp has 32 bits, so it starts again at 0 every 13 hours for video. MTL uses the time of arrival to find the right round, and then calculates `media_time` and `media_index`. The clock of the receiver may be wrong by up to 6 hours without harm.
But if the clock of the sender is wrong, `media_time` is wrong by the same amount, because it is the sender's time.
A complete video frame is with you about one frame time after its media time, plus the delay of the sender and the network. A framework that asks for a latency needs this number.
Use `media_index` as it is, and do not calculate it from `rtp_timestamp`. That number is rounded, so a division gives the frame before in half of the cases at 59.94.

### 21. IPMX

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

### 22. Ideas left out, and why

Each of these ideas solves a real problem. Each has a smaller answer that is enough for the programs we know.

| Idea | What it would give | Why it is left out | What does the job |
|---|---|---|---|
| Numbered tokens instead of pointers for frames and sessions | a call with an old frame or session fails safely | every program that keeps a pointer changes. With pointers most of these mistakes are caught, but a second submit is not if the frame has been handed out again meanwhile | pointers, checks in submit, and `-EBUSY` from free |
| Separate queue objects for results and events | one thread reads the news of many sessions | a second set of calls and rules for what `epoll` already does | a file descriptor per session |
| A result list beside the frames | a frame can be used again before its result is read | a second store for each session, with its own rules for when it is full | the result stays with the frame; add one frame if needed |
| Several media modes (next time, index, instant, own clock) | the program gives a frame number or a time, as it likes | an index becomes a time with one helper | with or without `MEDIA_TIME`; one more flag for IPMX |
| Groups of sessions that start together | one start call for video, audio and captions | sync needs the same start value, not the same start call | `st_common_start()`, also between processes |
| A choice of rules for late frames | send late, move or drop | sending late breaks the next frame | one rule with `MEDIA_TIME`, one without |
| Packets as a further kind of frame | RTP packets through the same calls | the frame calls get many fields that frame users never need | the session-level API |
| Memory objects with layouts and holds | one path for all memory, forwarding without a copy | many calls for cases that few programs have | `mtl_dma_map()`, `ext_frames`, `mtl_session_submit_ext_frame()` |
| An own set of error numbers | the same numbers on every system | programs already use errno | errno, and a text from `mtl_last_error()` |
| A symbol version for each release step | old and new binaries in one library file | heavy work at every release | a library version number, and structs with a size |
