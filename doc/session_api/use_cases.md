# What Programs Do with MTL

This list is the yardstick for [the session API](session_api.md). It names what programs do with MTL, says how well the new design serves each of them, and which calls do the work.
The verdicts are for the finished design, with all steps of [evolution.md](evolution.md) done. MTL does not contain it yet, and no program here has sent a packet with it. We judged by reading the headers and by writing the main loops of the difficult cases, which compile.
Most programs are easy or possible. The gaps are GPU memory filled by the network card, codecs on slices, hundreds of small receivers, and unusual frame rates.

| Section | Easy | Possible | Hard | Not possible | Cases |
|---|---|---|---|---|---|
| 1. Files | 4 | 5 | 0 | 0 | 9 |
| 2. Live sources and outputs | 4 | 4 | 0 | 0 | 8 |
| 3. Processing | 3 | 5 | 1 | 1 | 10 |
| 4. Forwarding | 3 | 2 | 0 | 1 | 6 |
| 5. GPU, codecs, special memory | 2 | 3 | 1 | 3 | 9 |
| 6. Speed and scale | 3 | 4 | 0 | 2 | 9 |
| 7. Frameworks, languages, control | 3 | 9 | 0 | 0 | 12 |
| 8. When something goes wrong | 5 | 3 | 0 | 0 | 8 |
| **Sum** | **27** | **35** | **2** | **7** | **71** |

What the verdicts mean:

