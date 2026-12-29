# From Today's Pipelines to the Session API

[One Session API for ST 2110](session_api.md) describes the goal: two things, a session and a frame, for all kinds of media. This document describes the way there, in ten steps. Each step ships alone and is useful alone.

Part 1, [The path](#part-1-the-path), is for everyone who must decide whether to go this way. Part 2, [The steps](#part-2-the-steps), is for the people who review and build a step.
Nothing here is merged. The first two steps have open pull requests, the others are a design. "Today" means commit 5fa2961b8.

Statements about today come from reading the code, unless the text says "measured", "calculated" or "estimate". The parts with the most risk were tried before this was written, and the chapters say what each **prototype** showed. Only slices and the end of a stream ran on a network card. For all other parts nothing is proven for the packet timing on the wire.

## Part 1: The path

### 1. Why the new API stands on today's code

Today most programs use the **pipeline API**: `st20p` for video, `st22p` for compressed video, `st30p` for audio and `st40p` for ancillary data (ANC). Below it is the **session-level API** (`st20_tx_*`, `st30_rx_*` and so on), whose code builds, paces and receives the packets.

`mtl_session.h` becomes a thin layer on top of the four pipelines. It translates the configuration and the frame, and calls what is there. Then the pipelines get better below it, step by step.

![A second engine means two of everything for years; one engine with a new API on top keeps one of each](../png/session_api/two_ways.svg)

Two other ways were studied.

**A second engine beside the old one.** The estimates of its work packages add up to about 96 000 changed lines. Both engines would have to live for two more years, and a user would gain nothing before he moves his program.

**A new core, with the old API as a layer on top of it.** The code inside would be clean earlier. But the core must be complete before the first program gains anything, and the layer must imitate 83 flags, all callbacks and their exact times. A mistake in it would hit every program of today, and after one release it would be thrown away.

A new API on top imitates nothing, and a mistake in it hits only programs that chose it. The common core still comes, but it grows out of tested code. Step 2 begins it, each later step adds to it, and [chapter 18](#18-after-the-switch-one-core) completes it.

### 2. Seven rules of every step

1. **Old programs do not change.** Until the switch no function, field, flag or default of the pipelines changes or goes away. Only a fix changes what an old program sees, and only where the old answer was wrong.
2. **New functions have one public name.** They appear in `mtl_session.h` only. The pipelines get them as internal functions. An earlier version of this plan would have added 59 public functions to the pipelines, to be deleted one release later.
3. **All media, written once.** New code goes into the shared part of step 2, not into four copies. A step is complete when all four pipelines have it, or when its chapter says why one does not need it.
4. **One objective and its proof.** A pull request touches one thing. Its objective fits in one sentence, and it brings the proof that this is a good way to go.
5. **Useful alone.** After each step MTL can be released, and the work can stop there.
6. **The work is in the pipelines.** The sessions below them, and above all their tasklets, stay almost as they are. Chapter 4 lists every exception.
7. **A tasklet never blocks.** A **tasklet** is a function of MTL that runs in a loop on a pinned CPU core, together with those of many other sessions. No step adds a mutex or any other wait to a tasklet, and step 2 removes the one that is there for every frame.

Rule 4 is what makes a step reviewable. Size is no criterion: a pull request may change 10 000 lines if they all serve one objective. The reviewer reads the objective first, then the proof, then the code. What counts as proof depends on the kind of change.

| Kind of change | Proof |
|---|---|
| Fix | a test that failed before |
| Refactor | the test cases pass unchanged, no public header changes, and the packets of the old and the new build are the same |
| Change on the data path | a measurement before and after, on the same machine, as [perf_compare.md](../development/perf_compare.md) describes, with the packet timing at the receiver |
| New API | a program that gets shorter, or can do what it could not do before |

### 3. The ten steps

![Ten steps in four groups, Foundation, Answers, Completeness and The switch, lead up to one API, and each step is shown with what it gives](../png/session_api/ten_steps.svg)

| # | Step | What a user gets | State |
|---|---|---|---|
| 1 | [Fix what is wrong](#6-step-1-fix-what-is-wrong) | what MTL reports is true | part of it in draft PR #2016 |
| 2 | [One frame pool, no lock](#7-step-2-one-frame-pool-no-lock) | no program thread can stop the packets; later steps are written once | first half: draft PR #2069 |
| 3 | [The new API](#8-step-3-the-new-api) | one header for all media, a start in one line, a reason for each failure | prototype of an earlier form |
| 4 | [Every frame has an answer](#9-step-4-every-frame-has-an-answer) | was it sent, by what margin; forwarding without a copy | prototype |
| 5 | [One meaning of time](#10-step-5-one-meaning-of-time) | audio, video and captions in sync | prototype |
| 6 | [State and causes](#11-step-6-state-and-causes) | what is wrong, why, and where to look | prototype against a model |
| 7 | [Memory](#12-step-7-memory) | your own memory, more frames, less copying | prototype |
| 8 | [Slices](#13-step-8-slices) | send and receive before the frame is complete | prototype, on a network card |
| 9 | [No holes](#14-step-9-no-holes) | SDP, fast metadata, what plugins need | SDP reader: prototype |
| 10 | [Everything moves](#15-step-10-everything-moves) | samples, plugins and tests use the new API | not started |

From step 3 on the new header is in `include/experimental/`. It contains only what works, and each step adds its part: a call, a field or a flag. So no field says "sent" when MTL does not know it. A user can write his program early, and we see early whether the API is right.

### 4. What depends on what, and what changes below

![Steps 1 and 3 can start now; step 4 needs 2 and 3; step 7 needs 4, and step 8 needs 7; only step 10 needs all the others](../png/session_api/step_order.svg)

| After | What MTL has gained if the work stops here |
|---|---|
| Foundation, steps 1 to 3 | Known bugs are fixed, the state code exists once, and new users have a small API. |
| Answers, steps 4 to 6 | A program knows what happened to each frame, and why. It can forward without a copy, and keep its streams in sync. |
| Completeness, steps 7 to 9 | Only programs that build or read RTP packets, and those with a few special options, still need the session-level API. |
| The switch, step 10 | A new user sees one API everywhere. |

![mtl_session.h stands on the pipelines, the pipelines stand on the session-level API, and each layer keeps its users until the switch](../png/session_api/end_layers.svg)

**Below the pipelines** the ten steps need this, and nothing else:

| What | Where | Lines | Step |
|---|---|---|---|
| A status in the TX metadata: "packets of this frame may be lost" | stored when a recovery or a link loss throws packets away (`tv_drop_sw_pkts()`), and when an ANC frame is refused; never in normal sending | 14, and 3 new fields | 4 |
| The two settings that part the RTP timestamp from the send time, which `st20` already has, for compressed video | a field and a flag in `st22_tx_ops`, copied at create | about 4 | 5 |
| The same for ANC | a field in `st40_tx_ops`, added where the RTP timestamp is made, once per frame | 2 | 5 |
| Two fixes of the video receiver: which counter a packet without a frame gets, and a check that a packet lies inside the picture | `rv_pkt_find_slot()`, `rv_st20_pkt_check_payload()` | small | 1 |
| Counters that name the reason, where two reasons share one counter today | the receive functions, instead of the counter that is there | small, not tried | 6 |
| "Give the session another buffer with this release" | a new internal function of the video receiver, called by the program's thread | 20 | 7 |
| Up to 64 video frames, and frames that start at a page | the checks and the allocation at create, for sending and receiving | small, not tried | 7 |

The first three are agreed. The others are new in this version of the plan. None of them adds a wait or a system call to a tasklet.

IPMX is not a step. It stands beside them, see [chapter 16](#16-ipmx-beside-the-steps).

### 5. One program, before and after

This is the send loop of a program today. The full program is [tx_video_today.c](sketch/samples/tx_video_today.c).

```c
while (!stop) {
  frame = st20p_tx_get_frame(tx);
  if (!frame) continue; /* a timeout, a stop or a dead session? */
  fill(frame);
  st20p_tx_put_frame(tx, frame);
}
```

It works after every step without a change. The new loop is [tx_video.c](sketch/samples/tx_video.c).

```c
while (!stop) {
  ret = mtl_frame_acquire(tx, &frame, MTL_MS(100));
  if (ret == -ETIMEDOUT) continue;
  if (ret < 0) break; /* the session has failed */
  if (frame->cause) report(frame); /* how the frame went that was here before */
  fill(frame);
  mtl_frame_submit(tx, frame, 0);
  mtl_frame_release(frame);
}
```

The larger difference is around the loop. Today's program has two callbacks with atomic counters, and still cannot say which frame was late.

| Program | Lines of code before | after |
|---|---|---|
| Start of MTL, in statements | 10 | 1 |
| Forward one input to several outputs, no copy | 38 in an earlier form of this API, 13 of them for counting the readers | 15 |
| All numbers of MTL for a monitor | not possible in general | 21 |

## Part 2: The steps

A **slot** is the memory and the state of one frame inside MTL. A session has a fixed number of slots.

Each chapter has the same parts: **Objective**, **Today**, **Change**, **Proof**, and where it matters **Prototype** and **Old programs**. **Proof** says what must be shown before the step is merged, and which result would make us stop or change the way. The existing tests must always pass and are not named again.

### 6. Step 1: Fix what is wrong

**Objective.** What MTL reports is true.

**Today.** Some answers of the pipeline API are wrong. Draft PR [#2016](https://github.com/OpenVisualCloud/Media-Transport-Library/pull/2016) fixes about 30 bugs of the sessions and the pipelines, for example an aborted frame that wakes no waiting `get_frame`. The table lists what is still open in the pipelines after it.

| # | What is wrong | Where | Fix |
|---|---|---|---|
| a | RX returns frames in the wrong order after the program put two frames back in another order. Measured with `st30p` and 3 frames: 3, 5, 4. | `rx_st30p_next_available()` and the same code in the other three | number a slot when it is filled; get takes the oldest |
| b | `ST40P_TX_FLAG_USER_TIMESTAMP` without `USER_PACING` has no effect. | `tx_st40p_next_frame()` | pass the timestamp for either flag |
| c | With two legs or RTCP, a received frame can carry the `opaque` of another buffer. | `rx_st20p_query_ext_frame()` | take `opaque` from the session in `rx_st20p_frame_ready()` |
| d | User metadata is dropped when the program sends its own memory. | `st20p_tx_put_ext_frame()` | copy it as `st20p_tx_put_frame()` does |
| e | A `linesize` in `st_ext_frame` is ignored without conversion, and the picture is skewed. | `st20p_tx_put_ext_frame()`, `rx_st20p_query_ext_frame()` | print a warning if it differs from the session's |
| f | The time to add for a block timeout is counted down second by second, and overflows for `UINT64_MAX`. The wait then ends at once (measured). | `timespec_add_ns()` | divide, and treat `UINT64_MAX` as "no limit" |

Five more were found for this plan, and each has a test that fails today. The new state (step 6) counts what the sessions count, so they come first.

| # | What is wrong | Measured | Fix |
|---|---|---|---|
| g | When the program holds all video frames, the packets of the lost picture count as good and redundant. | 4319 of 4320 packets, on a session with one leg | count them as "no buffer" in `rv_pkt_find_slot()` |
| h | `stat_frames_dropped` stays 0 when the program holds all frames, the case that it is made for. | 0, with 2 pictures lost | add the counter of the session |
| i | A damaged ANC frame is `COMPLETE`: a parity error, more than 20 ANC packets, or a lost last packet. | all three | remember in the slot that something is missing |
| j | A 2160p stream in a session for 1080p gives frames that are `COMPLETE` and wrong. A 720p stream looks like lost packets. | 50 of 50 complete, 0 right | refuse packets outside the picture; count nothing as lost if all came |
| k | The PTP state "locked" depends on how often the log is written. | the same clock: locked with one period, not with another | test the present offset. Nothing reads this state today, but step 6 will |

**Change.** One fix per row. Row a waits for step 2, because it is then one change in the pool instead of four copies. Rows b and c come from reading the code only, so the failing test must first show that the bug is real.

**Compatibility.** No API changes.

**Proof.** Every row has a test that failed before. There are four independent objectives.

| Objective | Rows | Proof | Stop or change if |
|---|---|---|---|
| RX frames come in order. | a | The test with 3, 5, 4 passes for all four pipelines. | with several codec threads a get waits for an older frame; order must not cost a wait |
| Data given with a frame arrives. | b to e | Two open frames keep their own `opaque`. The metadata reaches the receiver. The RTP timestamp is the given one. | the `linesize` warning appears in a correct program |
| The counters and states are right. | g to k | The five tests turn green. | a stream in use has packets that the new check of row j refuses. A stream of the same width and more lines still looks complete |
| A wait lasts as long as asked. | f | A wait with `UINT64_MAX` lasts until a frame comes. | |

Other bugs in the sessions are not part of this plan. Chapter 19 lists those that we found.

### 7. Step 2: One frame pool, no lock

**Objective.** The code that hands frames between threads exists once, and it never stops a tasklet.

**Today.** The code that finds a slot, claims it, waits for one and wakes the waiting thread exists eight times: four pipelines, two directions. The copies had drifted apart. A lost wake-up existed only in `st22p` TX, and the missing wake-up after an abort had to be fixed in four files.

![The same frame state code exists eight times today; one module replaces it, and each pipeline keeps only what is its own](../png/session_api/one_pool.svg)

There is a worse problem in all eight. When a session has a blocking get, the tasklet locks a mutex for every frame, to wake the waiting thread. If the operating system takes the CPU from a program thread that holds this mutex, the tasklet waits for it, and all sessions on that core stand still.

![Today the tasklet and every session on its core stand still while a preempted thread holds the mutex; after step 2 the tasklet stores an atomic, wakes the thread if it sleeps, and goes on](../png/session_api/no_lock.svg)

**Change, first pull request.** Draft PR [#2069](https://github.com/OpenVisualCloud/Media-Transport-Library/pull/2069) moves this code to `lib/src/st2110/pipeline/st_frame_pool.[ch]`. `struct st_frame_pool` holds the slots, and `struct st_frame_waiter` is one place where threads wait.
Each pipeline keeps its own list of states. Behaviour that differs between the pipelines is not hidden: it has a name in `enum st_frame_wake` and `enum st_frame_wait_end`. The late check, the flush at free and the callbacks stay in the pipelines.

**Change, second pull request.** `st_frame_waiter` gets a wake without a lock. The tasklet adds one to a counter, and looks whether a thread sleeps. Only then it makes one system call that wakes the thread, and does not wait for it.
The waiting thread reads the counter, looks for a frame, and sleeps only if the counter has not changed since. So no wake is lost. The mutex that remains is between program threads.
A converter plugin has the same problem: MTL calls it in the tasklet, and the sample plugin locks a mutex there. Converters get the blocking get that encoders and decoders have already, so they need no lock in the callback.

**Compatibility.** The only change in `include/` is the flag for converters, off by default. The text of #2069 lists three small differences inside the library, none of them in a return value of a working session.

**Proof.** #2069 stands on #2016, so #2016 must be merged first. Only its last five commits are new: the pool, then one commit per pipeline.
Shown: no test case changes, and `lib/` gets 1026 lines more and 1701 fewer. Reported in the pull request: 14 new tests of the pool, clean under ThreadSanitizer; the same results from old and new code in 20 000 random sequences for each of the eight files; no change of the frame start time of `st20p` at 576p50 on an E810.
Still missing: throughput and CPU load, before and after.

**Prototype of the wake.** Microbenchmark, time for the tasklet per frame, median (two runs):

| | Today, mutex | New, futex |
|---|---|---|
| no thread waits | 34 to 42 ns | 24 ns |
| a thread sleeps | 1.5 to 1.7 µs | 1.4 µs |
| the waiting thread lost its CPU at the worst moment | 2.4 ms, at most 4.5 ms | 0.2 µs, at most 0.3 µs |

All unit tests that passed before still pass, ThreadSanitizer reports nothing, and a model of all orders in which up to three threads can wait finds no lost wake. The Windows half was not compiled.
The system call takes short locks inside the Linux kernel. On a normal kernel it cannot sleep there. On a kernel with PREEMPT_RT it can. If somebody needs that kernel, the waiting thread can take short naps instead, and the tasklet makes no system call at all.

We change the way if this measurement shows a loss, or if a later step needs a special case per pipeline inside the pool. The pool would then not be the common part.

### 8. Step 3: The new API

**Objective.** A new user learns one small API for all media.

**Today.** A user sees four prefixes, eight ops structs and three frame structs. A create that fails returns NULL, and the reason is only in the log. The first program needs ten statements and about 40 fields to start MTL.

**Change.** One file on top of the pipelines translates the configuration and the frame. It has no thread, no queue and no timing of its own. If it needs one, something is missing below, and belongs there.

| `mtl_session.h` | Pipeline API |
|---|---|
| `media`, `dir`, `leg[]` | which pipeline and direction, and its `port` |
| `video.frame_fmt`, `video.wire_fmt` | `input_fmt` or `output_fmt`, and `transport_fmt` |
| `codec`, `audio`, `anc`, `frame_count` | the fields of the same meaning |
| acquire, submit, release | get, put, put (RX) or put abort (TX) |
| `mtl_session_update()` | `*_update_destination()`, `*_update_source()` |
| `struct mtl_frame` | filled from `st_frame`, `st30_frame` or `st40_frame_info` |

- **Submit keeps the frame yours** from the first day, because every program would have to change otherwise. Before step 4 a frame can be submitted once, to its own session, and the put runs in the release.
- **`wake_fd`** needs nothing new below: the callback `notify_frame_available` of each pipeline writes to it, without blocking. A test with two sessions and one descriptor loses no wake.
- **`mtl_open()`** makes the parameters of `mtl_init()` from one line of text. In one process the first call starts MTL and later calls join, so two plugins can share it. DPDK starts only once per process, so MTL stays until the process ends (issue [#1341](https://github.com/OpenVisualCloud/Media-Transport-Library/issues/1341)).
- **`mtl_last_error()`** keeps the reason of the last failure for each thread. The places in create and init that write an error to the log today also store it.
- **The library gets a version in its filename.** In v26.01 a field was inserted in the middle of an ops struct, and old binaries had every later field at the wrong place. In v26.09 `st20_rx_user_stats` grew from 416 to 464 bytes (measured), so MTL writes behind the buffer of an old binary.
  The new structs carry their size. The old structs are frozen from this step on, and a compile-time check guards them.
- The types that both APIs share, such as `enum st_frame_fmt`, and the helpers such as `st_frame_convert()` get a header of their own, and codec plugins get one too. Otherwise the pipeline headers could never go.

**Prototype.** An earlier form of the header works on today's pipelines with one file of 668 lines, about half of them copying fields. Video, compressed video, audio and ANC each went through a loopback without a network card, 60 of 60 frames with the right content and number.
`mtl_open()` has a prototype of 152 lines: the text is read, and the errors list the ports of the computer. It ran with a replacement for `mtl_init()`. Two legs, conversion and late frames were not tried.

**Proof.** The first sender and receiver run in CI on `kernel:lo`, without the parts that come later: the cause of a frame (step 4), the sentence of `mtl_health()` (step 6). Each wrong setting of a list gives a sentence that names the field. The time per acquire and submit of the layer is measured.

We stop if the layer needs a thread or a queue.

### 9. Step 4: Every frame has an answer

**Objective.** A program knows for each frame whether it was sent and by what margin, and MTL knows for each frame who still uses it.

**Today.** `notify_frame_done` means "the buffer is free". It does not say that the frame left on time.

- `tx_st20p_frame_done()` and the same function in the other pipelines write `COMPLETE` for every frame that was not dropped, also for one that left almost a frame late.
- `notify_frame_late` names no frame. With `USER_PACING`, video and ANC do not report a late frame at all unless it is dropped.
- A frame that was lost because the link failed counts as sent.
- A program that forwards one input to several outputs counts the users itself.

**Change.** Two small things in every slot. The list of causes comes with this step or with step 6, whichever is first. Until step 5 a forwarder submits with the time 0.

**A count of users.** Acquire sets it to 1. Each submit adds 1. Release and the end of each sending subtract 1. Whoever brings it to 0 gives the slot back. The first submit of a frame to its own session sends the slot itself. Every other submit takes a free slot of the sender and points it at the same memory, as today's `EXT_FRAME` does.

**The news.** When a frame ends, the pipeline writes the cause, the margin and the times into the slot. The next acquire returns the slot whose news is oldest, and copies them into the frame.

- The outcome, the planned start and the margin are made in the pipeline. It knows when the session asked for the frame. Only "packets of this frame were thrown away" must come from below (chapter 4).
- Free waits until every user is gone, with the timeout of the caller. Today `st20p_tx_free()` waits with fixed sleeps and can cut frames that are queued far ahead.
- For audio and ANC, "sent" means that the packets are built. They still wait in a ring, and a queue reset can discard them. These sessions do not know more.

**Prototype,** for `st20p`, on a loopback with 640x480p25 and no network card. The count is a file of 51 lines; all changes together, with those of step 7, are 342 lines more and 6 fewer. Each further pipeline needs 60 to 100 lines (estimate). No session tasklet changes.

| Test | Result |
|---|---|
| one input to one and to three outputs, by reference | 100 of 100 pictures on each output, right and in order |
| the same frame sent twice by one sender and once by another | all right, one news for each frame |
| three outputs, one of them stuck | the two others: 100 of 100. The stuck one took 3, then `-EAGAIN` |
| free of the input while the stuck output still reads | `-EBUSY` after the timeout, and the session goes on |
| release twice, release before and after the sendings end | an error and no harm; the slot comes back exactly once |
| all of it again with conversion, with memory of the program, and with a forced copy | no failed check |

A broken build that does not count the other senders sent wrong pictures, and the test found it. In a model with three output threads and 120 000 sendings, ThreadSanitizer reports nothing, and it finds each of three mistakes that were built-in on purpose.
Three submits took 12 µs at most by reference, and 0.2 to 0.5 ms with a copy or a conversion.

**What the prototype taught**

- **A stuck output must not stop the input.** With 3 frames in the receiver, one stuck output held all of them, and no output got pictures. So MTL always keeps two free frames for the receiver: a submit that would take one of them returns `-EAGAIN`. This rule is not built yet.
- **If the card cannot read the memory, submit copies** (about 15 lines). `zero_copy` in the session info tells it. Memory of the program is refused instead, because who brings memory wants no copy.
- **All video senders must work in the `EXT_FRAME` mode of today,** because any slot may have to send memory of another session. After a link loss this mode keeps frames longer. A network card must show the effect.
- **The last release can happen in the tasklet of a sender.** For a received frame it takes no lock (read). It must also stop free from ending the other session in that moment.
- **Two senders that lend to each other and are both stuck** wait for each other. At its timeout, free first drops its own unsent frames, which gives back what it borrowed.
- For audio and ANC, submit copies. These frames are small. A frame for a codec plugin is counted until the plugin is done; this is not built.
- **A repeat must not hide an answer.** When a frame is submitted again, it needs a free slot. A slot that came back and was not acquired yet has news, and perhaps memory of the program. So it does not count as free, and submit returns `-EAGAIN` until the program acquires. The prototype still took such a slot when no other was left.

**The last frame.** A test on an E810 and an E830 showed that the last video frame before a pause is sent, but `st20p` does not report it, not even after 5 s. The driver gives back the memory of the last packets only when it sends the next ones.
So this frame comes back with the next one, or at free. For this frame free waits until its last packet was due. If the link is up then, the frame counts as sent.

**An earlier answer** was a queue of results. It took 184 lines in the pool and 149 and 185 lines in two pipelines, a flag, a new state and a new error code, and a program that did not read its results ran out of frames. The news in the frame need none of this.

**Proof.** The right cause on every path: sent, late, codec failure, link loss, queue recovery, flush and free. A forwarder with three outputs runs for 30 minutes without a lost or double frame. When one output gets stuck, the others go on. The counting passes ThreadSanitizer.
On a NIC also: link down on one leg, link down on the only leg for 2 s, reset of the VF, and three outputs at 2160p. Packet timing and CPU load as before.

We change the way if a picture stays in use longer than its last reader needs it.

### 10. Step 5: One meaning of time

**Objective.** One time per frame is enough to keep all streams in sync.

**Today.** MTL can keep video, audio and ANC in sync, but each pipeline needs other flags for it, and no plugin in the tree uses them all.

| Pipeline | Flags for an RTP timestamp that is exactly the frame's time |
|---|---|
| `st20p` | `USER_PACING` and `RTP_TIMESTAMP_EPOCH` |
| `st22p` | `USER_PACING` and `USER_TIMESTAMP` |
| `st30p`, `st40p` | `USER_PACING` |

With the default flags the RTP timestamps of video and ANC of one picture differ, by 56 ticks at 1080p59.94 (calculated). A camera, whose picture is complete only one frame time after it began, needs a negative `rtp_timestamp_delta_us`. `st22p` and `st40p` do not have that field.
A late frame is a problem as well. Even with `DROP_WHEN_LATE`, `tx_st20p_if_frame_late()` drops it only when it is a full frame time late. A frame that is 10 ms late is sent and overlaps the next one. It is reported `COMPLETE`, and for video and ANC no callback tells that it was late.

**Change.** The third argument of submit is the **media time**: the moment the content belongs to. MTL derives the RTP timestamp and the **send time**, when the first packet is due, from it. The rules are in [Two times of one frame](session_api.md#7-two-times-of-one-frame).

- The RTP timestamp comes from the frame number, rounded down, not from the send time.
- `delay_ns` moves the send time and leaves the RTP timestamp. MTL takes the first frame start that is not before media time plus delay. With `MTL_DELAY_ANY` it takes the next free one, which a forwarder needs: the time of a received picture is always in the past.
- An interlaced field keeps its place: a delay of an odd number of fields becomes one field longer.
- A frame that misses its send time is not sent, and the next one is on time. A second frame for the same moment is not sent either.
- With the time 0 MTL takes the next free frame start. The late rule of each pipeline needs one line for this. Without it every such frame was dropped in a test (197 of 197).
- MTL takes the frame start nearest to the media time, and nothing else. So two sessions with the same time always choose the same frame. For times that jitter, as those of a camera, the helper `st_frame_index_follow()` keeps to the next frame unless the time is more than 5/8 of a frame time away.
- A frame more than 1 s ahead is treated as today.
- The pipeline does all this with the flags that the sessions already have. It hands over a send time, and tells the session how far the RTP timestamp is from it.
- On RX, `epoch` of a frame is 0 today. It gets the number of the frame, for audio that of its first sample.

A program can have the sync today, if it sets the right flags and calculates the times. [sync_today.c](sketch/samples/sync_today.c) does it with the same helpers. This is where a program can start before any step is merged.

**Old programs.** The grace time of one frame and all RTP timestamps stay.

**Prototype.** The media time and the delay work in all four pipelines without a changed line below them. It took 35 to 52 lines in each pipeline and a shared file of 142 lines.
Unit tests read the RTP timestamps and the send times from the packets that the sessions built: all 11 rates, delays of 0, 1 and 2 frame times, interlaced video, gaps, late frames, and the moments at which the timestamps start again at 0. No value was wrong. At 23.98 and 119.88 this also ends an error of today, where 25 % of the video timestamps are one tick high.
The helper for times that jitter came later and is not in the prototype.
Compressed video needed a workaround, and ANC another one after a gap in the stream. The two small changes of chapter 4 shall replace them; they are not tried yet. `MTL_DELAY_ANY` is not tried either; it is today's `USER_TIMESTAMP` without `USER_PACING`. The time that MTL needs before the first packet must still be measured on a NIC.

**Proof.**

- The helpers and the RTP values equal exact integer arithmetic for every `enum st_fps`. The prototype has these tests.
- `multi_essence_sync_test.cpp` gets a case with one start time for video, audio and ANC.
- A sample sends the three from files. It has no time arithmetic of its own. A receiver finds the same RTP timestamp on video and ANC.
- A source of 60.0 pictures per second with jitter, in a session of 59.94, loses only the difference of the rates.
- The clock jumps by 37 s forward and back, and by 0.5 s back. With a new start time the stream goes on. Several processes with the same start value stay in sync.
- One plugin of a framework uses [live_sink.c](sketch/samples/live_sink.c).
- Measurement on a NIC: a late frame is missing, the next one starts on time, and the packet timing of old programs is as before.

We change the way if frames that programs put in good time are dropped as late. The last possible moment must then be known to the program before it puts, not only in the result.

### 11. Step 6: State and causes

**Objective.** A program, and the person who runs it, can always see what is wrong, why, and where to look.

**Today.** MTL has about 185 public numbers in six structs. No plugin, and neither the Python nor the Rust binding, reads one. They have no common names and no explanation. Many facts are only in the log: a codec that fails, a lost filter after a reset, the fallback to software pacing, the state of a link, and everything about compressed video. No program can see whether the clock is synchronized.

**Change.** [mtl_state.h](sketch/mtl_state.h) has one list of causes and six calls.

- **Tasklets only count.** Where one counter stands for two reasons today, there are two. Next to it the tasklet stores the time of the last packet of each leg.
- **An ordinary thread judges.** MTL has one that looks at the links every 100 ms (`mt_admin.c`). It compares the counters with those before, decides about the states, and writes events and log lines.
- **One table has all numbers,** with name, unit and help text. `mtl_get_values()` walks through it. A test compares the table with the document.
- **The numbers add up.** A test checks the two sums of [chapter 12](session_api.md#12-is-everything-all-right) while frames flow.
- Nothing is ever reset. The log keeps its own old values and prints the difference.

**Prototype.** The calls ran against a model of the library, with two threads that count and one that reads: the sum was right in all of 3 million reads, without a lock. 8 counters for each packet cost 2.3 ns, 3 counters for a group of 32 packets 0.3 ns per packet. The limits of 10 s and 100 ms are a choice, not a result.

**Proof.** For each cause a test that provokes it, on `kernel:lo` where possible. Rows g to k of step 1 are fixed first, or the sums do not hold. CPU load with 100 sessions as before.
A wrong payload type, a wrong format, a missing sender and a pulled cable give four different sentences.

We change the way if two causes cannot be told apart in practice. They then become one: a wrong reason is worse than a vague one.

### 12. Step 7: Memory

**Objective.** A program uses its own memory without calculating addresses for the network card, and holds as many frames as it needs.

**Today.** Zero copy is possible, but hard to reach. The FFmpeg plugin copies every video frame, and GStreamer copies when no conversion is needed.

- `st20p_tx_put_ext_frame()` needs the address under which the network card sees your memory (IOVA). Each program calculates it. A wrong address is not noticed: the card then reads nothing, without a word to the program.
- `mtl_dma_map()` maps for the first port only. `mtl_dma_unmap()` does not check whether a frame still uses the memory.
- A receiver gets a buffer of the program through a callback in the tasklet, and a buffer can stay in MTL for ever if the frame is refused.
- A video session has at most 8 frames, and their memory does not start at a page, so direct writes to a disk need a copy.

**Change.**

- With `config.memory` all buffers of a session belong to the program, and it may change `addr[]` of a frame that it holds. Submit and release look up the address in the map, so an unknown address is an error and not a fault.
- MTL counts the users of each buffer. A buffer that is being sent cannot be given to a receiver: `-EBUSY`.
- `mtl_memory_add()` makes memory known on all ports, and hides the address of the card. `mtl_memory_remove()` returns `-EBUSY` while a session, or a queue that failed, may still use it.
- A video session can have up to 64 frames. The limit of 8 is checked in four places. Frames start at a page.

Swapping MTL's own memory between a receiver and a sender was considered, and is not possible: whichever session is freed first leaves the other one with memory that is gone. Forwarding does not need it (step 4).

**Prototype.** For `st20p`, together with step 4. On a loopback one input went to one and to three outputs, 200 of 200 pictures right in every line, with huge pages, with mapped memory of the program, and with conversion on both sides. A network card was not used.
It found the four mistakes that it should find: a buffer that is still being sent, sending what a receiver fills, memory that is not mapped, and a missing address.

**Limits.** Own memory is for video. Audio and ANC are small, and MTL copies them into packets anyway. It does not work when the card uses physical addresses, and a receiver that splits headers and picture has fixed addresses.

**Proof.** A sample sends its own memory and has no IOVA in its code. The same program runs under AddressSanitizer with a session that is freed too early, and gets an error and not a crash. A recorder writes 2160p59.94 to disk without a copy by the program.
On a NIC: a queue recovery and a link loss with memory of the program. CPU load before and after shows that the copy is gone in one plugin.

We change the way if the lookup is visible in the CPU load. The slot then keeps the range.

### 13. Step 8: Slices

**Objective.** A program sends and receives a video frame while the rest of it is still on its way.

**Today.** The session-level API can do it: `ST20_TYPE_SLICE_LEVEL`. No pipeline passes it on. A program that wants less latency than one frame must leave the pipelines, and answer callbacks in the tasklet.

**Change.** Two calls and one field, for `st20p`. [Slices](session_api.md#14-slices) shows how a program uses them.

- The program submits the frame, and `mtl_frame_set_lines()` stores how many lines are ready. When the session asks, the pipeline answers with that number.
- On RX, acquire returns a frame when its first lines are there. The tasklet stores one number and wakes the thread as in step 2. `mtl_frame_wait_lines()` waits for more.
- With `slice_lines` the pipeline creates its session in slice mode. Whole frames work in such a session too.

The count of users of step 4 is what makes this simple: the frame is lent to MTL, and the program goes on to use it.
A frame of slices is late only when it begins a whole frame time late. Otherwise a live camera could not use a media time, because its lines come after the frame start. This is the late rule of today, so it needs no new code. The news of a frame tell about the first lines only.

The prototype used MTL's memory. Slices in memory of the program are what a GPU needs, so this step comes after step 7. From reading, only one check at create forbids them today.
Create refuses slices together with conversion, a gap between the lines, header split, and rates that need a second core for the packets. `st22p` does not get them, because its sessions and codec plugins work on whole frames.

**Prototype.** 328 lines in the header and in `st20p`, and none below, with the submit after the first lines. It ran on an E810 and an E830 with rate limiter pacing, 1200 frames per run, and a simulated camera that delivers 36 lines every 0.53 ms (72 lines at 2160p). Both cards gave the same times:

| | Whole frames | Slices |
|---|---|---|
| First lines ready, until they are at the receiver | 32.8 ms | 0.6 ms |
| Last line ready, until it is at the receiver | 17.3 ms | 0.6 ms |
| Compliant with ST 2110-21, narrow, 1080p59.94 | 98.8 to 99.6 % | 97.6 to 99.2 % |
| The same at 2160p59.94 | 98.8 to 98.9 % | 96.1 to 97.3 % |

The frames that were not narrow started late. With slices at camera speed there is no reserve: when the thread of the program is late, the packets are too.

Runs of 4000 frames lost no packet at 1080p59.94. At 2160p59.94 the E830 lost none, and the E810 lost packets in 1 whole frame and in 3 frames with slices. The cause is not proven.
With packets lost on one of two legs, all 354 frames were complete. With packets lost on both, all 59 frames ended with `-ENODATA`.
When a group of lines came 2 ms late, that frame and the 2 to 3 after it were late, and none was lost. A sender whose lines came 100 ms late lost one frame, and another session on the same core went on (loopback).
The receiver took the packet times in software. A real camera, DMA and media time with slices were not tried. With two legs a broken frame ends one frame later, so a receiver with one thread gets the next frame a frame time late.

**Proof.** The numbers of the prototype, again with the wake of step 2 and with a media time. RX reports no line that is not there, with lost packets on one leg and on both. The packet timing of whole frames is as before.
The wait for the last line returns only when the status of the frame is final. A test must check this: the first prototype had it wrong in 7 of 1196 frames.

We change the way if a real camera delivers its first lines too late for the first packet, 0.6 ms after the frame start. The program then needs a way to move the start of its frames.

### 14. Step 9: No holes

**Objective.** No program needs the session-level API only because a pipeline lacks a function.

**Today.** The pipelines have the same names for the same work, but some functions and fields exist only in one of them.

| Missing | Where | Added |
|---|---|---|
| Set up from an SDP | everywhere | `mtl_session_config_from_sdp()`; the reader has a prototype that passed 7 texts |
| Fast metadata (ST 2110-41) | `st40p`; the RX session has packets only | on RX each packet is one frame, made in the thread that calls acquire |
| A choice between "only complete frames" and "all frames": today always all | `st40p` RX | the flag `INCOMPLETE` |
| `data_size` on TX: the whole buffer is always sent, so a short last frame ends in old samples | `st30p` | fill the rest of the buffer with silence |
| The field of an interlaced frame, as the program sets it | `st40p` TX | pass `second_field` on |
| What MTL chose: source port, SSRC, bit rate, zero copy, core, NUMA node | all | `mtl_session_get_info()` |
| Throw away what is queued | all | `mtl_session_flush()` |
| Audio in any amount | everywhere | a helper on top of the session, in a header of its own |

**Change.** The rows pass on what the sessions already have, or add it in the pipeline.
FFmpeg and GStreamer both have their own loop that cuts audio into frames. The one in `gst_mtl_st30p_tx.c` reads from a wrong place when a buffer has several memory blocks, and sets wrong times when a buffer fills more than one frame. One helper replaces both.
The [figure of the holes](../png/session_api/holes.svg) shows more than this table. Steps 4 to 7 fill the others, or chapter 20 lists them.

**Proof.** The rows serve three independent objectives.

| Objective | Proof | Stop or change if |
|---|---|---|
| The media report and accept the same things. | Each field and flag has a test for each kind of media. | a function has no user; leave it out |
| Fast metadata goes through the new API. | RxTxApp sends and receives it. | senders in use split one item over several packets; a frame then needs work in the session |
| A stream starts from its SDP. | The SDP texts of ten devices of other makers. | they need more than MTL can do; the error must then name it |

### 15. Step 10: Everything moves

**Objective.** The tree uses one API, and so shows that it is enough.

**Today.** 157 files use the pipelines: samples, plugins, the Python and Rust bindings, RxTxApp and the tests. 81 of them create one.

**Change.** They move to `mtl_session.h`, about 3350 lines (estimate). The order matters.

| Part | What | Why in this order |
|---|---|---|
| 1 | samples and RxTxApp | mechanical; the acceptance tests run them and compare |
| 2 | FFmpeg, GStreamer, OBS | the real test of the API: buffers that live long, clocks of others, a stop at any time |
| 3 | Python and Rust | they get safe: today the Rust binding gives callbacks a pointer that may be gone |
| 4 | tests | the unit tests of the pipelines stay until the clean-up; rules that hold for both APIs are tested through both |

54 of 79 open pull requests touch the same files. So the parts come one after the other, each soon after a release, and each open pull request gets a note how to move.
Before the plugins move, the parts of steps 4 to 9 that they need must be in. A plugin that wraps MTL's frames hands them on only while at least two frames are free, and copies otherwise. FFmpeg reads up to 64 bytes behind a buffer, so it gets memory of its own.

**Proof.** The acceptance tests pass unchanged, with the same frame counts and the same packet timing. Each plugin has less code than before, and passes tests that it could not pass: a clean end, a flush without a wait, a pipeline that stops and starts twice.
One measurement tells how many sessions fit on a core, before step 1 and now.

We stop the switch if a plugin does not get shorter. MTL then keeps both APIs, and we find out what is wrong with the new one.

### 16. IPMX beside the steps

Pull request [#1953](https://github.com/OpenVisualCloud/Media-Transport-Library/pull/1953) adds **IPMX** to `st20p`, `st22p` and their sessions: Sender Reports (small packets that tie the RTP timestamp to a clock), the SDP and the rules of VSF TR-10. [IPMX](session_api.md#23-ipmx) in the goal document tells what a program does with it.
It needs none of the ten steps and none of them needs it, so it can be merged at any time.

| Step | What it gives to IPMX |
|---|---|
| 3 | [mtl_session_ipmx.h](sketch/mtl_session_ipmx.h): 6 functions instead of 22. |
| 4 | A JPEG XS frame with a wrong header has a cause. Today's status can only say `COMPLETE`. |
| 5 | A media time that always fits the clock in the report, and `SOURCE_CLOCK` for a source with its own clock. |
| 9 | A place for the reports of audio and ANC, which the pull request does not have. They come with the first user. |

This plan assumes that #1953 gets two changes before its functions are released, and the header sketch follows them.

- The functions that fill a struct take its size, and set fields that MTL does not know to 0. A new kind of data gets a new struct at the end.
- "This session is not IPMX" is `-ENOTSUP`. It is `-EIO` now, which means "the session has failed" in the new API.

Two limits are known. The description always says BT.709, SDR and narrow range, so a sender of HDR video would describe itself wrongly. And MTL's receivers do not read an RTP header extension correctly (chapter 19), so they must be tried with a sender of another maker.

A sender with its own clock needs one thing more, which the flag alone does not give: the report must contain the measured pixel clock of the source. That comes with the first program that needs it.

### 17. One release with both APIs

**Objective.** New users start with the new API, and old users have the time of one release to switch.

![Until the switch the pipelines are the API of all programs; the switch release has both APIs; in a later release the old headers are gone and one core replaces the four pipelines](../png/session_api/release_plan.svg)

| | On the way | The switch release | A later release |
|---|---|---|---|
| Pipeline headers | the main API, with fixes only | work without a change, marked as old | no longer installed |
| `mtl_session.h` | from step 3 on in `experimental/`, may change | final, and the first thing in every document | the API for frames and slices |
| Samples and plugins | on the pipelines; a sample of each kind on the new API | on the new API; the old samples stay in a folder of their own | on the new API |
| Session-level API | stays | stays | stays, for RTP packets and the options that `porting.md` sends there |

Both APIs work in one process, so a program can move one session at a time. [porting.md](porting.md) tells how, and lists every flag, function and callback of the pipelines with its new place.
A fix reaches both APIs, because both stand on the same code. The price of this plan is that a program on the old API gets fixes, but none of the new answers. It must move to have them.

**The switch release is ready when** step 10 is complete, one plugin and two programs from outside run on the new API, and every open row of `porting.md` names what a program does meanwhile, for example stay on the pipeline. If something is missing, the release comes without the switch. The finished steps are useful in it anyway.

**The old headers go when** no row of `porting.md` is open, nothing in the tree uses them, and the maintainers know of no user who still needs time. Otherwise they stay for one more release.
Today 81 files in the tree create a pipeline: samples, plugins, the Python and Rust bindings, RxTxApp and the tests.
The library then gets a new version number (step 3). A program built after step 3 keeps using the old library if that is still installed. A program built before step 3 asks for `libmtl.so`, so it must be built again.

### 18. After the switch: one core

**Objective.** What all media have in common is written once.

**Today.** The eight pipeline files are one state machine, written eight times. Functions of the same name repeat 41 % of the lines for sending and 37 % for receiving (measured with a script that compares functions line by line, with the media names removed).
Step 2 takes out the first part. The rest cannot go while old programs use the pipelines, because they can see many of the small differences.

![In the switch release the translation and four pipelines stand on the frame pool; after the clean-up one core has everything in common, and each media keeps only its settings, memory and conversion](../png/session_api/one_core.svg)

**Change.** One core has the states, the times, the count of users, the news and the counters. Each kind of media adds a small table of functions: check the settings, open the session below, fill a frame, take a frame back. A new kind of media is then one more table.
The tasklet never goes through this table, so it makes the same calls as today.

| # | Clean-up | Proof | Stop or change if |
|---|---|---|---|
| 1 | Delete what nobody can reach: callbacks, old flags, wrappers. | All tests of `mtl_session.h` pass unchanged. The change only deletes. | a deleted part has a user |
| 2 | One frame struct. `struct mtl_frame` lives in the slot, and the translation goes. | The same tests. Acquire and submit are not slower. | video needs a second copy of the frame data |
| 3 | The core, with audio and then ANC. | The same tests, and packet timing on a NIC as before. Fewer lines. | the core must ask which media it has |
| 4 | Compressed video, then video, move to the core. | The same, with conversion, slices, a codec plugin and 2160p59.94. | the table grows by more than three entries |

From a study of the code: about 8100 lines at the switch become 3900 to 4900 (estimate). At least a third of the saving is only deletion, so the first two clean-ups are worth it even if the others stop.

**What must be ready before.** The tests must not know the pipelines: about 12 000 lines of unit tests do today. So each step from 4 on writes its new tests through `mtl_session.h`. The shared types and the codec plugins have headers of their own (step 3).

**What stays apart.** Three things look alike and are not.

- "Done" means "the memory is free" for video, and "the packets are built" for all others. One meaning would make zero copy unsafe.
- Conversion runs in the thread of the program or of the codec, never in a tasklet.
- The packet code of the sessions stays as it is. Audio and ANC repeat 19 % there for sending and 5 % for receiving, and video is built for speed. Only their code for create, attach and free is alike; sharing it would save 400 to 600 lines (estimate), and can come last.

### 19. Bugs in the sessions

We found these while reading the code for this plan. They are ordinary bugfixes in the sessions, each with its own test, and no step waits for them. All but one are still there after #2016. Unless a row says how it was seen, it comes from reading the code, so a failing test comes first.

| What is wrong | Where |
|---|---|
| A frame lost by a link loss or a queue recovery is reported `COMPLETE` and counted as sent. The status of step 4 corrects it. | `tv_link_release_frames()`, `tv_recovery_release_frames()` |
| A codestream of a wrong size, or an ANC frame that cannot be built, is reported `COMPLETE`. For the codestream, "done" also gets the timestamps of an older frame. | `tv_st22_frame_begin()`, `tx_ancillary_session_abort_frame()` |
| The size check of an ANC frame leaves out the header of each ANC packet. A frame just above one RTP packet loses its last ANC packets. | the frame tasklet in `st_tx_ancillary_session.c` |
| Free, update or statistics of an audio or ANC session hang the core when a callback calls them. | the session get and statistics functions in `st_*_audio_session.c`, `st_*_ancillary_session.c` |
| ANC of field 1 can carry the RTP timestamp of field 2. | `tx_ancillary_session_sync_pacing()` |
| A unicast update holds the session lock during ARP, so the stream can stop for up to 60 s. If the second leg fails, the first has already moved. | `tv_mgr_update_dst()` and the same for audio and ANC |
| ARP on a `kernel:` port never ends when `sendto()` fails. | `mt_socket.c` |
| ANC TX retries a refused packet for ever and does not detect that its queue hangs. | `st_ancillary_transmitter.c` |
| Audio and ANC do not report a queue that is dead. | `st_audio_queue_fatal_error()` and the same for ANC |
| A queue recovery runs in the tasklet and takes `tx_queues_mutex`. A program thread holds it while it creates a session. | `mt_dev_tx_queue_fatal_error()`, `mt_dev_get_tx_queue()` |
| An open ANC receiver drops the frames of a sender that starts again, because the sequence numbers start again (seen on a NIC). | the redundancy check of `st_rx_ancillary_session.c` |
| `reordered_packets` counts nearly every packet of a video receiver (seen on a NIC). | `rv_slot_reset()` does not reset `last_pkt_idx`; #2016 does |
| The GStreamer elements expect lines without padding, but GStreamer pads v210 lines at 1280x720, 2048x1080 and 4096x2160. The sink sends a skewed picture. The source writes behind its buffer and crashes at some sizes (measured on a loopback). | `gst_mtl_st20p_tx.c`, `gst_mtl_st20p_rx.c` |
| `mtl_hp_virt2iova()` crashes for an address inside a block (measured). Its header does not say that it needs the start. | `mt_main.c` |
| A frame with `USER_PACING` that left 218 ms late is reported `COMPLETE`, with the time that was planned (measured). Four tests in the tree expect that no callback comes, so this was a choice. Step 4 gives the new API the right answer. | `tv_frame_count_since_epoch()`, `tx_st20p_frame_done()` |
| A line size that is exactly the size of a line is refused as invalid. | `tv_init_format()`, `rv_init_fb_layout()` |
| A new address for one leg also interrupts the other: a video receiver leaves all groups, and joins all again. | `rv_update_src()` |
| A damaged frame of a session with two legs comes after the next good one, and the last one of a stream never comes. | `rv_slots_open()` ends a frame only when its slot is needed |
| An RTP header with an extension is read as if it had none. ST 2110-10 allows extensions. | the receive functions of all media use fixed offsets |
| One damaged ANC packet also takes the packets behind it. | the parser in `st_rx_ancillary_session.c` |
| `ST21_PACING_LINEAR` is accepted and has no effect. | `st_tx_video_pacing.c` |
| MTL's PTP client stays "locked" when the grandmaster is lost, and keeps the first master that it hears. | `mt_ptp.c` |
| A tasklet that does not stop within 1 s is given up, but its memory is freed. | `st_video_transmitter_uinit()` ignores the error |

### 20. Ideas for later

These ideas wait for a user who needs them. Most need a little work in the sessions.

| Idea | Who needs it |
|---|---|
| Send a received frame while it is still arriving, slice by slice; needs no new call, but a rule for a lost packet in the middle | a gateway with the least latency |
| A change of address at an exact frame | a switch without one broken frame |
| Find out the format of a stream from its packets | a monitor without an SDP |
| A call that finds the picture for a time | if several mixers write the same helper |
| Packet counts for each audio frame and leg | a monitor of audio |
| Packet timing of audio, as for video | a measuring device |
| DSCP and TTL for each leg; today 0 and 64 | a network that sorts traffic by them |
| MTL fills missing ANC and fast metadata packets itself | a program that submits only when it has data |
| Frame *k* always in buffer *k* mod *n* | shared memory such as MXL |
| Legs that are more than one frame time apart; today video allows 17 ms at 59.94, 8.7 ms at 119.88 (calculated) | paths over two cities |
| The memory of a GPU: a field for the kind of memory, and header split | reception into the GPU, processing without the CPU; it follows pull requests #2064 to #2066 |
| Slices of compressed video | a codec that works on slices |
| Frame rates above 120, or free ones | machine vision |
| Which lines of a damaged frame are missing | a program that repairs pictures |
| Write an SDP for plain ST 2110 too, not only for IPMX | an NMOS node |
| More formats in memory: NV12, P010, P210 | GPUs and video encoders |
| Start without huge pages when only `kernel:` ports are open | an office computer, a CI container |
| Faults on demand | tests of a program |
| 60 and more multicast groups per port, 180 ANC sessions on a core | large audio systems; today the setup fails |
| A debug mode that finds a write after the submit | the author of a new program |
| Colour description at create | IPMX with HDR |

### 21. Decisions for the maintainers

These points are open. The last column says when a decision is needed.

| Question | What speaks for each side | Proposal | Before |
|---|---|---|---|
| Do the pipelines get the new functions as public ones too? | Their users would gain earlier. It is 59 functions with documents and tests for one release. | No. They get fixes. | step 3 |
| Does submit take the frame away? | One call less in a send loop. But then a failed submit, a frame for several outputs and a received frame each need a rule of their own. | No: what you acquire, you release. | step 3 |
| Are the names right? | `acquire`, `submit` and `release` are common words, but not those of the pipelines. `mtl_session_*` is close to "session-level API", which is another layer. | Use the new words in the new header only. | step 3 |
| Shall the default RTP timestamp of video become the frame's time? | It would match ANC without a flag. It changes the wire for every sender by about 56 ticks. | No change in the pipelines. `mtl_session.h` always uses the frame's time. | step 5 |
| Do damaged frames come without a flag? | One flag less, and nobody wonders why nothing arrives. But a program that does not check would show them. | No, a flag. The state says why nothing arrives. | step 3 |
| What is the first library version, and when does it rise? | The project version changes with every release and would break every link. A number of its own rises only with a break. | Start at 1. None of the ten steps raises it. | step 3 |
| How long do both APIs exist together? | One release is quick for us. A user who ports once a year needs longer. Release 26.09 came 7 months after the one before, and 26.01 11 months. | One release, and one more if a row of the porting guide is open. | step 10 |
| Does the compiler warn about the old API? | A warning reaches everybody, but breaks a build with `-Werror`. | A warning at the eight create functions only, in the release with both APIs. One macro switches it off. | step 10 |
| When is `mtl_session.h` final? | Once it is, a mistake in it stays. | When a plugin in the tree and two programs from outside use it. | step 10 |
