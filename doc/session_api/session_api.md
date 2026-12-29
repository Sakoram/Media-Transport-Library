# One Session API for ST 2110

The Media Transport Library (MTL) sends and receives ST 2110 media over IP. This document describes the goal for its API: one small set of calls for video, compressed video, audio, ancillary data and fast metadata.
A program takes a frame, fills or reads it, and gives it back. It can send a frame that it received without copying it, and it can always find out what happened, why, and where to look.

This is a design, and MTL does not contain it yet. The present tense describes the goal, and the word "today" marks what MTL does now. The headers and programs in [sketch/](sketch/) compile. Prototypes tested the riskiest parts; [evolution.md](evolution.md) tells what they showed.

Part 1, [The idea](#part-1-the-idea), is for everyone who writes a program with MTL. It needs no knowledge of MTL. Part 2, [Details](#part-2-details), is for looking things up.
[evolution.md](evolution.md) is the way from today's API to this one, [porting.md](porting.md) helps to move a program, and [use_cases.md](use_cases.md) lists what programs do with MTL and how the design serves each of them. Every number is for 1080p59.94, 4:2:2 10-bit, paced by the network card, unless a format is named.

## Part 1: The idea

### 1. Five questions MTL cannot answer today

**Did my frame go out on time?** Today MTL tells the program when a frame is done. Done means that the program can use the memory again. A frame that left almost one frame time late is reported as complete. So is a frame that was lost because the network cable was pulled.

**How do I keep audio, video and captions in sync?** Today it is possible, but each kind of media needs another set of flags, and the program must calculate the times itself.

**Why is my screen black?** Today a call that finds no frame returns NULL. The sender may be off, the address wrong, the format different, or the session dead. MTL counts about 185 numbers, but no plugin in its own tree reads one, because nothing says what they mean.

**When is this memory mine again?** Today the answer depends on flags, callbacks, conversion and the kind of media. A program that sends one input to three outputs must count for itself who is still reading.

**How do I start?** Today a program that sends one stream fills about 40 fields before its first line about video.

### 2. What stays, and what is missing

Today's API for whole frames is the **pipeline API**: `st20p` for video, `st22p` for compressed video, `st30p` for audio and `st40p` for ancillary data. All four work the same way: get a frame, fill or read it, put it back. MTL builds and sends the packets, keeps the timing on the wire and converts pixel formats. This model is good, and it stays.

What is missing are single features in single places. A user who needs one of them must go down to the **session-level API** (`st20_tx_create()` and its relatives), the lower layer with callbacks and packets, or do without.

![The four pipelines share one model, but many features exist in only some of them](../png/session_api/holes.svg)

### 3. Two things: a session and a frame

A **session** is one stream in one direction, for example "send this video". A **frame** is one piece of it: one picture of video (one field if the video is interlaced), the ancillary data of one picture, or a short run of audio samples, 10 ms by default.
A session can use two network paths, called **legs**. It then sends every packet on both, as ST 2022-7 describes, and the receiver takes each packet from the leg that delivers it.

All sessions have the same type and the same calls. The direction and the kind of media are two fields of the configuration. Whoever has sent video can send audio: only the description of the media changes.

![One session type stands between your threads and MTL, for five kinds of media and two directions](../png/session_api/goal_overview.svg)

| Calls | What they do |
|---|---|
| `mtl_open()`, `mtl_close()` | start and stop MTL |
| `mtl_session_create()`, `mtl_session_free()` | one stream begins, and ends |
| `mtl_frame_acquire()` | get a frame: to fill, or to read |
| `mtl_frame_submit()` | send it |
| `mtl_frame_release()` | you are done with it |

These seven calls are enough for most programs. Everything else is added to them, one thing at a time and in any order.

| You want | Add this | Chapter |
|---|---|---|
| to know whether each frame was sent on time | read `frame->cause` and `frame->margin_ns` | 6 |
| audio, video and captions in sync | give submit a time | 7 to 10 |
| to know why nothing arrives | one call, `mtl_health()` | 12 |
| to send on what you receive | give submit the received frame | 13 |
| less latency than one frame | the field `slice_lines`, and one call per group of lines | 14 |
| your own memory | `mtl_memory_add()`, and one pointer per frame | 15 |
| to set up from an SDP, or change an address | one call for each | 16 |
| a second network path | an address in `config.leg[1]` | 3 |
| IPMX | the flag `IPMX` | 23 |

### 4. The first program

This program runs on any computer with some huge pages, because `kernel:lo` needs no special network card. It says nothing about the packet timing, though. The complete file is [samples/tx_video.c](sketch/samples/tx_video.c).

```c
int main(void) {
  mtl_handle mt;
  if (mtl_open("kernel:lo", &mt) < 0) return fail("open");

  struct mtl_session_config config = {
      .size = sizeof(config),
      .dir = MTL_SESSION_TX,
      .media = MTL_SESSION_VIDEO,
      .leg[0] = {.ip = "239.168.85.20", .udp_port = 20000},
      .video = {.width = 1920, .height = 1080, .fps = ST_FPS_P59_94,
                .frame_fmt = ST_FRAME_FMT_V210,          /* in memory */
                .wire_fmt = ST20_FMT_YUV_422_10BIT},     /* on the network */
  };
  mtl_session_handle tx;
  if (mtl_session_create(mt, &config, &tx) < 0) return fail("create");

  while (!app_stopped()) {
    struct mtl_frame* frame;
    int ret = mtl_frame_acquire(tx, &frame, MTL_MS(100));
    if (ret == -ETIMEDOUT) continue;
    if (ret < 0) break;
    draw(frame->addr[0], frame->linesize[0]);
    mtl_frame_submit(tx, frame, 0);  /* 0: at the next free moment */
    mtl_frame_release(frame);
  }

  mtl_session_free(tx, MTL_MS(1000));  /* sends what is still queued */
  mtl_close(mt);
}
```

The loop needs no timer. MTL sends 59.94 frames per second, so frames get free at that rate, and the acquire call waits in between.

With a card that is set up for MTL, only the first line changes: `mtl_open("0000:af:01.0=192.168.85.60/24", &mt)`. If something is wrong, `mtl_last_error()` says what, and lists the ports that this computer has. Programs that need more settings call `mtl_init()` as today.

A receiver has the same configuration with `MTL_SESSION_RX`. Here `ip` is the multicast group to join, or the address of the sender.

```c
while (!app_stopped()) {
  int ret = mtl_frame_acquire(rx, &frame, MTL_MS(100));
  if (ret == -ETIMEDOUT) {
    mtl_health(mt, rx, text, sizeof(text));
    show_text(text);  /* why the screen is black */
    continue;
  }
  if (ret < 0) break;
  show(frame->addr[0], frame->linesize[0]);
  mtl_frame_release(frame);
}
```

By default a receiver gets only complete frames. With `MTL_SESSION_FLAG_INCOMPLETE` it also gets frames with lost packets, and `frame->cause` says so. Where packets are missing, a video frame still holds parts of an older picture.
The complete receiver is [samples/rx_video.c](sketch/samples/rx_video.c). [samples/tx_video_today.c](sketch/samples/tx_video_today.c) is the same sender with today's API.

### 5. One rule: what you acquire, you release

> Every frame you acquire, you release exactly once.
> In between you may submit it as often as you like, to any sender of the same format.

![Send, receive and forward are the same loop: acquire, perhaps submit, release](../png/session_api/three_loops.svg)

Submit does not take the frame away from you. It lends the picture to a sender. MTL counts who is still reading: you, until you release, and each sender, until it has sent. When nobody is left, MTL uses the frame again.

![A frame goes round: free, yours, being sent, free again; it is free when you have released it and every sending has ended](../png/session_api/ownership.svg)

So there is no special case:

- **A submit fails?** Nothing else changed. The release at the end of the loop is right in any case.
- **You do not want to send the frame after all?** Do not submit it, and release it.
- **Hold a picture?** Submit it again, with the next time. Submit does not wait: if you have no other clock, acquire a frame and release it, to wait for room.
- **Send it to three outputs?** Submit it three times.

Three more sentences complete the rule.

1. **Write only before the first submit.** After it the picture belongs to several readers.
2. **You can hold several frames, and release them in any order and from any thread.** Frames that you hold are missing in MTL's supply. If a receiving program holds all of them, MTL has nowhere to put the next picture and drops it. The state then says `no_buffer`.
3. **MTL frees its memory, and you free yours,** after `mtl_session_free()`. Free refuses with `-EBUSY` while you hold a frame.

A receiver that only wants the newest picture acquires with timeout 0 until nothing is left, and releases all but the last.

### 6. What became of my frame

When acquire gives you a frame to fill, the frame also tells how it went the last time. No callback, no second loop and no flag is needed.

```c
mtl_frame_acquire(tx, &frame, MTL_MS(100));
if (frame->cause)
  printf("frame %lu was not sent: %s\n", frame->media_index, mtl_cause_text(frame->cause)->meaning);
```

| Field | What it tells about the last submit of this frame |
|---|---|
| `cause` | `MTL_CAUSE_NONE`: sent. Otherwise the reason why not: late, link down, codec, and so on (chapter 21) |
| `margin_ns` | how much time was left when you submitted it. Negative: too late by so much |
| `media_index`, `media_time` | which frame it was |
| `opaque` | your own pointer. MTL never changes it |

The **margin** is the time that the program had to spare. Each frame has a last moment at which MTL must have it, to send it on time. A margin of +3 ms means that you submitted 3 ms before that moment.
Watch the margin, not only the cause. When it shrinks from frame to frame, the program is getting slower, and you see it before the first frame is lost.

![Four frames on a time axis: two are sent, one with a small margin, one is late and one fails, and the next acquire tells each of them](../png/session_api/frame_news.svg)

The frames come back in the order in which they ended, and each result is told once. If you do not look, nothing happens: the same facts are counted in the state (chapter 12).

"Sent" is not a measurement on the wire. MTL knows that it handed over the packets, and not what a switch did to them later. For compressed video, audio and captions it means that the packets are built and on their way to the network card.
If you pause, you do not get the last video frame back until you send the next one, or until free. It was sent, but the network card does not say so earlier. So a program has one frame less during a pause.
If you submitted a frame several times to its own session, it tells about the worst of them. What another sender did with it is counted in the state of that sender.

### 7. Two times of one frame

Each packet carries an **RTP timestamp**, a number that tells the receiver which moment the content belongs to. To make it, and to send at the right moment, MTL needs two times for every frame. The **media time** is the moment the content belongs to: when the camera took the picture, or the frame's position in a programme.
The **send time** is the moment at which the first packet is due on the wire.

They have different jobs. The RTP timestamp comes from the media time only, and the receiver uses it to show the picture together with the right sound. The send time decides the latency, and whether the stream obeys the timing rules of ST 2110-21.
For video the two times are never equal. ST 2110-21 spreads a frame over its frame time: the first packet leaves 0.62 ms after the media time, and the last one 16.63 ms after it.

![One frame has a media time, which gives the RTP timestamp, and a send time, 0.62 ms later, at which the first packet leaves](../png/session_api/two_times.svg)

The media time is the third argument of `mtl_frame_submit()`. MTL calculates the rest. With 0 MTL takes the next free moment, as in the first program.
Frames of video can start only at fixed moments, one frame time apart, counted from the epoch. This document calls them **frame starts**. The media time of a picture is a frame start.
All times are in ns on the clock of MTL, which `mtl_ptp_read_time()` reads. With PTP, the protocol that sets the clocks of a plant to the same time, that clock shows **TAI**. TAI counts from the **epoch**, 1970-01-01 00:00:00 TAI, and has no leap seconds.

### 8. Audio, video and captions in sync

A receiver aligns streams by their timestamps. Streams are therefore in sync when their media times come from the same start. Nothing has to be started together, and the sessions do not know about each other.
The start must be a moment at which a video frame and an audio sample begin together. At 59.94 frames per second a frame lasts 800.8 samples, so most frames begin in the middle of a sample. `st_common_start()` finds the next moment at which both begin. The media time of everything else is the start plus its position in the programme.

```c
/* once, for all sessions: at least 100 ms from now, to have the first frames ready */
uint64_t start = st_common_start(ST_FPS_P59_94, mtl_ptp_read_time(mt) + MTL_MS(100));

/* video frame number i, and the captions that belong to it */
uint64_t time = start + st_frame_media_time(ST_FPS_P59_94, i);
mtl_frame_submit(video, picture, time);
mtl_frame_submit(anc, captions, time);

/* the audio frame that begins with sample number n of the programme */
mtl_frame_submit(audio, sound, start + st_sample_media_time(48000, n));
```

Captions get the same media time as their video frame, so they carry the same RTP timestamp. A receiver finds the captions of a picture by comparing the two.

![Video, captions and audio get their media times from one common start, and a frame and a sample meet again every five frames](../png/session_api/common_start.svg)

Always calculate the time from the frame number, as above. A frame lasts 16,683.33 µs. A program that adds 16,683 µs for every frame is wrong by 1.7 s after one day.
Streams in several processes need the same start value, so calculate it once and pass it on. [samples/file_av_anc.c](sketch/samples/file_av_anc.c) plays all three from one thread.

**Is the clock right?** Sessions on one computer always agree with each other. For sync with other devices, the clock must show real TAI. `mtl_get_status()` tells which clock MTL uses, and with MTL's PTP client also whether that clock is ready (`clock_ready`). Take the common start after that.
Without PTP, MTL today reads the system clock, which is UTC and therefore 37 s behind TAI. With `ptp4l` and `phc2sys` on the computer, give `mtl_init()` a function that reads `CLOCK_TAI`, and check with `adjtimex()` that the TAI offset is set.
If the clock jumps while you send, `clock_jumps` in the status grows. All frames are then late by the same large amount, or go out at once. Take a new common start.

**On the receiving side,** show everything at its media time plus one fixed delay, the same for all streams. The delay must be longer than the slowest stream needs, for example two frame times.

You can submit many frames ahead. But when the turn of a frame comes, its time may be at most 1 s away. Otherwise MTL sends it at once, as today. So leave no gap of more than 1 s, and begin at most 1 s before the first frame.
Frames leave in the order in which you submit them, so submit them in the order of their times.

### 9. File or camera

A frame from a file exists before its media time, so MTL can send it at once. A frame from a camera does not. The media time is the moment the picture begins, and the last line is ready only one frame time later.

`config.delay_ns` tells MTL about this. A frame leaves so long after its media time. The RTP timestamp does not change.

![The same media time with a delay of zero, one and two frames: the frame leaves later, and its RTP timestamp stays the same](../png/session_api/file_or_camera.svg)

| Content | `delay_ns` | Result |
|---|---|---|
| from a file, or drawn ahead of time | 0 | the shortest latency |
| from a camera, sent as it is | one frame time | the frame must be with MTL 0.12 ms after the last line is ready |
| from a camera, with processing | two frame times | about one frame time for the processing |
| received, and sent on | `MTL_DELAY_ANY` | as soon as possible. The media time makes the RTP timestamp only |

Why 0.12 ms? The first packet is due 0.62 ms after the frame start. About 0.5 ms before that, MTL gives the packets to the network card, and by then the picture must be there. A camera program with any work to do should take two frame times.
Give the captions and the audio the same delay as the video. They would stay in sync without it, but the receiver would have to store the early streams until the video arrives.

Where the media time comes from depends on the program.

| Your program | Media time |
|---|---|
| plays a file | the common start plus the position in the file |
| sends a camera or a sound card | `st_frame_index_follow()` gives the frame number for the time of each picture. The times jitter, and without it two pictures could get the same moment. Call it once per picture, for video and captions together |
| is a sink of a framework, with times on another clock | the time on MTL's clock plus one latency, the same for all streams, see [samples/live_sink.c](sketch/samples/live_sink.c) |
| receives, changes and sends a picture | `frame->media_time` of the received frame. The picture stays in sync with sound that goes another way |

Test tools such as EBU LIST expect the first packet within 1 ms of the RTP timestamp, and mark a camera with a delay. For a camera the larger value is right.

### 10. A late frame

The packets of a video frame fill 16.02 ms of its 16.68 ms. There is almost no gap before the next frame. A late frame that is sent anyway is still on the wire when the next one should start. If frame 1 starts 5 ms late, its packets and those of frame 2 overlap by 4.33 ms.

So a frame with a media time that comes too late is not sent, and the next frame goes out on time. The receiver misses one picture and can repeat the one before. The stream itself stays correct. The same rule holds for audio and captions, which would otherwise come after the picture they belong to.

![Today a frame that is 5 ms late overlaps the next one; with a media time it is not sent, and the next frame is on time](../png/session_api/late_frame.svg)

Submit does not fail for a late frame, because a frame can also get late while it waits. The frame tells it when you get it again: the cause is "late", and the margin says by how much.
A program that is behind by several frames should not submit them all. It asks `st_frame_index_at()` which frame is next, and continues there.

A frame with time 0, or in a session with `MTL_DELAY_ANY`, is never late. It takes the next free frame start.
If you submit nothing, MTL sends nothing. To hold a picture, submit it again. For audio send silence, and for captions an empty frame.

### 11. Waiting, ending, failing

**A wait has an end.** Every wait has a timeout in ns, and 0 means "do not wait". `-ETIMEDOUT` means "nothing yet, try again". `-EIO` means that the session has failed. A loop that waits 100 ms at a time can look at its own stop flag in between.

**One thread for many sessions.** Give all of them the same eventfd in `config.wake_fd`. MTL writes to it when a session has something new. Only one thread may read an eventfd, or it takes the news of the others.
The thread waits in `poll()`, together with sockets and timers, and then asks each session with timeout 0. You can write to it as well, to wake your own thread. See [samples/poll_loop.c](sketch/samples/poll_loop.c).
With hundreds of small audio streams, sleep until the next block is due instead. For 500 streams of 1 ms, writing to one shared eventfd takes 17 to 63 % of a core of MTL, and a timer under 1 % (measured in a model).

**A clean end.** `mtl_session_free()` first sends what is queued, but waits no longer than its timeout, so it also ends when the link is down. With timeout 0 it drops everything at once. If frames were dropped, it returns `-ETIMEDOUT`. In both cases the session is gone.
Free a receiver after the senders that forward its frames. It waits for them, too. If they do not end in time, it returns `-EBUSY`, and the session is still there.

**A jump.** A player that goes to another place calls `mtl_session_flush()`. It throws away what is queued, and the session goes on.

**Failing.** When a link comes back, MTL goes on by itself. With two legs a session runs on when one link is down, but it has lost its protection. A session in the state FAILED does not come back: free it, and create a new one. The other sessions run on.

### 12. Is everything all right?

![A frame, a count of lost frames, the state of a session and an event all use one list of causes, sorted by where to look](../png/session_api/causes.svg)

MTL has one list of **causes**. A lost frame, a dropped packet, a state that is not good and an entry in the diary all name one of them. Each cause has a name, a meaning and an action, and says where to look: at the program, its settings, the network or the computer.
Chapter 21 lists them. There are several ways to ask, from simple to complete.

![The same cause is in all answers: one sentence for a person, one struct for a program, all numbers for a monitoring system](../png/session_api/state.svg)

| You ask | Call | You get |
|---|---|---|
| How is it? | `mtl_health()` | one state and one sentence for a person |
| What shall my program do now? | `mtl_session_get_status()` | a struct with states, causes and counters |
| How are the clock and the ports? | `mtl_get_status()` | the same for the whole of MTL |
| What happened, and when? | `mtl_get_event()` | the last 256 changes of a state, each with a sentence |
| Tell me everything | `mtl_get_values()` | all numbers, each with a name, a unit and a help text |
| Why did this call fail? | `mtl_last_error()` | one sentence with the field, its value, and what is right |

This is a sentence from the prototype of `mtl_health()`, shortened:

> Receiver "cam1" is down. The packets have another payload type. Set payload_type as in the SDP, or 0 for any.

A state is one of four words. OK. DEGRADED: it works, but something was lost in the last 10 s, one of two legs is down, or PTP is switched on and not ready. DOWN: nothing gets through, and it goes on by itself when the reason ends. FAILED: it does not come back.
A receiver is DOWN until its first frame. A sender that gets no frames from you is OK, with the cause `no_frames`.

**The numbers add up.** Every frame is in exactly one place, so nothing gets lost without a cause:

```text
frames_total = frames_ok + frames_damaged + all frames_lost[cause] + frames_under_way
frame_count  = frames_free + frames_ready + frames_yours + frames_sending
```

The second line answers "where are my frames?". If `frames_yours` stays high, your program forgets to release, and `yours_since` tells since when.
Counters start at 0 with the session and only grow. There is no reset, so a monitor and your program can both read them. Remember the old value and subtract.

**It costs very little.** The code that sends and receives only counts. 8 counters for each packet take 2.3 ns, and 3 counters for a group of 32 packets take 0.3 ns per packet (measured in a model). An ordinary thread of MTL looks at the counters every 100 ms, and makes the states, the sentences and the log.

[samples/monitor.c](sketch/samples/monitor.c) has a health check for a container, a diary, and all numbers for Prometheus on one page. It names no single counter.

### 13. Forward and mix

To send on what you receive, submit the received frame. The picture stays where it is, and only its address moves.

```c
mtl_frame_acquire(rx, &frame, MTL_MS(100));
for (int i = 0; i < num; i++) mtl_frame_submit(tx[i], frame, frame->media_time);
mtl_frame_release(frame);
```

![One received picture is sent to three outputs; it stays in one place, and MTL fills it again when the last one is done](../png/session_api/forward.svg)

The outputs have `delay_ns = MTL_DELAY_ANY`, because the media time of a received picture has already passed. An output that is stuck does not disturb the others: when it has no room, submit returns `-EAGAIN`, and you go on.
A picture that is being sent cannot be used for receiving. So MTL refuses a submit that would leave the receiver with fewer than two free frames, and an output cannot stop the input either. The status of the output counts each refused picture with the cause `no_room`.
Give the receiver `frame_count` for what the outputs hold, plus 3. A receiver of video can have up to 64 frames. At the end, free the outputs before the input.

The formats of both sessions must be the same, or submit returns `-EINVAL`. To change the picture, draw into the received frame before the first submit, for example a logo. For another size or format, acquire a frame of the output and write the new picture there.

**A mixer** needs the pictures of the same moment from all inputs. `frame->media_index` is the number of the frame counted from the epoch, so pictures of the same moment have the same number, also from different cameras. The mixer waits for the number that it needs, up to a deadline. If an input is late or gone, it keeps the last picture. [samples/mixer.c](sketch/samples/mixer.c) shows the loop.

### 14. Slices

A whole frame costs one frame time of latency before its first packet can leave. With `video.slice_lines` a session works on **slices**, groups of lines, while the rest of the frame is still on its way.

![With whole frames the first packet waits for the last line of the camera; with slices it leaves when the first lines are there](../png/session_api/slices.svg)

A sender submits the frame first, and then says how far it is filled.

```c
mtl_frame_acquire(tx, &frame, MTL_MS(100));
mtl_frame_submit(tx, frame, 0);
for (uint32_t lines = 36; lines <= 1080; lines += 36) {
  camera_wait(frame->addr[0], lines);   /* lines 0 to lines - 1 are here */
  mtl_frame_set_lines(frame, lines);    /* and may be sent */
}
mtl_frame_release(frame);               /* all lines are there */
```

A receiver acquires the frame when its first lines are there, and waits for the next ones.

```c
mtl_frame_acquire(rx, &frame, MTL_MS(100));
for (uint32_t lines = 36; lines <= 1080; lines += 36) {
  if (mtl_frame_wait_lines(frame, lines, MTL_MS(100)) < 0) break;
  process(frame->addr[0], lines - 36, 36);
}
mtl_frame_release(frame);
```

In a test on an E810 and an E830 with a simulated camera, a line was at the receiver 0.6 ms after it was ready, instead of 17 to 33 ms with whole frames. The packets had the timing of whole frames, except about 1 frame in 100 that started late.

Three things are different from whole frames.

- **Once you say that the first lines are there, the frame goes out to its end,** with whatever is in the memory. If you release it early, MTL sends the rest as it is. So always release it, also after an error. Until then its sender waits, without a limit.
- **Late lines are late packets.** MTL waits for them, and up to three frames after it are late too. Other sessions go on. Keep the groups small: 36 of 1080 lines take a camera 0.53 ms, and the first packet is due about 0.6 ms after the frame start.
- **A receiver gets a frame before anyone knows that it is complete.** So `mtl_frame_wait_lines()` can end with `-ENODATA`, and `frame->cause` is final only after the last line.

A session with slices also takes whole frames: submit and release. Slices work for uncompressed video without conversion. Compressed video needs the whole picture before it can be sent. See [samples/slices.c](sketch/samples/slices.c).

### 15. Memory, and the GPU

By default MTL owns the memory of the frames. The program draws straight into it, and there is nothing to set up. Own memory pays off when the picture already exists somewhere else.

![Three ways to use memory: copy into MTL's frame, put the address of your memory into the frame, or work inside MTL's frame](../png/session_api/memory.svg)

**Copy into MTL's frame.** This always works. It costs one copy of the picture.

**Put your address into the frame.** A frame points to its memory with `addr[]`, and you may change this pointer. Three things are needed.

1. **Tell MTL about the memory once:** `mtl_memory_add(mt, addr, size)`. Then the network card can read it. You never see an address of the card.
2. **Set the pointer.** *Sending:* with the flag `OWN_MEMORY` frames come without memory. Set `frame->addr[0]` before the submit. For a fixed set of buffers use `config.memory` instead, and every frame has its buffer from the start.
   *Receiving:* give one buffer per frame in `config.memory`. To keep a picture, take its address, put another buffer into the frame, and release it. So a program can record minutes of video in its own pool with few frames.
3. **Take it back.** Acquire gives you the same frame again when the last sender is done. `addr[0]` is what you set, and you may write into this buffer again. Free it only after `mtl_memory_remove()` has returned 0.

![A buffer of yours is lent with submit, and comes back when acquire returns the same frame; MTL writes to your wake_fd when that is possible](../png/session_api/buffer_back.svg)

So the frame itself is the message "this buffer is free". You do not have to wait for it: with `config.wake_fd` MTL wakes your `poll()`, and acquire with timeout 0 then returns the frame. If you have nothing to send yet, take your buffer out and keep the empty frame for the next picture.
One limit remains: the last buffer before a pause comes back only with the next frame, or with `mtl_session_free()`, because the card reports late. `mtl_memory_remove()` returns `-EBUSY` as long as anybody may still use the memory. See [samples/your_memory.c](sketch/samples/your_memory.c).

A session has either MTL's memory or yours, never both. So it is always clear who frees what: whoever made it.

**Work inside MTL's frame.** A decoder can write its picture straight into the frame. A receiver can hand the frame to a framework, and release it when the framework is done, from any thread and in any order. If the framework may hold more frames than you can spare, copy when `frames_free` in the status gets below 2.
The memory of a frame starts at a page, so the program can write it to a disk without a copy.

If your format in memory differs from the one on the network, MTL converts, and that is a copy as well. Without a converter plugin this runs in your thread, inside submit or acquire.
For a video sender, `mtl_session_get_info()` tells with `zero_copy` whether the network card reads the frame itself. A receiver always copies the packets into the frame, because they arrive with headers and in any order.

**A GPU** needs memory that it can address, and it finishes its work later. The API has a place for both, but this part is the least proven of the whole design: nothing of it was tried with this API.

| You want | Do this | State |
|---|---|---|
| the GPU reads and writes frames in host memory | allocate buffers with the driver of the GPU, `mtl_memory_add()`, then as above | should work: for MTL it is memory of yours |
| no thread waits for the GPU | set `slice_lines` to the height, submit the frame when the work is queued, and release it in the callback of the GPU driver, see [samples/gpu.c](sketch/samples/gpu.c) | needs slices in memory of yours, step 8 |
| the network card writes into the GPU | the card must split header and picture. Pull requests [#2064](https://github.com/OpenVisualCloud/Media-Transport-Library/pull/2064) to [#2066](https://github.com/OpenVisualCloud/Media-Transport-Library/pull/2066) do this below the pipelines, with Intel GPUs | needs one more field, "kind of memory", after they are merged |
| the network card reads from the GPU | memory of the GPU that the card can address | nobody has tried it |

**What tells you what.** MTL never calls your code. Everything that you may want to hear about reaches you in one of three ways, and `wake_fd` announces all of them.

| You want to hear | Ask |
|---|---|
| a frame arrived | acquire on the receiver returns it |
| a frame was sent, or was late, or was lost | acquire on the sender returns it, with `cause` and `margin_ns` |
| my buffer is free again | the same call: `addr[]` and `opaque` are still yours |
| more lines arrived | `mtl_frame_wait_lines()` |
| the link went down, the signal is gone, the clock jumped, the session failed | `mtl_get_event()`, each with a sentence |
| nothing of mine is in use any more | `mtl_session_free()`, and then `mtl_memory_remove()`, return 0 |

### 16. Set up and change

**From an SDP.** An operator or a controller has a text, not a struct. `mtl_session_config_from_sdp()` reads the addresses, the payload type and the format into the configuration. You add the direction and the format in memory. If a line cannot be used, `mtl_last_error()` names it.

**A new address.** Change the configuration and give it to `mtl_session_update()`. Addresses, UDP ports and the payload type change while the session runs. If anything else differs, the call returns `-ENOTSUP` and changes nothing: free the session, and create a new one.

```c
mtl_session_config_from_sdp(&config, sdp);
int ret = mtl_session_update(rx, &config);
if (ret == -ENOTSUP) { /* another format */
  ret = mtl_session_free(rx, 0); /* -EBUSY: release your frames first */
  if (ret == 0) ret = mtl_session_create(mt, &config, &rx);
}
```

The change takes effect at once, and that can be in the middle of a frame. The receiver loses this frame, and those that come until the network has switched. To hide the gap, create a second session for the new address, and free the old one when the first new frame is there.
For a sender with a unicast address the call waits until the receiver answers, up to `arp_timeout_s` of `mtl_init()`, 60 s by default. Use a thread that may wait.

**A sender that changes its format** without telling anybody is seen as packets that do not fit. The state is DOWN with the cause `format`. MTL does not guess the new one: take it from the new SDP.

A controller such as an NMOS node needs only these calls. A sender that is switched off submits nothing. A receiver that is switched off is freed, so that the network stops to deliver the stream.

### 17. What is not part of it

| Topic | Why not | Where it goes |
|---|---|---|
| Your own RTP packets, ST 2022-6, forwarding of packets | needs packets, not frames | the session-level API, which stays for experts |
| Audio in pieces of any size | useful for one kind of media only | a helper on top, [evolution.md](evolution.md), step 9 |
| A call that finds the picture for a time | about 25 lines in a mixer, and every mixer wants another rule for a late input | [samples/mixer.c](sketch/samples/mixer.c) |
| Finding out an unknown format | an SDP has it | later, if a user needs it |
| A change of address at an exact frame | needs new work in the code that sends | later, if a user cannot live with one incomplete frame |
| NMOS | a control protocol, not transport | a separate program, for example that of pull request [#2040](https://github.com/OpenVisualCloud/Media-Transport-Library/pull/2040) |
| Encrypted streams: HDCP, and the privacy protocol of IPMX | need keys, and work on every packet | the session-level API today, a call of its own later |
| Frame rates that are not in `enum st_fps` | no change to the model, one more field | later, when a user needs it |
| Options for few programs, for example a fixed MAC address | exist in the pipelines | [porting.md](porting.md) lists each of them |

## Part 2: Details

The headers are the reference: [mtl_session.h](sketch/mtl_session.h) for sessions and frames, [mtl_state.h](sketch/mtl_state.h) for states, causes and numbers, [mtl_time.h](sketch/mtl_time.h) for the time helpers, and [mtl_session_ipmx.h](sketch/mtl_session_ipmx.h) for IPMX.

### 18. Who is responsible for what

**The frame and its memory**

| When | Who reads | Who writes | It ends when |
|---|---|---|---|
| TX: acquired, not submitted | you | you | you submit or release |
| Submitted, not released | you, and each sender | nobody | the senders are done, and you release |
| TX with slices: submitted | you; MTL the lines you have set | you, only the lines not set yet | you set the last line, or release |
| Released, still being sent | the senders | nobody | the last sender is done |
| RX: acquired, not submitted | you | you, for example to draw a logo | you submit or release |
| RX with slices: acquired early | you, the lines that are there | MTL, the others | the last line, or `-ENODATA` |
| Free, or being received | MTL | MTL | you acquire it |

**Everything else**

| Thing | Who makes it | Who ends it | If you do it wrong |
|---|---|---|---|
| Memory of the frames | MTL, at create | MTL, at free | keep no address after the release |
| Memory of yours | you | you, after `mtl_memory_remove()` has returned 0 | after a problem with the card it may still read the memory for a while |
| MTL's knowledge of your memory | you, `mtl_memory_add()` | you, `mtl_memory_remove()` | `-EBUSY` while MTL or the card may still use it |
| Session | you | you. It must be the last call on it | `-EBUSY` while you hold a frame. Never freed: `mtl_close()` returns `-EBUSY` and names it |
| MTL in the process | the first `mtl_open()` | the last `mtl_close()`. The ports stay in use until the process ends, because DPDK starts only once | a second open with other settings fails and names the setting |
| Configuration, with its texts and lists | you | you, right after the call: MTL copies it | a wrong `size` is `-EINVAL` |
| `timing[]`, `anc_meta` | MTL | MTL, with the release | copy what you want to keep |
| `opaque` and what it points to | you | you | MTL never looks at it |
| `wake_fd` | you, with `EFD_NONBLOCK` | you, at any time: MTL has a duplicate | create refuses one without `EFD_NONBLOCK` |
| Text of `mtl_last_error()` | MTL | the next call of this thread | copy it if you need it longer |
| Threads and cores of MTL | MTL | MTL | do not pin your threads to its cores: the cause is `core_busy` |
| The clock | PTP: MTL. A function of yours: you. The system clock: the computer | | a jump is counted in `clock_jumps` |
| Multicast groups, ARP | MTL | MTL, at free and update | after a crash the switch goes on sending for some minutes |
| Network card, driver, huge pages | the administrator | the administrator | `mtl_open()` fails and says what is missing |
| Codec plugin | who registers it | MTL, at the end | its failures have the cause `codec` |

**If the program crashes,** the operating system takes back the memory and the card. Nothing must be cleaned up by hand.
**After `fork()`** only the parent may use MTL. The child calls `exec()` or ends.

**Mistakes that MTL finds.** A second release, a frame of a session that is gone, memory that MTL does not know or that is too small, a format that does not fit, and an end while something is in use return an error, and nothing is lost.
**Mistakes that it cannot find.** Writing after the submit gives a torn picture. Reading after the release gives a mixed one. A second release is not found if the frame has been handed out again meanwhile.

### 19. Configuration by media

Every session needs `dir`, `media` and `leg[0].ip`. The rest depends on the media.

| `media` | Standard | Fill in | One frame is | Content in the frame |
|---|---|---|---|---|
| `MTL_SESSION_VIDEO` | ST 2110-20 | `video` | a picture, or a field if `interlaced` | `addr[]` and `linesize[]` per plane |
| `MTL_SESSION_COMPRESSED` | ST 2110-22 | `video`, `codec` | a picture, or a field | pixels, or the compressed data if `frame_fmt` is a codestream format; then set `data_size` |
| `MTL_SESSION_AUDIO` | ST 2110-30 | `audio` | `frame_samples` of each channel, 10 ms by default | samples of all channels in `addr[0]`, `data_size` bytes, big-endian as on the network |
| `MTL_SESSION_ANC` | ST 2110-40 | `anc` | all ANC packets of one picture or field | one `anc_meta` entry per ANC packet, data in `addr[0]` |
| `MTL_SESSION_FASTMETA` | ST 2110-41 | `anc` | the metadata of one picture or field | `data_size` bytes in `addr[0]` |

For interlaced video, `fps` counts fields and `height` is that of the whole picture. A sender sets `second_field` to true for the odd fields; at 50, 59.94 and 60 fields per second `st_common_start()` always finds an even one, a first field.
Captions need a packet for every picture, also when there is no caption: submit a frame with `anc_meta_num` 0. Fast metadata needs one at least every 500 ms.

There are six flags. A program without a flag gets what most programs want.

| Flag | For | With the flag | Without it |
|---|---|---|---|
| `MTL_SESSION_FLAG_INCOMPLETE` | RX | frames with lost packets come too, and `cause` says so | only complete frames come (with slices: all) |
| `MTL_SESSION_FLAG_TIMING_PARSER` | RX video | MTL measures the packet timing of the sender, in `frame->timing[]` | not measured, because it costs time for every packet |
| `MTL_SESSION_FLAG_RETRANSMIT` | video, both sides | the receiver asks for lost packets, and the sender sends them again. Both must be MTL; not with `IPMX` | lost packets stay lost |
| `MTL_SESSION_FLAG_IPMX` | video, both sides | an IPMX session, chapter 23 | plain ST 2110 |
| `MTL_SESSION_FLAG_OWN_MEMORY` | TX video | frames come without memory, and you set `addr[]` | frames come with MTL's memory |
| `MTL_SESSION_FLAG_SOURCE_CLOCK` | TX video, mostly with `IPMX` | the source has a clock of its own, chapter 23 | frames start at MTL's frame starts |

What MTL can decide alone needs no flag. It uses a DMA engine if `mtl_init()` got one, and lets the card read the frame if that is possible. `mtl_session_get_info()` tells what it chose. If something works, but not as well as you asked for, the state is DEGRADED with the cause `fallback`.

The configuration contains its size, and the calls that fill a struct take it as an argument. New fields come only at the end, and 0 always means the default. So a later MTL can add fields, and a program built before still works.
Create refuses a flag that it does not know, and a field behind the end of its own struct that is not 0. So a new program on an old MTL gets an error, and not a feature that silently does nothing.

### 20. Return codes

Every call returns 0 or a negative errno value. There are seven that a program should know.

| Code | From | Meaning | What to do |
|---|---|---|---|
| `-ETIMEDOUT` | acquire, wait lines | nothing yet; after a timeout of 0 this is normal | try again |
| `-ETIMEDOUT` | free | some queued frames were not sent. The session is gone | nothing |
| `-EAGAIN` | submit | this sender has no room now | skip this frame for this output |
| `-ENODATA` | wait lines, get event | the frame ended without these lines; there is no new event | release the frame |
| `-EIO` | acquire, submit, wait lines, update | the session has failed | free it, and create a new one |
| `-EBUSY` | free, close, remove memory; release with a new `addr[]` | something is still in use | end that first, then call again |
| `-ENOTSUP` | update, create; submit of a frame that is still arriving | this cannot be changed while running, or this MTL cannot do it | free and create, or change the setting |
| another negative value | all | an argument is wrong, or a resource is missing | print `mtl_last_error()` |

A loop that handles 0, `-ETIMEDOUT` and "everything else ends the loop" is correct for every session.

### 21. The causes

The names are those of `mtl_cause_text()`, for example `no_buffer` for `MTL_CAUSE_NO_BUFFER`. They never change, so a monitor can use them.

| Where to look | Cause | What it means | What to do |
|---|---|---|---|
| the program | `late` | a frame came after its last possible moment | start earlier, or do less work per frame |
| | `same_time` | another frame already has this moment | give each frame a time of its own |
| | `flushed` | a flush or the free threw it away | give free more time if you need the frame |
| | `content` | a frame cannot be sent as it is filled | check `data_size` and the sizes of the ANC packets |
| | `no_buffer` | the program held all frames | release earlier, or raise `frame_count` |
| | `no_frames` | the program submits nothing | nothing if you want a pause |
| | `no_room` | a frame was submitted, but the sender had no room | see why this sender is slow, or submit less |
| the settings | `payload_type`, `ssrc` | the packets have other numbers than configured | set them as in the SDP, or 0 for any |
| | `format` | the packets do not fit the configured format | compare size, format and scan with the SDP |
| the network, or the other side | `no_packets` | nothing arrives | check the sender, the address, the port and the multicast settings of the switch |
| | `packet_loss` | packets are missing on all legs | check the network; a second leg repairs it |
| | `too_old` | packets came after their frame had ended | the two legs differ too much, or the sender started again |
| | `no_arp` | the receiver does not answer | check its address, the netmask and the gateway |
| this computer | `link_down` | there is no link | check the cable and the switch port |
| | `nic_full` | the network card dropped packets | a core is too slow: more cores or fewer sessions |
| | `queue` | the queue of the card hung and was replaced | nothing if it is rare |
| | `filter` | the card lost the filter of this session | free the session and create it again |
| | `codec` | the codec or the converter refused the frame | look at the log of the plugin |
| | `core_busy` | a core of MTL has more work than time | give MTL more cores |
| | `clock`, `clock_jump` | the clock is not synchronized, or it jumped | check the PTP master; take a new common start |
| | `no_memory` | MTL ran out of memory | reserve more huge pages |
| | `fallback` | it works, but slower or less exact than asked for | see `mtl_session_get_info()` |

### 22. Time arithmetic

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

**When a frame is sent.** Take the media time *M* of frame *k*. MTL looks for the first frame start that is not before *M* + `delay_ns`, with a tolerance of 1 µs. A frame start is often not a whole number of ns, so a time that you calculate can be a little too late. With a delay of one frame time this is *k* + 1.
For interlaced video a first field is sent as a first field. So a delay of one field becomes two, and one of three fields becomes four. The frame is sent from there and keeps the RTP timestamp of *k*.
The first packet of a video frame leaves 618.2 µs after the frame start. The receiver of ST 2110-21 starts to read at 637.7 µs, and MTL sends 5 packets of 3.892 µs ahead of it. MTL needs the frame 498 µs before the first packet, to prepare the network card ([RL pacing](../performance/rl_pacing.md) explains why). The last possible moment is therefore 0.12 ms after the frame start.
The first packet of audio is due at the media time of its first sample, plus the delay. Captions are due at the frame start. `mtl_session_get_info()` gives the two numbers for your format as `start_offset_ns` and `lead_ns`.

**When a frame is received.** An RTP timestamp has 32 bits, so it starts again at 0 every 13 hours for video. MTL uses the time of arrival to find the right round, and then calculates `media_time` and `media_index`. The clock of the receiver may be wrong by up to 6 hours without harm.
But if the clock of the sender is wrong, `media_time` is wrong by the same amount, because it is the sender's time.
A complete video frame is with you about one frame time after its media time, plus the delay of the sender and the network. A framework that asks for a latency needs this number.
Use `media_index` as it is, and do not calculate it from `rtp_timestamp`. That number is rounded, so a division gives the frame before in half of the cases at 59.94.

### 23. IPMX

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

**A source with its own clock.** MTL lets frames begin only at its own frame starts. A source that is 50 ppm faster has one frame too many every 5.6 minutes, and it would be lost. With `MTL_SESSION_FLAG_SOURCE_CLOCK`, `media_time` is the moment the source began the frame, read on MTL's clock. MTL sends the frame `delay_ns` later and does not move it to a frame start.

**A receiver without PTP.** Do not use `media_time` to align streams, because the sender's clock is not yours. `st_sender_media_time()` calculates the time on the sender's clock from the last report.

```c
struct ipmx_rx_sr_info sr;
if (mtl_session_get_ipmx_sr_info(session, MTL_SESSION_PORT_P, &sr, sizeof(sr)) == 0)
  time = st_sender_media_time(sr.ptp_sec * ST_NS_PER_S + sr.ptp_ns, sr.rtp_timestamp,
                              frame->rtp_timestamp, 90000); /* audio: 48000 */
```

The packets, the reports and the SDP come from pull request [#1953](https://github.com/OpenVisualCloud/Media-Transport-Library/pull/1953), which covers progressive video and JPEG XS. Audio, ancillary data and sources with their own clock are not in it.

### 24. Ideas left out, and why

Each of these ideas solves a real problem. Each has a smaller answer that is enough for the programs we know.

| Idea | What it would give | Why it is left out | What does the job |
|---|---|---|---|
| Submit takes the frame away from you | one call less in a send loop | every other case then needs a rule of its own: a submit that fails, a frame for three outputs, a received frame | "what you acquire, you release" |
| A queue of results | results without acquiring a frame | a second loop, a flag, and a program that does not read runs out of frames | the frame tells it, and the counters |
| One queue for frames, results, clock and errors | one place to wait for everything | a second way to do everything | one `wake_fd` for all sessions |
| Stop and start | another thread ends a wait | a third state with rules for each call | short timeouts, or `wake_fd` |
| Numbered tokens instead of pointers | a call with an old frame fails safely | every program that keeps a pointer changes. With pointers most mistakes are caught | pointers, checks, and `-EBUSY` from free |
| Several media modes (next time, index, instant, own clock) | the program gives a frame number or a time, as it likes | an index becomes a time with one helper | one time, 0 for "next"; one flag for IPMX |
| Groups of sessions that start together | one start call for video, audio and captions | sync needs the same start value, not the same start call | `st_common_start()`, also between processes |
| A choice of rules for late frames | send late, move or drop | sending late breaks the next frame | a frame with a time is dropped, one without is moved |
| Packets as a further kind of frame | RTP packets through the same calls | the frame calls get many fields that frame users never need | the session-level API |
| A text field for rare options | few fields, any option | a typing error is found only when the program runs, and no compiler knows the names | fields, and the session-level API for the rarest |
| A call for hundreds of sessions at once | fewer calls | it saves under 0.5 % of a core (estimate) | a loop |
| An own set of error numbers | the same numbers on every system | programs already use errno | errno, causes, and a sentence |
