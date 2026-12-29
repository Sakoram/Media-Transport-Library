# From Today's Pipelines to the Session API

[One Session API for ST 2110](session_api.md) describes the goal: one kind of session for video, compressed video, audio, ancillary data and fast metadata. This document describes the way there, in ten steps. Each step adds to today's API, ships alone and is useful alone.

Part 1, [The path](#part-1-the-path), is for everyone who must decide whether to go this way. Part 2, [The steps](#part-2-the-steps), is for the people who review and build a step.
Nothing here is merged. The first two steps have open pull requests, the others are a design. The new declarations are in [st_pipeline_next.h](sketch/st_pipeline_next.h) (steps 3 to 9) and [mtl_session.h](sketch/mtl_session.h) (step 10). "Today" means commit 5fa2961b8.

Statements about today come from reading the code, unless the text says "measured", "calculated" or "estimate".
Five parts were tried before this was written: the wake without a lock (step 2), the results (step 5), the media time (step 6), slices (step 7) and the layer of step 10. Their chapters say what each **prototype** showed. Only slices and the end of a stream ran on a NIC. For all other parts nothing is proven for the packet timing on the wire.

## Part 1: The path

### 1. Why steps and not a second API

A **session** is one stream that a program sends or receives. A program exchanges **frames** with it: one picture, one block of audio, or the ancillary data (ANC) of one picture. Today most programs use the **pipeline API**: `st20p` for video, `st22p` for compressed video, `st30p` for audio and `st40p` for ANC.
The program describes what it wants in a struct, the **ops**, for example `struct st20p_tx_ops`.
Below the pipelines is the **session-level API** (`st20_tx_*`, `st30_rx_*` and so on), which also gives access to slices and RTP packets. Its code builds, paces and receives the packets.

The first plan for the goal was a second API beside the old one. It had its own engine layer and its own test programs. The estimates of its work packages add up to about 96 000 changed lines. The plan also kept both engines for two more years after the switch, and a user would have gained nothing before he ported his program.

This plan changes the one API that exists. A fix or a new function reaches every program that uses the pipeline API, and there is only one set of frame states and one set of tests to maintain.
The price is that the clean API comes last. When it is there, one release has both APIs on the same engine ([chapter 17](#17-one-release-with-both-apis)). After it the old names go, and the code inside gets simpler ([chapter 18](#18-after-the-switch-one-core)).

![A second API means two APIs, two engine layers and two sets of tests for two years and more; steps keep one of each, and every step reaches today's programs](../png/session_api/two_ways.svg)

**Why the new API stands on the old one, and not the other way round.** The other way is a new core, with the old API as a layer on top that imitates it. The code inside would be clean earlier. But the core must be complete before the first program gains anything, and the layer must imitate 83 flags, all callbacks and their exact times.
A mistake in it would hit every program of today, and after one release it would be thrown away. A new API on top imitates nothing, and a mistake in it hits only programs that chose it. The prototype has about 770 lines.
The common core still comes, but it grows out of tested code. Step 2 begins it, each later step adds to it, and chapter 18 completes it.

### 2. Seven rules of every step

The way a program works does not change in any step: get a frame, fill or read it, put it back. Whoever knows `st20p` today almost knows the goal. Every new feature is optional and can be learned alone.

1. **Add only.** Until the switch no function, field, flag or default changes or goes away. New behaviour is off until the program asks for it. Only a fix changes what an old program sees, and only where the old answer was wrong.
2. **Zero means "as today".** A new field that is 0, or a new flag that is not set, gives today's behaviour.
3. **All four pipelines, written once.** New code goes into the shared part of step 2, not into four copies. A step is complete when `st20p`, `st22p`, `st30p` and `st40p` have it, or when its chapter says why one does not need it.
4. **One objective and its proof.** A pull request touches one thing. Its objective fits in one sentence, and it brings the proof that this is a good way to go.
5. **Useful alone.** After each step MTL can be released, and the work can stop there.
6. **The work is in the pipelines.** The sessions below them, and above all their tasklets, stay almost as they are. Chapter 4 lists every exception.
7. **A tasklet never blocks.** A **tasklet** is a function of MTL that runs in a loop on a pinned CPU core, together with those of many other sessions. No step adds a mutex or any other wait to a tasklet, and step 2 removes the one that is there for every frame.

Rule 4 is what makes a step reviewable. Size is no criterion: a pull request may change 10 000 lines if they all serve one objective. The reviewer reads the objective first, then the proof, then the code. What counts as proof depends on the kind of change. A pull request with more than one kind of change brings the proof of each.

| Kind of change | Proof |
|---|---|
| Fix | a test that failed before |
| Refactor | the test cases pass unchanged, no public header changes, and the packets of the old and the new build are the same |
| Change on the data path | a measurement before and after, on the same machine |
| New API | a program that gets shorter, or can do what it could not do before; the API is off by default |

A measurement compares two builds as [perf_compare.md](../development/perf_compare.md) describes, and adds the packet timing at the receiver where pacing can change.
"As before" means: no change outside the noise that the document describes, and not fewer frames with narrow timing. A number that changes on purpose stands in the pull request.
The acceptance tests read some log lines, so these lines are part of what stays.
Inside a pull request the order of the commits helps the reader: first the public header, then `st30p`, the smallest pipeline, with its tests, then the other three, then the plugins and samples.

### 3. The ten steps

![Ten steps in four groups, Foundation, Answers, Completeness and One name, lead up to one API, and each step is shown with what it gives](../png/session_api/ten_steps.svg)

| # | Step | What a user gets | New API | State |
|---|---|---|---|---|
| 1 | [Fix what is wrong](#6-step-1-fix-what-is-wrong) | a true status, frames in order | none | part of it in draft PR #2016 |
| 2 | [One frame pool, no lock](#7-step-2-one-frame-pool-no-lock) | no other program thread can stop the packets; later steps are written once, not eight times | none | first half: draft PR #2069 |
| 3 | [Room to grow](#8-step-3-room-to-grow) | old binaries stay safe; a reason for a failed create | `ops_size`, `mtl_version_num`, `mtl_last_error`, a library version | not started |
| 4 | [Clear answers](#9-step-4-clear-answers) | timeout, stop and failure can be told apart; one poll loop | `get_frame_timed`, `stop`, `start`, `get_status`, `get_event_fd` | not started |
| 5 | [One result per frame](#10-step-5-one-result-per-frame) | "was it sent on time, and by what margin?"; a clean end | results flag, `get_result`, `drain` | prototype |
| 6 | [One meaning of time](#11-step-6-one-meaning-of-time) | audio, video and captions in sync from one clock | media time flag, `min_tx_delay_ns`, time helpers | prototype |
| 7 | [Slices](#12-step-7-slices) | send and receive before the frame is complete | slices flag, `put_lines`, `wait_lines` | prototype |
| 8 | [No holes](#13-step-8-no-holes) | the same functions in every pipeline; fast metadata | missing functions and fields, `st30p_tx_write`, `get_info` | not started |
| 9 | [Memory and frameworks](#14-step-9-memory-and-frameworks) | zero copy with less work; two plugins share MTL | `mtl_init_shared` | not started |
| 10 | [One name](#15-step-10-one-name) | one API to learn | `mtl_session.h` | prototype |

A **leg** is one network path of a session. A session with two legs is redundant, as ST 2022-7 describes.

Steps 1 and 3 can start now. A step is one pull request, except steps 1, 2, 8 and 9: they have several independent objectives, and each is a pull request of its own. That makes 18 in all. Going by the prototypes, steps 4 and 5 need about 1000 lines in the library, step 6 and step 7 about 350 each, and step 10 about 800. The other sizes are not estimated.

### 4. What depends on what, and what changes below

![Steps 2 and 8 follow step 1, steps 4, 7 and 9 follow step 2, step 5 follows step 4, step 6 follows step 3, and only step 10 needs all the others](../png/session_api/step_order.svg)

The figure shows the steps as a whole. A few parts of the later steps need one more step, so these parts wait for it.

| Part | Also needs | Why |
|---|---|---|
| New fields in the ops structs in steps 7, 8 and 9 | step 3 | An old binary has no such field. |
| `st30p_tx_write` in step 8 | steps 4 and 6 | It has a timeout and a media time. |
| Frames put in any order in step 9 | row a of step 1 | This is what triggers the bug of row a. |

The steps form four groups, and the end of each group is a good place to stop.

| After | What MTL has gained if the work stops here |
|---|---|
| Foundation, steps 1 to 3 | Known bugs are fixed, the state code exists once, and the API can grow without breaking a binary. |
| Answers, steps 4 to 6 | A program knows why a call returned, what happened to each frame, and how to keep its streams in sync. |
| Completeness, steps 7 to 9 | Only programs that build or read RTP packets, and those with a few special options, still need the session-level API. |
| One name, step 10 | A new user learns one header instead of three. |

![After step 10 mtl_session.h stands on the pipelines, the pipelines stand on the session-level API, and each layer keeps its users](../png/session_api/end_layers.svg)

**Below the pipelines** the ten steps need this, and nothing else:

| What | Where | Lines | Step |
|---|---|---|---|
| A status in the TX metadata: "packets of this frame may be lost" | stored when a recovery or a link loss throws packets away (`tv_drop_sw_pkts()`), and when an ANC frame is refused; never in normal sending | 14 and 3 fields | 5 |
| The two settings that part the RTP timestamp from the send time, which `st20` already has, for compressed video: the shift, and "use the frame's time" | a field and a flag in `st22_tx_ops`, copied at create | about 4 | 6 |
| The same for ANC | a field in `st40_tx_ops`, added where the RTP timestamp is made, once per frame | 2 | 6 |

These three are agreed. The first one is needed, or a frame that was lost by a pulled cable counts as sent. The other two replace workarounds in the pipeline code.

IPMX is not a step. It stands beside them, see [chapter 16](#16-ipmx-beside-the-steps).

### 5. One program on the way

This is the send loop of a program today, with a blocking get. The full program is [tx_video_1_today.c](sketch/samples/tx_video_1_today.c).

```c
while (!stop) {
  frame = st20p_tx_get_frame(tx);
  if (!frame) continue; /* a timeout, a stop or a dead session? */
  fill(frame);
  st20p_tx_put_frame(tx, frame);
}
```

This loop works after every step without a change. After steps 4 and 5 the program can also ask why it got no frame, and what happened to the frames it sent. See [tx_video_2_steps.c](sketch/samples/tx_video_2_steps.c).

```c
while (!stop) {
  while (st20p_tx_get_result(tx, &result, sizeof(result), 0) == 0) count(&result);
  ret = st20p_tx_get_frame_timed(tx, &frame, timeout_ns);
  if (ret == -ETIMEDOUT || ret == -ENOBUFS) continue;
  if (ret < 0) break; /* stopped or failed */
  fill(frame);
  st20p_tx_put_frame(tx, frame);
}
```

After step 10 the loop is the same, line by line, with `mtl_session_get_result()`, `mtl_session_acquire_frame()` and `mtl_session_submit_frame()`. The larger difference is in create, where one configuration serves all media. See [tx_video_3_goal.c](sketch/samples/tx_video_3_goal.c).

## Part 2: The steps

One more term is needed here. A **slot** is the memory and the state of one frame inside MTL. A session has a fixed number of slots, `framebuff_cnt`.

Each chapter has the same parts: **Objective**, **Today**, **Change**, **Compatibility** and **Proof**. **Proof** says what must be shown before the step is merged, and which result would make us stop or change the way. The existing unit and integration tests must always pass and are not named again.

### 6. Step 1: Fix what is wrong

**Objective.** What the pipelines report is true.

**Today.** Some answers of the pipeline API are wrong. Draft PR [#2016](https://github.com/OpenVisualCloud/Media-Transport-Library/pull/2016) fixes about 30 bugs of the sessions and the pipelines, for example an aborted frame that wakes no waiting `get_frame`. The table lists what is still open in the pipelines after it.

| # | What is wrong | Where | Fix |
|---|---|---|---|
| a | RX returns frames in the wrong order after the program put two frames back in another order. Measured with `st30p` and 3 frames: 3, 5, 4. | `rx_st30p_next_available()` and the same code in the other three | number a slot when it is filled; get takes the oldest |
| b | `ST40P_TX_FLAG_USER_TIMESTAMP` without `USER_PACING` has no effect. | `tx_st40p_next_frame()` | pass the timestamp for either flag |
| c | With two legs or RTCP, a received frame can carry the `opaque` of another buffer. | `rx_st20p_query_ext_frame()` | take `opaque` from the session in `rx_st20p_frame_ready()` |
| d | User metadata is dropped when the program sends its own memory. | `st20p_tx_put_ext_frame()` | copy it as `st20p_tx_put_frame()` does |
| e | A `linesize` in `st_ext_frame` is ignored without conversion, and the picture is skewed. | `st20p_tx_put_ext_frame()`, `rx_st20p_query_ext_frame()` | print a warning if it differs from the session's |
| f | The time to add for a block timeout is counted down second by second, and overflows for `UINT64_MAX`. The wait then ends at once (measured). | `timespec_add_ns()` | divide, and treat `UINT64_MAX` as "no limit" |

**Change.** One fix per row. Row a waits for step 2, because it is then one change in the pool instead of four copies. Rows b and c come from reading the code only, so the failing test must first show that the bug is real.

**Compatibility.** No API changes.

**Proof.** Every row has a test that failed before. There are three independent objectives.

| Objective | Rows | Proof | Stop or change if |
|---|---|---|---|
| RX frames come in order. | a | The test with 3, 5, 4 passes for all four pipelines. | with several codec threads a get waits for an older frame; order must not cost a wait |
| Data given with a frame arrives. | b to e | Two open frames keep their own `opaque`. The metadata reaches the receiver. The RTP timestamp is the given one. | the `linesize` warning appears in a correct program |
| A wait lasts as long as asked. | f | A wait with `UINT64_MAX` lasts until a frame comes. | |

Bugs in the sessions themselves are not part of this plan. Chapter 19 lists those that we found.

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

### 8. Step 3: Room to grow

**Objective.** MTL can grow without breaking a program that is already built.

**Today.** The program allocates the ops structs, and the library copies them with its own size (`ctx->ops = *ops` in the eight create functions). If a new library has a longer struct, it reads past the end of the struct of an old program.
This has already gone wrong. In v26.01 `notify_frame_late` was inserted in the middle of the TX ops, so old binaries had every later field at the wrong place. In v26.09 `st20_rx_user_stats` grew from 416 to 464 bytes (measured), so `st20_rx_get_session_stats()` writes 48 bytes past the buffer of an old binary.
The library name, `libmtl.so`, was the same each time. And when a create fails, the program gets `NULL` and the reason is only in the log.

**Change.**

- Every pipeline ops struct gets one new last field, `size_t ops_size`, and one flag, `ST_PIPELINE_FLAG_OPS_SIZE`, that says the field is valid. With the flag the library reads `ops_size` bytes and takes the rest as 0. Without it the library reads the size of today.
- Later fields go behind `ops_size`. They need no flag of their own.
- `mtl_version_num()` returns the version of the running library as a number.
- `mtl_last_error()` returns the reason of the last failed init or create of this thread, as text.
- The library gets a version in its filename, set by `soversion` in `lib/meson.build`.
- The stats structs are frozen. New counters go into structs that are passed with their size, such as `st_session_status`.

![An old program with a new library: without the flag only the bytes that the old program has are read, with the flag ops_size bytes are read](../png/session_api/ops_size.svg)

**Compatibility.** Bit 30 is free in the flags of all eight ops structs, and all programs in the tree set the struct to zero first. An old binary therefore never sets the flag. Old binaries ask for `libmtl.so`, so that link must stay installed.
A library from before this step ignores the flag and the new fields without a word, so a new program must compare `mtl_version_num()` with the version it needs.
From this step on, a create with `ops_size` returns an error for a flag that the library does not know, and for bytes behind its own struct that are not 0. This must be there from the first day, or it would break programs later.

**Proof.** A test puts an ops struct of today's size directly before an unreadable page and calls create, for all eight. Compile-time checks with `offsetof` and `sizeof` freeze the layout of every public struct that a program allocates.
A sample built with the last release runs with the new library without a rebuild. A program with a wrong setting prints the reason: which field is bad, which port is missing, which port has no free queue. The same for the usual faults in a container: no right to use the VFIO device, no hugepages, too little locked memory.

We change the way if a program in use does not set its ops struct to zero. The flag is then not reliable, and a new create function with a size argument is the better way.

### 9. Step 4: Clear answers

**Objective.** A program always knows why a call returned without a frame.

**Today.** `st20p_tx_get_frame()` and the other seven get functions return `NULL` for a timeout, a `wake_block()`, a session that is being freed and a session that is dead. The program should do something different in each case.

- After a fatal error video sends an event. Audio and ANC have no events, so the program only sees `NULL` for ever.
- On TX a `wake_block()` that comes just before the wait starts is lost, and the thread sleeps for the full timeout, 1 s by default. On RX it is kept.
- One thread cannot wait for several sessions, or for a session and a socket.
- The timeout belongs to the session, not to the call. When a second thread polled the same session, 6 to 41 of 3000 waits ended too early (measured).

**Change.** Each pipeline and direction gets five functions. [Waiting, stopping, failing](session_api.md#11-waiting-stopping-failing) tells how a program uses them.

| Function | What it does |
|---|---|
| `st*p_*_get_frame_timed()` | returns 0 and a frame, or the reason: `-ETIMEDOUT`, `-ECANCELED`, `-EIO`, and with step 5 `-ENOBUFS`; the timeout is an argument |
| `st*p_*_stop()`, `st*p_*_start()` | after stop, get returns `-ECANCELED`, now and later, even if a frame is free, or a busy loop would never end; queued TX frames are still sent |
| `st*p_*_get_status()` | running, link down or failed, the link of each leg, how many frames are free, yours or queued. A sender gets the outcomes with step 5. A receiver learns how many frames were incomplete, and how many MTL dropped because the program held all |
| `st*p_*_get_event_fd()` | a descriptor for `poll()`, readable when a call may have something new |

They are built on the wake of step 2, so the tasklet does not lock for them either. MTL makes the descriptor when the program first asks for it, and a write to it never blocks. Without it the tasklet does nothing more. With it every frame costs one system call, 0.2 µs, or 1.6 µs if a thread sleeps in `poll()` (measured).

With two legs, today nobody tells a sender that one link is down: the stream goes on and has lost its protection. The pipeline can ask for the link of each port, and the counters for a receiver exist in the sessions. Two cannot be read yet: those of `st22p`, and the dropped frames of ANC, which are only in the log.

Today only video senders report that they have failed. For all others the status stays "running" and `-EIO` does not come, until the sessions below learn it. That is not part of this plan.

**Compatibility.** The old get functions, `wake_block()` and the block timeout keep their behaviour. A program can use old and new calls in one session.

**Proof.** A test for each return code and each of the eight get functions. A stop before, during and after the start of a wait ends that wait. The stress tests of the pool pass under ThreadSanitizer.
One sample thread serves two sessions and a socket with `poll()`, and needs no condition variable of its own. A flush of the GStreamer elements no longer waits for the block timeout.
Measurement: the time of a tasklet call with a blocking session, before, after, and with the descriptor in use.

We change the way if the write to the descriptor delays packets on a busy core. A thread of MTL then writes it, and the API stays.

### 10. Step 5: One result per frame

**Objective.** A program knows for each frame whether it was sent, and by what margin.

**Today.** `notify_frame_done` means "the buffer is free". It does not say that the frame left on time.

- `tx_st20p_frame_done()` and the same function in the other pipelines write `COMPLETE` for every frame that was not dropped, also for one that left almost a frame late.
- `notify_frame_late` names no frame. Its number counts frame times for video and ANC, packet times for audio, and is 0 for a dropped frame.
- With `USER_PACING`, video and ANC do not report a late frame at all unless it is dropped.
- With a converter plugin, or with your own memory and the internal converter, `notify_frame_done` comes after the conversion. Nothing tells later what happened to the frame.

**Change.** With the flag `ST_PIPELINE_TX_FLAG_RESULTS` every frame that you put has exactly one **result**. It holds the **outcome**, which is sent, late, flushed or failed, and the **margin**: how long before the last possible moment MTL found the frame. `st*p_tx_get_result()` reads it. The outcomes are also counted in the status, with and without the flag.

The result stays in the slot of the frame until the program reads it. There is no queue that can overflow. A slot gets one new state, "result waiting", between "transmitting" and "free".

![The states of a TX slot: today a finished frame goes straight to free; with results it waits in one more state until the program has read its result](../png/session_api/done_state.svg)

`st*p_tx_drain()` gives a session a clean end. Today `st20p_tx_free()` waits with fixed sleeps and can cut frames that are queued far ahead. Drain waits until MTL is done with every frame. When its timeout is over, it flushes the frames that MTL has not begun to send. It cannot take back a frame that the NIC holds: that result comes when the NIC lets go. The program can drain again, or free.

Five details matter for the implementation.

- When no slot is free and at least one result is unread, get returns `-ENOBUFS`. A thread that already waits must wake up for this too. A model of 2, 3, 4 and 8 frames has no deadlock with this rule, and has one without it.
  It is not enough to return it when *every* slot waits for a read. The loop then sleeps until the last frame is sent: a program that needs half a frame time per frame missed 398 to 665 of 2000 frame times in a model, and none with the rule above.
- The outcome, the planned start and the margin are made in the pipeline. It knows when the session asked for the frame, and which start time it gave to it. Whether the link is up, it can ask itself. Only "packets of this frame were thrown away" must come from below, as the status of chapter 4.
- When one of two legs fails, `tv_drop_sw_pkts()` throws away what waits for both. The frames of this moment are "failed". The frames after it go out on the leg that is left, and are "sent".
- For audio and ANC, "sent" means that the packets are built. They still wait in a ring, and a queue reset or a short loss of the link can discard them. These sessions do not know more.
- `st30_frame` and `st40_frame_info` get a last field `opaque`, which `st_frame` already has. The library allocates these structs, so they can grow.

Results come in the order in which frames end. A late frame can end before an earlier one that is still being sent, so `seq` tells which put a result belongs to.
A slot is busy until its result is read, so a program with results may need one more frame.
In return, a result also says that you can draw into memory of yours again. Unmap or free it only after the session is freed: after a link or queue problem the NIC may still read it.

**Compatibility.** Without the flag the new state is never used, and today's callbacks keep their times and values. With the flag they still come. Create refuses the flag together with `EXT_FRAME_MANUAL_RELEASE`, because both decide when your memory is free.

**Prototype.** On the pool of step 2, for `st20p` and `st30p`: 184 lines in the pool, and 149 and 185 lines in the two pipelines. All 3239 unit tests that passed before still pass, and 34 new ones.
A loop with one thread and 2 or 3 frames got one result for each of 300 000 puts and never stood still. The status from below is not in it. Drain, stop and start were added later and work in the pipeline alone.

**Proof.** One result for each put on every path: sent, late, codec failure, link loss, queue recovery and drain. None for an aborted frame.
On a NIC also: link down on one leg, link down on the only leg for 2 s, reset of the VF. After a drain with timeout 0 the session goes on, which a player needs to jump.
`tx_frame_done_notify_test.cpp` passes without a change. It gets the slot again inside the callback.
A sample reports each late frame with its margin. No program can do that today. On a NIC a frame put too late has a negative margin, and a frame put early a positive one.
Measurement: packet timing and CPU load without the flag are as before.

**The last frame.** A test on an E810 and an E830 showed a trap for drain. The last video frame before a pause is sent, but `st20p` does not report it, not even after 5 s.
The driver gives back the memory of the last packets only when it sends the next ones. The report comes with the next frame, or 50 ms after the call of free. `st22p`, `st30p` and `st40p` report every frame, because "done" means for them that the packets are built.
So drain goes by the clock for this frame: the pipeline knows when its last packet was due. When that time is over and the link is up, the frame counts as sent. This needs no change in the tasklet.
Its slot stays in use until the session reports it, with the next frame or with free. Otherwise the program could get a slot that the session still counts as its own.

We change the way if programs with results need more than one extra frame to keep their rate. The result then has to leave the slot, and a queue is needed after all.

### 11. Step 6: One meaning of time

**Objective.** One time per frame is enough to keep all streams in sync.

**Today.** MTL can keep video, audio and ANC in sync, but each pipeline needs other flags for it, and no plugin in the tree uses them all.

| Pipeline | Flags for an RTP timestamp that is exactly the frame's time |
|---|---|
| `st20p` | `USER_PACING` and `RTP_TIMESTAMP_EPOCH` |
| `st22p` | `USER_PACING` and `USER_TIMESTAMP` |
| `st30p`, `st40p` | `USER_PACING` |

With the default flags the RTP timestamps of video and ANC of one picture differ, by 56 ticks at 1080p59.94 (calculated). A camera, whose picture is complete only one frame time after it began, needs a negative `rtp_timestamp_delta_us`. `st22p` and `st40p` do not have that field.
A late frame is a problem as well. Even with `DROP_WHEN_LATE`, `tx_st20p_if_frame_late()` drops it only when it is a full frame time late. A frame that is 10 ms late is sent and overlaps the next one. It is reported `COMPLETE`, and for video and ANC no callback tells that it was late.

**Change.** With the flag `ST_PIPELINE_TX_FLAG_MEDIA_TIME`, `frame->timestamp` is the **media time**: the moment the content belongs to. MTL derives the RTP timestamp and the **send time**, when the first packet is due, from it. The rules are in [Two times of one frame](session_api.md#7-two-times-of-one-frame).

- The RTP timestamp comes from the frame number, rounded down, not from the send time.
- The new ops field `min_tx_delay_ns` moves the send time and leaves the RTP timestamp. MTL takes the first frame start that is not before media time plus delay.
- An interlaced field keeps its place: a delay of an odd number of fields becomes one field longer.
- A frame that misses its send time is not sent, and the next one is on time. A second frame for the same moment is not sent either; both are "late".
- MTL takes the frame start nearest to the media time, and nothing else. So two sessions with the same time always choose the same frame. For times that jitter, as those of a camera, the helper `st_frame_index_follow()` keeps to the next frame unless the time is more than 5/8 of a frame time away. The program calls it once per picture, for video and captions.
- A frame more than 1 s ahead is treated as today.
- Create refuses the flag together with the older timing flags, so that no combination has two meanings.
- The pipeline does all this with the flags that the sessions already have. It hands over a send time, and tells the session how far the RTP timestamp is from it.
- Inline helpers convert between frame number, sample number and time. They need no session.
- On RX, `epoch` of a frame is 0 today. It gets the number of the frame, for audio that of its first sample. A helper turns it into the media time, so `struct st_frame` does not grow. Programs allocate that struct too, for `st_frame_convert()`.

The table above also shows that a program can have the sync today, if it sets the right flags and calculates the times. [sync_today.c](sketch/samples/sync_today.c) does it with the same helpers. This is where a program can start before any step is merged.

By default MTL's clock is the system time, which is 37 s away from TAI. The sessions of one host are in sync anyway. Sync with other devices needs PTP or `ptp_get_time_fn`.

**Compatibility.** Without the flag, the grace time of one frame and all RTP timestamps stay. `min_tx_delay_ns` is read only with this flag. It lies behind `ops_size`, so the program must set the flag of step 3 as well.

**Prototype.** The flag and `min_tx_delay_ns` work in all four pipelines without a changed line below them. It took 35 to 52 lines in each pipeline and a shared file of 142 lines.
Unit tests read the RTP timestamps and the send times from the packets that the sessions built: all 11 rates, delays of 0, 1 and 2 frame times, interlaced video, gaps, late frames, and the moments at which the timestamps start again at 0. No value was wrong. At 23.98 and 119.88 this also ends an error of today, where 25 % of the video timestamps are one tick high.
The helper for times that jitter came later and is not in the prototype. Compressed video needed a workaround, and ANC another one after a gap in the stream. The two small changes of chapter 4 shall replace them; they are not tried yet. The time that MTL needs before the first packet must still be measured on a NIC.

**Proof.**

- The helpers and the RTP values equal exact integer arithmetic for every `enum st_fps`. The prototype has these tests.
- `multi_essence_sync_test.cpp` gets a case with one start time for video, audio and ANC.
- A sample sends the three from files. It sets one flag per session and has no time arithmetic of its own. A receiver finds the same RTP timestamp on video and ANC.
- A source of 60.0 pictures per second with jitter, in a session of 59.94, loses only the difference of the rates.
- The clock jumps by 37 s forward and back, and by 0.5 s back. With a new start time the stream goes on. Several processes with the same start value stay in sync.
- One plugin of a framework uses [live_sink.c](sketch/samples/live_sink.c).
- Measurement on a NIC: a late frame is missing, the next one starts on time, and the packet timing without the flag is as before.

We change the way if frames that programs put in good time are dropped as late. The last possible moment must then be known to the program before it puts, not only in the result.

### 12. Step 7: Slices

**Objective.** A program sends and receives a video frame while the rest of it is still on its way.

**Today.** The session-level API can do it: `ST20_TYPE_SLICE_LEVEL`. No pipeline passes it on. A program that wants less latency than one frame must leave the pipelines, and answer callbacks in the tasklet.

**Change.** Two functions and one flag for `st20p`. [Slices](session_api.md#12-slices) shows how a program uses them.

- `st20p_tx_put_lines()` says how many lines of a frame are ready. It stores one number. When the session asks, the pipeline answers with that number.
- `st20p_rx_get_frame()` returns a frame when its first lines are there. `st20p_rx_wait_lines()` waits for more. The tasklet stores one number and wakes the thread as in step 2.
- With `ST_PIPELINE_FLAG_SLICES` the pipeline creates its session in slice mode. Whole frames work in such a session too.

A frame then has two owners at once, the program and MTL. Its slot is free when both are done with it. If the program releases a frame after its first lines, MTL ends it as if it was put.
With a media time, a frame of slices is late only when it begins a whole frame time late. Otherwise a live camera could not use both, because its lines come after the frame start. This is the late rule of today, so it needs no new code. A result tells about the first lines only: later lines can be late, and the outcome is still "sent".

**Compatibility.** Without the flag nothing changes. Create refuses the flag together with conversion, a gap between the lines, your own memory, header split, format detection, and rates that need a second core for the packets. `st22p` does not get it, because its sessions and codec plugins work on whole frames.

**Prototype.** 328 lines in the header and in `st20p`, and none below. It ran on an E810 and an E830 with rate limiter pacing, 1200 frames per run, and a simulated camera that delivers 36 lines every 0.53 ms (72 lines at 2160p). Both cards gave the same times:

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
`wait_lines` for the last line returns only when the status of the frame is final. A test must check this: the first prototype had it wrong in 7 of 1196 frames.

We change the way if a real camera delivers its first lines too late for the first packet, 0.6 ms after the frame start. The program then needs a way to move the start of its frames.

### 13. Step 8: No holes

**Objective.** No program needs the session-level API only because a pipeline lacks a function.

**Today.** The pipelines have the same names for the same work, but some functions and fields exist only in one of them. A program then falls back to the session-level API, or writes the missing part itself.

| Missing | Where | Added |
|---|---|---|
| `epoch` on TX reads 0 | `st22p` | the value |
| User timestamp | `st30p` TX | `ST30P_TX_FLAG_USER_TIMESTAMP`, bit 4 as in the others |
| Timing parser | `st30p` RX | the flag and callback of `st30_rx` |
| `data_size` on TX: the whole buffer is always sent, so a short last frame ends in old samples | `st30p` | fill the rest of the buffer with silence |
| A choice between "only complete frames" and "all frames": today always all | `st40p` RX | a flag, off by default |
| Fast metadata (ST 2110-41) | `st40p`; the RX session has packets only | a flag in `st40p`; on RX each packet is one frame, made in the thread that calls get, without arrival time and packet counts |
| The field of an interlaced frame, as the program sets it | `st40p` TX | pass `second_field` on |
| What MTL chose: source port, SSRC, bit rate, zero copy | all | `st*p_*_get_info()` |
| Audio in any amount | `st30p` TX | `st30p_tx_write()` |

**Change.** The rows pass on what the sessions already have, or add it in the pipeline.
`st30p_tx_write()` cuts audio into frames. FFmpeg and GStreamer both have their own loop for that, and the one in `gst_mtl_st30p_tx.c` reads from a wrong place when a buffer has several memory blocks, and sets wrong times when a buffer fills more than one frame. It reports how much it took, because a write can time out in the middle.
The time of a buffer may jitter by less than one packet; the samples then follow without a gap. If the time is later, MTL fills the gap with silence. It drops samples that come twice, and drain fills the last packet with silence.
The [figure of the holes](../png/session_api/holes.svg) shows more than this table. Other steps fill some: 5 (your own pointer) and 6 (a fixed offset).
More of them need work in the sessions, so they are not in this plan: chapter 20 lists them. The rest waits for a user who needs it: an exact send time off the frame starts in `st22p`, packet capture for audio and ANC, and the timing parser in `st22p` and `st40p`. Your own memory for audio and ANC is not planned. These frames are small, and MTL copies them into packets anyway.

**Compatibility.** Fields that read 0 today get a value. `st30p` fills up a short frame only if the program sets `data_size`, which starts as the whole buffer. New ops fields follow the rule of step 3.

**Proof.** The rows serve three independent objectives.

| Objective | Proof | Stop or change if |
|---|---|---|
| The pipelines report and accept the same things (all rows but two). | Each field and flag has a test. The audio receiver of RxTxApp works on `st30p` with the timing parser. | a function has no user; leave it out |
| Fast metadata goes through `st40p`. | RxTxApp sends and receives it without the session-level API. | senders in use split one item over several packets; a frame then needs work in the session |
| A program sends audio in any amount. | FFmpeg and GStreamer drop their own loops. Any division of the same samples gives the same packets. | the plugins still need a loop around the call |

### 14. Step 9: Memory and frameworks

**Objective.** A program or plugin gets zero copy without calculating addresses for the NIC, and shares MTL with others in its process.

**Today.** Zero copy is possible, but hard to reach. The FFmpeg plugin copies every video frame, and GStreamer copies when no conversion is needed.

- `st20p_tx_put_ext_frame()` needs the address under which the NIC sees your memory (IOVA), when it does not convert. Each program calculates it.
- `mtl_dma_map()` maps for the first port only, and not at all if that is a `kernel:` port.
- `mtl_dma_unmap()` does not check whether a frame still uses the memory. The NIC can then read freed memory.
- A buffer from `query_ext_frame` can stay in MTL for ever if the frame is refused, and the program is not told.
- `doc/design.md` allows get and put only from one thread. Frameworks release buffers on another thread, so they cannot wrap MTL's frame.
- A process can have only one MTL instance. FFmpeg and GStreamer each have their own shared handle, so they cannot work in one process.

**Change.**

- `mtl_dma_map()` maps for all DPDK ports. With `iova` 0, put finds the address in the map table.
- `mtl_dma_unmap()` returns `-EBUSY` while there is a session that has used the memory. A free slot is not enough: after a link problem the NIC may still read.
- Put uses a compare-and-swap, so a frame can be put from any thread and in any order. A second put of the same frame fails, unless the frame has been handed out again meanwhile.
- A new optional callback in the RX ops returns a buffer that was not used.
- `mtl_init_shared()` starts MTL on the first call. Later calls get the running instance if their ports are part of it. If they ask for another clock function or other cores, the call fails and names the field.
- DPDK starts only once per process, so today MTL cannot start again after `mtl_uninit()` (issue [#1341](https://github.com/OpenVisualCloud/Media-Transport-Library/issues/1341)). The shared instance therefore stays until the process ends, also when nobody uses it.
- The lookup of addresses covers MTL's own frames too. So a program can send a received frame on to several receivers without a copy.

A plugin that hands MTL's frames to its framework needs three rules.

- It hands them on only while at least two frames are free (`frames_free` in the status). Otherwise it copies, and releases the frame at once.
- An object that counts its users holds the session. The framework may keep a frame after the plugin has stopped, and then the last release frees the session.
- FFmpeg reads up to 64 bytes behind a buffer. MTL's frame has no spare bytes, so FFmpeg gets buffers of its own with `ext_frames`.

**Compatibility.** A program that gives an IOVA is not affected. `mtl_init()` still fails on a second call. The new error of `mtl_dma_unmap()` reaches only programs that unmap memory in use. The order fix of step 1 (row a) must be in, because puts in any order are what triggers that bug.

**Proof.** The step has four independent objectives.

| Objective | Proof | Stop or change if |
|---|---|---|
| MTL knows the memory it uses. | A sample sends its own memory and has no IOVA in its code. An unmap during a transmission fails, and succeeds after the session is freed. | the lookup is visible in the measured CPU load; then the slot keeps the range |
| A frame can be put from any thread. | Two threads put one frame, and exactly one succeeds. Eight threads run for 30 minutes without a lost or double frame. The GStreamer source wraps MTL's frame. CPU load before and after shows that the copy is gone. A frame that is held after the stop is still readable, under AddressSanitizer. | wrapped frames stay away so long that RX drops frames |
| Every RX buffer comes back. | A test for each path that refuses a frame. The GStreamer source has no leak under packet loss. | a plugin cannot release a buffer inside a callback on the pinned core; then the next get call returns the buffer instead |
| Two plugins share MTL. | FFmpeg and GStreamer send and receive in one process, and lose their own shared handles. A pipeline stops and starts twice. | they need different settings, so that no simple rule says which instance fits |

### 15. Step 10: One name

**Objective.** A new user learns one API for all media.

**Today.** After steps 1 to 9 the four pipelines have the same functions and the same rules. A user still sees four prefixes, eight ops structs and three frame structs.

**Change.** `mtl_session.h` puts one name on them, and uses the common words acquire, submit and release where "put" had two meanings. It is one file on top of the pipelines. It translates the configuration and the frame, and keeps one record for each frame.

| `mtl_session.h` | Pipeline API |
|---|---|
| `media`, `dir` in the configuration | which pipeline and direction |
| `leg[]`, `num_leg` | `port` in the ops |
| `video.frame_fmt`, `video.wire_fmt` | `input_fmt` or `output_fmt`, and `transport_fmt` |
| `codec.codestream_size` | `codestream_size` (TX), `max_codestream_size` (RX) |
| `audio.frame_size`, `anc.max_size` | `framebuff_size`, `max_udw_buff_size` |
| `frame_count` | `framebuff_cnt` |
| `ext_frames` | `ext_frames` (`st20p` RX; `st22p` RX has only the callback); on TX the layer uses `put_ext_frame` |
| `ssrc` 0 | a random number; today it is fixed for each media, so two hosts have the same |
| `video.pacing`, `video.packing`, `video.linesize` | `transport_pacing`, `transport_packing`, `transport_linesize` |
| flag `EXT_FRAME` | the same flag of `st20p` and `st22p`, which must be known at create |
| `submit_frame`, `release_frame` | `put_frame` (TX), `put_frame` (RX) and `put_frame_abort` (TX) |
| `mtl_session_update()` | `*_update_destination()`, `*_update_source()` |
| `struct mtl_frame` | filled from `st_frame`, `st30_frame` or `st40_frame_info` |

The layer has no thread, no queue and no timing of its own. If it needs one, something is missing in steps 1 to 9 and belongs there.
It is stricter in one place: `mtl_session_free()` returns `-EBUSY` while the program holds a frame. The pipelines keep their free.

**Compatibility.** The header is new. The pipeline API stays until the release after the switch, and one process can use both. Until its first full release the header is in `include/experimental/`, and can change.
It takes the types that both APIs share, such as `enum st_frame_fmt`, and helpers such as `st_frame_convert()`, from a header of their own, and codec plugins get one too. Otherwise the pipeline headers could never go.

**Prototype.** The header works on today's pipelines with one file of 668 lines, about half of them copying fields. Video, compressed video, audio and ANC each went through a loopback without a NIC, 60 of 60 frames with the right content and frame number.
Slices, stop, start and a new address add about 100 lines. It needed workarounds for timeouts, for ANC and for `st22p`, which steps 4, 6 and 8 remove. Two legs, conversion and late frames were not tried.

**Proof.** The tests of get, put, wait and result run once through the pipeline API and once through the session API, with the same expected values.
The first sender and the first receiver have about 25 lines each. The GStreamer or FFmpeg plugin, moved to the new API, has less code than before. It tells its latency, and drains at the end of the stream.
The samples move to `app/sample/`, use every function of the header, and run in CI on `kernel:lo`. The eight rules of [chapter 16](session_api.md#16-the-rules) have a test each. One measurement tells how many sessions fit on a core, before step 1 and now. The time per get and put of the layer is measured, and the packet timing before and after.

We stop if the layer needs a thread or a queue, or if the plugin does not get shorter. MTL then keeps the pipeline API with steps 1 to 9.

### 16. IPMX beside the steps

Pull request [#1953](https://github.com/OpenVisualCloud/Media-Transport-Library/pull/1953) adds **IPMX** to `st20p`, `st22p` and their sessions: Sender Reports (small packets that tie the RTP timestamp to a clock), the SDP and the rules of VSF TR-10. [IPMX](session_api.md#21-ipmx) in the goal document tells what a program does with it.
It needs none of the ten steps and none of them needs it, so it can be merged at any time. It follows the rules of chapter 2 already: one flag, off by default, and no callback.

| Step | What it gives to IPMX |
|---|---|
| 5 | A JPEG XS frame with a wrong header is "failed". Today's status can only say `COMPLETE`. |
| 6 | A media time that always fits the clock in the report. One more flag, `ST_PIPELINE_TX_FLAG_MEDIACLK_SENDER`, for a source with its own clock. |
| 8 | A place for the reports of audio and ANC, which the pull request does not have. They come with the first user. |
| 10 | [mtl_session_ipmx.h](sketch/mtl_session_ipmx.h): 6 functions instead of 22. |

This plan assumes that #1953 gets two changes before its functions are released, and the header sketch follows them.

- The functions that fill a struct take its size, and set fields that MTL does not know to 0. A new kind of data gets a new struct at the end.
- "This session is not IPMX" is `-ENOTSUP`. It is `-EIO` now, which means "the session failed" from step 4 on.

Two limits are known. The description always says BT.709, SDR and narrow range, so a sender of HDR video would describe itself wrongly. And MTL's receivers do not read an RTP header extension correctly (chapter 19), so they must be tried with a sender of another maker.

A sender with its own clock needs one thing more, which the flag alone does not give: the report must contain the measured pixel clock of the source. That comes with the first program that needs it.

### 17. One release with both APIs

**Objective.** New users start with the new API, and old users have the time of one release to switch.

![Until the switch the pipelines are the API of all programs; the switch release has both APIs; in a later release the old headers are gone and one core replaces the four pipelines](../png/session_api/release_plan.svg)

| | On the way | The switch release | A later release |
|---|---|---|---|
| Pipeline headers | the main API, better with every step | work without a change, marked as old | no longer installed |
| `mtl_session.h` | from step 10 on in `experimental/`, may change | final, and the first thing in every document | the API for frames and slices |
| Samples and plugins | on the pipelines | on the new API; the old samples stay in a folder of their own | on the new API |
| Session-level API | stays | stays | stays, for RTP packets and the options that `porting.md` sends there |

Both APIs work in one process, so a program can move one session at a time. [porting.md](porting.md) tells how, and lists every flag, function and callback of the pipelines with its new place.
A fix reaches both APIs, because both stand on the same code.

**The switch release is ready when** step 10 is complete, one plugin and two programs from outside run on the new API, and every open row of `porting.md` names what a program does meanwhile, for example stay on the pipeline. If something is missing, the release comes without the switch. The finished steps are useful in it anyway.

**The old headers go when** no row of `porting.md` is open, nothing in the tree uses them, and the maintainers know of no user who still needs time. Otherwise they stay for one more release.
Today 81 files in the tree create a pipeline: samples, plugins, the Python and Rust bindings, RxTxApp and the tests.
The library then gets a new version number (step 3). A program built after step 3 keeps using the old library if that is still installed. A program built before step 3 asks for `libmtl.so`, so it must be built again.

### 18. After the switch: one core

**Objective.** What all media have in common is written once.

**Today.** The eight pipeline files are one state machine, written eight times. Functions of the same name repeat 41 % of the lines for sending and 37 % for receiving (measured with a script that compares functions line by line, with the media names removed).
Step 2 takes out the first part. The rest cannot go while old programs use the pipelines, because they can see many of the small differences.

![In the switch release the translation and four pipelines stand on the frame pool; after the clean-up one core has everything in common, and each media keeps only its settings, memory and conversion](../png/session_api/one_core.svg)

**Change.** One core has the states, the times, the results, stop, drain and the counters. Each kind of media adds a small table of functions: check the settings, open the session below, fill a frame, take a frame back. A new kind of media is then one more table.
The tasklet never goes through this table, so it makes the same calls as today.

| # | Clean-up | Proof | Stop or change if |
|---|---|---|---|
| 1 | Delete what nobody can reach: callbacks, old flags, wrappers. | All tests of `mtl_session.h` pass unchanged. The change only deletes. | a deleted part has a user |
| 2 | One frame struct. `struct mtl_frame` lives in the slot, and the translation goes. | The same tests. Acquire and submit are not slower. | video needs a second copy of the frame data |
| 3 | The core, with audio and then ANC. | The same tests, and packet timing on a NIC as before. Fewer lines. | the core must ask which media it has |
| 4 | Compressed video, then video, move to the core. | The same, with conversion, slices, a codec plugin and 2160p59.94. | the table grows by more than three entries |

From a study of the code: about 8100 lines at the switch become 3900 to 4900 (estimate). At least a third of the saving is only deletion, so the first two clean-ups are worth it even if the others stop.

**What must be ready before.** The tests must not know the pipelines: about 12 000 lines of unit tests do today. So each step from 4 on writes its new tests against rules that hold for both APIs, and step 10 runs them through `mtl_session.h`. The shared types and the codec plugins have headers of their own (step 10).

**What stays apart.** Three things look alike and are not.

- "Done" means "the memory is free" for video, and "the packets are built" for all others. One meaning would make zero copy unsafe.
- Conversion runs in the thread of the program or of the codec, never in a tasklet.
- The packet code of the sessions stays as it is. Audio and ANC repeat 19 % there for sending and 5 % for receiving, and video is built for speed. Only their code for create, attach and free is alike; sharing it would save 400 to 600 lines (estimate), and can come last.

### 19. Bugs in the sessions

We found these while reading the code for this plan. They are ordinary bugfixes in the sessions, each with its own test, and no step waits for them. All but one are still there after #2016. The new ones come from reading the code, so a failing test comes first.

| What is wrong | Where |
|---|---|
| A frame lost by a link loss or a queue recovery is reported `COMPLETE` and counted as sent. The status of step 5 corrects it. | `tv_link_release_frames()`, `tv_recovery_release_frames()` |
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
| Session statistics for `st22p`, and the arrival time of its frames | a monitor of compressed streams |
| Packet counts for each audio frame and leg | a monitor of audio |
| A change of address at an exact frame | a switch without one broken frame |
| DSCP and TTL for each leg; today 0 and 64 | a network that sorts traffic by them |
| The state of the clock in the status | a program that must not start before PTP is ready |
| The reason of a "late" or "failed" result as a field | a program that cannot find it with the table of [chapter 19](session_api.md#19-return-codes-and-what-to-do) |
| MTL fills missing ANC and fast metadata packets itself | a program that submits only when it has data |
| More than 8 video frames, and frame *k* always in buffer *k* mod *n* | frameworks that hold many frames; shared memory such as MXL |
| Legs that are more than one frame time apart; today video allows 17 ms at 59.94, 8.7 ms at 119.88 (calculated) | paths over two cities |
| Own memory back at once when MTL converts in the call | a source with two buffers |
| A call that tells whether every pinned core still runs | a program in a container |
| A port that needs no network at all, and faults on demand | tests of a program |
| Colour description at create | IPMX with HDR |

### 21. Decisions for the maintainers

These points are open. The last column says when a decision is needed.

| Question | What speaks for each side | Proposal | Before |
|---|---|---|---|
| Is the TX order that of get or that of put? | Today it is get, among the frames that are ready. With several threads, put order is what most people expect, but old programs may depend on get. | Keep get order, and say so in the header. `seq` in the result counts puts in any case. | step 5 |
| Shall the default RTP timestamp of video become the frame's time? | It would match ANC without a flag. It changes the wire for every sender by about 56 ticks. | No change in the pipelines. `mtl_session.h` always uses the frame's time. | step 6 |
| What is the first library version, and when does it rise? | The project version changes with every release and would break every link. A number of its own rises only with a break. | Start at 1. None of the ten steps raises it. | step 3 |
| How long do both APIs exist together? | One release is quick for us. A user who ports once a year needs longer. Release 26.09 came 7 months after the one before, and 26.01 11 months. | One release, and one more if a row of the porting guide is open. | step 10 |
| Does the compiler warn about the old API? | A warning reaches everybody, but breaks a build with `-Werror`. | A warning at the eight create functions only, in the release with both APIs. One macro switches it off. | step 10 |
| When is `mtl_session.h` final? | Once it is, a mistake in it stays. | When a plugin in the tree and two programs from outside use it. | step 10 |
| Does `write` belong in `mtl_session.h`? | It is for audio only. Without it, programs with odd amounts of audio cut it themselves. | Decide with the experience of step 8. | step 10 |
| Are the names right? | `acquire`, `submit` and `release` are common words, but not those of the pipelines. `mtl_session_*` is close to "session-level API", which is another layer. | Use the new words in `mtl_session.h` only. | step 10 |