- **Easy:** the loop of [the first program](session_api.md#4-the-first-program) and one or two calls or fields more.
- **Possible:** it works, but there is a limit, or real work that MTL cannot do for the program.
- **Hard:** it needs a trick or a lot of code, or an important part is not proven.
- **Not possible:** it needs the session-level API, or an idea for later.

## What it cannot do

"Later" means that the idea is in [the list of ideas](evolution.md#20-ideas-for-later).

| Cases | What does not work | Why | What would help |
|---|---|---|---|
| G1, G4 | The network card writes into GPU memory | No field asks for it. The card must split header and picture | Pull requests #2064 to #2066, and a field for the kind of memory. Later |
| G7 | Compressed video in slices | Sessions and codec plugins take whole frames | Your own packets with the session-level API. Later |
| W6 | Forward packets | A frame does not keep the gaps and times of its packets | The session-level API |
| P7, S7 | Hundreds of multicast receivers on one port | MTL joins at most 60 groups per port, and has at most 180 ANC sessions on a core | Later |
| S8 | 240 fps and other unusual rates | `enum st_fps` ends at 120 | A field for the rate. Later |
| P10 | Slices in and out with good packet timing and less than a frame of latency | A frame leaves only at a frame start. The input lines arrive just after it | `SOURCE_CLOCK` gives a free start, but receivers of plain ST 2110 expect frame starts |
| G3 | The network card reads GPU memory: not proven | Nobody has tried it, and the memory type is in an open pull request | A test with #2064 |

Some cases below are possible, but one part of them is not:

- **Follow an unknown format (L8).** The state says that the format is wrong, but not which one arrives. Without a new SDP the program cannot follow. Later.
- **Repair a damaged picture (E5).** `cause` and the packet counts say that something is missing, but not which lines. Later.
- **Write the SDP of a sender (C5).** Only IPMX has a call for it. Other programs write the text from `mtl_session_get_info()`. Later.
- **Start without huge pages (C10, C11, C12).** `kernel:lo` needs no special card, but it does need huge pages. Later.
- **A frame in a fixed place of shared memory (C3).** MTL chooses which buffer it fills next. Later.

## 1. Files

| ID | Program | Hard part | Verdict | How |
|---|---|---|---|---|
| F1 | Play a video file in a loop | read ahead, because a disk is sometimes slow | easy | `frame_count` up to 64: about one second is read ahead |
| F2 | Play video, audio and captions of one file | all in sync; the last frames are not cut | easy | `st_common_start()`, a time for each submit, free with a timeout: [file_av_anc.c](sketch/samples/file_av_anc.c) |
| F3 | Playlist without a gap | the format can differ | possible | Same format: same loop. Another format: create the next session early; for a moment both need bandwidth |
| F4 | Jump, pause, slow motion | throw away the queue; hold a picture; audio stops | possible | `mtl_session_flush()`, new times. Keep the frame and submit it again. Acquire and release a spare frame to wait. Send silence |
| F5 | Record one stream | slow disk; which frames are missing, and why | easy | `frame_count` 64, gaps in `media_index`, `frames_lost[]` by cause |
| F6 | Record video, audio and captions | in sync later | easy | One loop per stream. Write `media_time` beside each frame |
| F7 | Record 2160p59.94 or 4320p without a CPU copy | aligned memory; many frames under way | possible | Frames start at a page. Release when the write is done. The file has the format of the network |
| F8 | Instant replay, time shift | hundreds of frames | possible | `config.memory` and your pool: change `addr[]` before the release. You manage the pool; one minute of 1080p is 19 GB |
| F9 | Play a mapped file without a copy | the card reads the memory of the file | possible | `mtl_memory_add()`, then `addr[]`, as in [your_memory.c](sketch/samples/your_memory.c). Format of the network only. Files on a normal disk: not tried |

## 2. Live sources and outputs

| ID | Program | Hard part | Verdict | How |
|---|---|---|---|---|
| L1 | Camera or SDI card to network | the picture is late by one frame; another clock | possible | `delay_ns`, `st_frame_index_follow()`, card memory in `addr[]`. A free clock loses or repeats a picture now and then |
| L2 | The same with the least latency | slices | possible | `slice_lines`: [slices.c](sketch/samples/slices.c). The camera must follow the clock of MTL. Own memory of a card: step 8 |
| L3 | Network to SDI, HDMI or a display | another clock | easy | At each output picture: acquire with timeout 0, else keep the old one. Audio needs your resampler |
| L4 | Monitor of one stream | newest picture; show "no signal" | easy | Acquire until nothing is left. After a timeout `mtl_health()`: [rx_video.c](sketch/samples/rx_video.c) |
| L5 | Multiviewer: 16 to 64 inputs | few threads; inputs come and go | possible | As L4 for each input, one thread. Scaling is yours. More than 60 multicast inputs need a second port |
| L6 | Graphics, scoreboard, clock | know the deadline | easy | Submit with a time. `margin_ns` tells the reserve, `lead_ns` and `start_offset_ns` the deadline |
| L7 | Test pattern, black and silence | runs for months | easy | Submit with time 0. After `-EIO` free and create again |
| L8 | A source that changes its format | the receiver must notice, and follow | possible | New here: the cause `format` tells it. `mtl_session_config_from_sdp()` and a new session follow. Without an SDP: no |

## 3. Processing: receive, change, send

| ID | Program | Hard part | Verdict | How |
|---|---|---|---|---|
| P1 | Logo, colour or crop on one stream | keep the media time | easy | Draw into the received frame, submit it with its `media_time`: [forward.c](sketch/samples/forward.c) |
| P2 | Frame synchronizer | repeat or drop pictures and samples | possible | Submit the newest input with time 0, again if none came. Wait as in F4. Audio needs your resampler |
| P3 | Mixer or switcher | same moment from all inputs; one is late | possible | Compare `media_index`, wait until a deadline: [mixer.c](sketch/samples/mixer.c). Finding the pictures takes about 20 lines |
| P4 | Clean switch between two inputs | exactly at a frame | possible | Follow both as in P3, submit the frame of the chosen input. Both need the same format and clock |
| P5 | Standards converter | rates differ | possible | Hold the input pictures around each output time. Scaling and mixing are yours |
| P6 | AI analysis: receive, detect, send metadata | result of an older picture | possible | Submit ANC with the picture's `media_time` and a long `delay_ns`. Send empty frames for skipped pictures |
| P7 | Audio mixer: hundreds of streams, 1 ms | calls per second; same moment | not possible | Up to 60 groups per port: a ring by `media_index` and a timer. More: later. 1 ms in total is not proven |
| P8 | Audio delay, channels, loudness | exact sample positions | easy | Change the samples in the received frame, submit it with `media_time` plus the delay |
| P9 | Captions, SCTE-104, timecode | exact picture | easy | An ANC session with the `media_time` of the picture. MTL does not encode the content |
| P10 | Low-latency processing with slices | read and send at the same time | hard | `mtl_frame_wait_lines()`, work, `mtl_frame_set_lines()`. The output waits for a frame start, or its packets are late |

## 4. Forwarding

| ID | Program | Hard part | Verdict | How |
|---|---|---|---|---|
| W1 | One input to one output | no copy | easy | Submit the received frame: [forward.c](sketch/samples/forward.c) |
| W2 | One input to several outputs | free after the last output | easy | Submit it to each output. MTL counts the readers |
| W3 | Join two redundant paths, send one | must stay simple | easy | An address in `leg[1]` of the receiver, then as W1 |
| W4 | Gateway to SRT, NDI, RTMP, WebRTC, MXL or shared memory | the other side holds the memory | possible | New here: up to 64 frames, released from any thread. For more, your pool as in F8. MXL: see C3 |
| W5 | Gateway from those to ST 2110 | irregular input | possible | [live_sink.c](sketch/samples/live_sink.c) makes the times. Hold pictures as in F4. Audio needs your resampler |
| W6 | Forward packets | packets, not frames | not possible | The session-level API |

## 5. GPU, codecs, special memory

| ID | Program | Hard part | Verdict | How |
|---|---|---|---|---|
| G1 | Receive into GPU memory from the card | header split | not possible | Needs #2064 to #2066, and a field in the configuration |
| G2 | Receive in host memory, upload to the GPU | upload while the next frame arrives | possible | Memory known to the GPU driver in `config.memory`. Release when the upload is done, from its callback. Not tried |
| G3 | Render on the GPU, send without the CPU | the card reads GPU memory | hard | `slice_lines` = height, submit early, release in the GPU callback. Needs #2064. Not tried |
| G4 | Receive, process, send, all in GPU memory | no thread waits for the GPU | not possible | The receiving half is G1. In host memory that the GPU can use: as G2 and G3 |
| G5 | JPEG XS with a plugin of MTL | hidden from the program | easy | `media` = `MTL_SESSION_COMPRESSED`, and `codec`. The loop is the same |
| G6 | Compressed data of the program's codec | size changes per frame | easy | A codestream `frame_fmt`, and `data_size` per frame. `codestream_size` is the largest. MTL copies it |
| G7 | A codec that works on slices | less than a frame of latency | not possible | Your own packets with the session-level API |
| G8 | Pixel formats | conversion once, or none | possible | MTL converts many formats. NV12, P010, P210 and your own: convert from the network format yourself |
| G9 | DMA-BUF, memfd, V4L2, DRM | address and lifetime | possible | `mmap()`, `mtl_memory_add()`, then `addr[]`; `index` finds your buffer. Not every driver memory can be mapped |

## 6. Speed and scale

| ID | Program | Hard part | Verdict | How |
|---|---|---|---|---|
| S1 | Many 1080p streams, 100 to 400 Gb/s | calls and memory bandwidth | easy | The same loop: two or three calls per frame. `cpu` in the info and `core_busy` show a full core |
| S2 | 2160p119.88 and 4320p59.94 | more than one core; copies are expensive | possible | No copy with `addr[]`. Receiving 4320p59.94 on two legs needs a DMA engine. No slices |
| S3 | One picture in four streams | four sessions belong together | possible | Submit with the same time. Receive: match `media_index`. One whole picture in memory needs a copy |
| S4 | A thread that never sleeps | no system call | easy | Acquire with timeout 0 |
| S5 | One thread for everything | no wait hides another event | easy | One `wake_fd` for all sessions: [poll_loop.c](sketch/samples/poll_loop.c). Free with timeout 0 when `frames_under_way` is 0 |
| S6 | Two NUMA nodes, several cards | all on the same side | possible | MTL places its side. `numa_node` in the info; pin your threads. `mtl_init()` with `MTL_FLAG_NOT_BIND_PROCESS_NUMA` |
| S7 | Hundreds of audio and data streams | small sessions must be cheap | not possible | The loop works, with a timer. Creating more than 60 multicast receivers per port fails. Later |
| S8 | 240 fps, machine vision | unusual sizes and rates | not possible | Any size works, but no rate above 120. Not in the list of ideas |
| S9 | Generator and analyser | exact counters, timing, faults | possible | `TIMING_PARSER`, `margin_ns`, `mtl_get_values()`. Faults on demand: later |

## 7. Frameworks, languages, control

| ID | Program | Hard part | Verdict | How |
|---|---|---|---|---|
| C1 | FFmpeg input and output | FFmpeg owns the loop and the buffers | possible | Buffers of FFmpeg in `addr[]`, as F8; `opaque` keeps the reference. Audio is copied |
| C2 | GStreamer source and sink | latency, flush, long-lived buffers | possible | As C1. Times from [live_sink.c](sketch/samples/live_sink.c), `mtl_session_flush()`, `wake_fd` to unlock |
| C3 | OBS, PipeWire, MXL | another clock; shared memory | possible | New here: `addr[]` can be shared memory. MXL wants frame *k* in a fixed place, so copy once |
| C4 | Python, Rust, C++, C# | no foreign threads, no unsafe memory | possible | No callbacks. Rust can be safe by its types. Python must refuse a release while a view exists |
| C5 | NMOS node, or another remote control | change from another thread | possible | `mtl_session_config_from_sdp()`, `mtl_session_update()`. You write the SDP of senders. An update can wait for ARP |
| C6 | IPMX sender and receiver | reports, SDP, no PTP | possible | The flag `IPMX` and [six calls](sketch/mtl_session_ipmx.h). Progressive video only; no reports for audio, no HDCP |
| C7 | Set up a session from an SDP text | what a user really has | easy | New here: `mtl_session_config_from_sdp()`. You add direction and memory format |
| C8 | Two parts of one process use MTL | who starts and stops it | easy | Each calls `mtl_open()` and `mtl_close()`, with the same ports |
| C9 | A service in a container or pod | stop signal, health, counters | easy | `wake_fd` or short timeouts, `mtl_health()`, `mtl_get_values()`: [monitor.c](sketch/samples/monitor.c) |
| C10 | Cloud or office computer | no fast card, no PTP | possible | `mtl_open("kernel:eth0")`. Packet timing is poor. Needs huge pages. Real TAI needs `mtl_init()` |
| C11 | A test in CI without a network card | the same program again | possible | `mtl_open("kernel:lo")`. Needs huge pages, which many CI containers do not have |
| C12 | The first hour of a new user | from nothing to a picture | possible | The program has about 40 lines. Before it: build MTL and DPDK, reserve huge pages |

## 8. When something goes wrong

| ID | What happens | What the program must be able to do | Verdict | How |
|---|---|---|---|---|
| E1 | The sender stops, or the cable is out | notice within a few frames, go on later | easy | Acquire returns `-ETIMEDOUT`, `mtl_health()` says why. MTL goes on by itself |
| E2 | One of two paths fails | go on, and tell somebody | easy | Nothing to do. The state is DEGRADED, `leg[]` and `mtl_get_event()` name the path |
| E3 | The program is too slow | know it, and catch up | easy | `margin_ns`, the causes `late` and `no_buffer`. `st_frame_index_at()` gives the next frame |
| E4 | The clock jumps, or PTP is lost | keep the streams together | possible | New here: `clock_ready` and `clock_jumps`. Take a new common start. MTL cannot judge a clock of yours |
| E5 | The network loses packets | use, repair or drop a frame | possible | `INCOMPLETE` and `cause`. `RETRANSMIT` works between two MTL programs only. The missing lines are not known |
| E6 | The queue or the card fails | start this session again | possible | `-EIO`: free and create, and tell your threads the new handle. A dead card can need a new process |
| E7 | The program ends, or crashes | leave nothing behind | easy | Free with a timeout, `mtl_close()`. After a crash the switch goes on sending for some minutes |
| E8 | A wrong setting | say which one, in words | easy | `mtl_last_error()` at create, `mtl_health()` for what arrives |
