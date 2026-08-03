# Testing different TLRAM sizes (Verilator)

Set the knobs, two builds, one run. All paths from the `chipyard/` repo root.

## 1. Hardware knobs (need a sim rebuild)

`generators/chipyard/src/main/scala/config/BoomConfigs.scala`, in `RecursiveDoublingWithDMAConfig`:

```scala
new icenet.collective.WithRecursiveDoublingWithDMA(EnableDebug = false, EnableStats = true, maxChunks = 64, numMemoryBlocks = 64) ++
```
- `numMemoryBlocks` — TLRAM size in KB (1 block = 1 KB). **Power of 2.**
- `EnableStats` — timing counters + the `STATE_SUMMARY` line. On for every sweep run.
- `EnableDebug` — functional traces + the per-chunk `STATE_CYCLES` line. Independent of `EnableStats`; off for sweeps.

**RX buffer** (only if a run aborts on `NIC.scala:537`) — the `localCpuQueue` depth at `NIC.scala:1448`, currently 16000.
All single-node traffic funnels through it, so too small + sustained backpressure = abort. (`inBufFlits` does not help; it is upstream of the assertion.)

## 2. Build the tester (fast)

```bash
cd tests/collective/llm-driven
make clean && make CHUNKS=16 LAG=4 JITTER=0 SEED=1 SETS=1
```
All `-D` compile flags; default in parentheses:
- `CHUNKS` (4) — chunks per level. Must be **strictly** `< maxChunks`.
- `SETS` (2) — collective repeats. Use `1` for a latency point.
- `LAG` (2) — arrival pipeline depth in chunks. `0` = chunk-major (min memory); `>= CHUNKS` = level-major (deadlock-prone). Rule of thumb: peak residency ≈ `maxLevel × LAG` (3×LAG for 8 nodes), capped by CHUNKS.
- `JITTER` (0) — ± reorder window per slot.
- `SEED` (1) — jitter pattern. Fix it to compare configs, sweep it for variance.
- `FORMAT` (`FP_FORMAT_DLFLOAT`) — `FP_FORMAT_FP32` | `FP_FORMAT_BFLOAT16` | `FP_FORMAT_DLFLOAT`. No sim rebuild; payload is 1024 B in every format.

## 3. Build the simulator (slow — only after a Scala edit)

```bash
cd sims/verilator
make CONFIG=RecursiveDoublingWithDMAConfig
```

## 4. Run

```bash
cd sims/verilator
RUN=blk64_ch16_lag4_j0_s1        # one unique name per config, reused for both files
make CONFIG=RecursiveDoublingWithDMAConfig \
     BINARY=../../tests/collective/llm-driven/recursivedoubling_llm.riscv \
     run-binary 2>&1 | tee logs/$RUN
cp output/chipyard.harness.TestHarness.RecursiveDoublingWithDMAConfig/recursivedoubling_llm.out logs/$RUN.out
```
The `cp` is not optional: the `.out` is the only source of `STATE_SUMMARY` and the next run overwrites it.

## 5. Read the result

```bash
grep -E "LATENCY_CSV|SUCCESS|DEADLOCK" logs/$RUN    # latency + pass/fail
grep "STATE_SUMMARY" logs/$RUN.out                  # one line per collective
```
All fields are cycle counts, reset per collective.
The first six are **disjoint and complete** — `idle + recv + dma + fpadd + send + waitalloc == total`:

| Field | FSM state | Meaning |
|-------|-----------|---------|
| `total` | — | Every cycle of the collective, hardware only. **The figure of merit** — quote this, not `TOTAL_CYCLES`. |
| `idle` | `s_idle` | Nothing to do — no packet arriving, no chunk ready. |
| `recv` | `s_recv_meta2`, `s_recv_data` | Streaming a packet in; 1 word/cycle when the NIC keeps up. |
| `dma` | `s_dma_*`, `s_wait_*` | TileLink read/write of chunk data to and from TLRAM. |
| `fpadd` | `s_fp_add_pipe` | FP add pipeline; 128 words per chunk-level in every format. |
| `send` | `s_send_*` | Streaming a packet out. |
| `waitalloc` | `s_wait_alloc` | **Blocked** — chunk ready to store, no free block. **The TLRAM cost.** |

The rest overlap the partition — never sum them in:

| Field | Meaning |
|-------|---------|
| `poolempty` | Cycles with zero free blocks, blocking or not. Pressure indicator, **not** a cost — it ran 26% of a passing run before the DMA rework and 1.9% after, with `waitalloc` at 0 throughout. |
| `tl_dwait` | Cycles in a wait state with no TileLink response yet: the exposed round-trip inside `dma`. `0` = TLRAM answers immediately. |
| `install_mem` | Cycles the NIC had data and was refused for lack of a free block. Excludes a chunk being written through during receive, which already owns its block. |
| `install_state` | Cycles the NIC had data and was refused because the FSM was busy. |
| `outnotready` | Cycles the accelerator had output ready and the NIC would not take it. |
| `blocks_hwm` | Peak **concurrent** blocks in use (freeing lowers it). Valid only when strictly below `numMemoryBlocks`. |

`TOTAL_CYCLES` in `logs/$RUN` is whole-collective latency including tester overhead — packet generation and result checking in software.
It is **not** a hardware number and the two are not proportional: step 3 cut `total` by 9216 cycles and `TOTAL_CYCLES` by only ~3300, because `localCpuQueue` lets the tester run far ahead of the accelerator (which is what `install_state` counts).
Use it for pass/fail and end-to-end latency; use `total` and its buckets for anything about the hardware.
`NIC.scala:537 … Aborting` is RX-queue overflow — raise `numMemoryBlocks`, lower `LAG`, or raise `localCpuQueue`.
Both marker lines are space-separated `key=value`, and a run needs both files: `.out` has the hardware prints, `logs/$RUN` the CPU-side ones.

---

## 6. What to sweep

> **Baseline (2026-08-03, post DMA steps 1-3).** blk16 / CHUNKS=16 / LAG=4 / J=0 / SEED=1 / SETS=2 / DLFloat, PASSED.
> `total=32328 idle=112 recv=8426 dma=9456 fpadd=6144 send=8190 waitalloc=0 poolempty=585 tl_dwait=0 install_mem=195 install_state=23059 outnotready=0 blocks_hwm=16`
> `TOTAL_CYCLES=105430` — tester-bound and not a hardware number (§5).
>
> Prior, post steps 1-2 (2026-08-01): `total=41544 dma=18672 poolempty=777 install_mem=387 install_state=32019 TOTAL_CYCLES=108765`, rest identical.
>
> `dma` is 29% and `waitalloc` is **exactly 0**, so DMA binds and memory does not (§7).
> `blocks_hwm=16` of 16 is clipped, so the working set is ≥16 and still unmeasured — hence blk64 for grid A.
> Faster DMA has *lowered* memory pressure (§7), so blk16 is further from binding than when the study started, not closer.

**A and B are the automation's job** — one sim build, then `-D` flags only. C onward needs a Scala edit and a rebuild per point.

| # | Stage | Sim build | Runs | Owner |
|---|-------|-----------|------|-------|
| A | **Feasibility grid** — `CHUNKS ∈ {4,8,16,32}` x `LAG ∈ {0,1,2,4,8,12}` | blk64, once | 24 | **automation** |
| B | Variance — `JITTER ∈ {1,2,4}` x `SEED ∈ {1..5}` at A's tightest passing point | reuse A's | 15 | **automation** |
| C | Floor — sweep `numMemoryBlocks` **down** | 6-8 builds | 12-16 | automation, after A+B |
| D | DMA rework (§7) — steps 1-3 done, 4 open | separate config | — | manual |
| E | `maxChunks` area | Vivado | — | manual |

**A** maps the feasible region at fixed TLRAM: for each `(CHUNKS, LAG)`, does it pass and at what cost.
Primary outputs are `waitalloc` and `total`, which stay valid whether or not `blocks_hwm` clips — 24 points, zero rebuilds, so it is the cheapest way to find which corners are reachable before spending builds on C.
Record `TOTAL_CYCLES` too, but rank points by `total` (§5).

**B** validates A rather than standing alone.
LAG/JITTER/SEED are a synthetic stand-in for network disorder, so if A's tightest point swings across seeds then every single-seed point needs error bars; a tight result licenses one seed everywhere else.

**C** is the sizing answer: sweep `numMemoryBlocks` down to where `total` first rises or `waitalloc` first goes positive.
That is *how little* memory it can have, not *how much it would use* — a greedy allocator inflates the latter to fill any pool. Compare against `3 × LAG`.

**Reject the run, do not record it:**
- `idle + recv + dma + fpadd + send + waitalloc != total` → counters stale against the FSM
- `dma`/`fpadd`/`send` differ from another run at the same CHUNKS → not comparable; they are byte-driven and fixed across LAG, JITTER, SEED **and** FORMAT
- `CHUNKS >= maxChunks` → silent bit-drop that looks exactly like a deadlock
- missing `logs/$RUN.out` → no `STATE_SUMMARY`

**`blocks_hwm == numMemoryBlocks` invalidates that field only** — the peak is pinned to the pool, so it is a lower bound. Keep the rest of the row.
`install_mem > 0` always accompanies it (it can only tick when `numFreeBlocks == 0`) and is ordinary backpressure, not an error: the baseline above PASSED with `install_mem=195`.

A HANG is a **result** — record it with its knobs and the `sim_fail` code.
**Do not sweep `maxChunks`**: nothing is bounded by it, so cycles come out flat while every point costs a rebuild. It is an area knob — measure it in Vivado.
Keep `SETS=1` except to exercise the collective-ID reset path, and one core for the whole study.

---

## 7. The DMA path is the real axis

`dma` is 29% of the run while `waitalloc` is 0, so TLRAM sizing still tunes a resource that costs nothing.
The count is exact, not approximate — beats are 16 B and one beat costs one cycle:

```
per chunk:  192 write beats + 384 read beats            = 576
16 x 576 + 48 (s_wait_read_done) + 192 (pass drain)     = 9456
```
Writes: processed only, L0/L1/L2 64 each — incoming writes are free (step 2).
Reads: L1/L2/L3 each do **two** 64-beat passes — phase 1 reads `incomingBlockFields(level)`, phase 2 `processedBlockFields(level-1)`.
The model reproduces the measured 9456 exactly, and the 240-cycle remainder is beat-width independent — it did not move across step 3.

**Step 1 (2026-07-31)** split the issue/retire counters and rotated source IDs so requests pipeline: a beat costs 1 cycle instead of 2. `49200 → 24816`.
**Step 2 (2026-08-01)** issues each incoming word's Put as it lands in `s_recv_data`, so the incoming write beats per chunk-level overlap `recv` instead of following it. `24816 → 18672`, `recv` unchanged.
**Step 3 (2026-08-03)** widened the beat to 16 B. `18672 → 9456`, and `total 41544 → 32328`: the deltas are **equal at 9216**, with `idle` unmoved at 112, so time removed from the DMA is time the collective does not spend.
`tl_dwait` stayed 0 throughout — TLRAM answers in one cycle, so outstanding depth is not the limit.

Step 3's shape, since it is the template for widening again: a new `memWidth` param sits beside `dataWidth`, which stays at `NET_IF_WIDTH` because it also drives `io.in`/`io.out`.
Beat geometry lives in `mem*` params and `MEM_*` constants; `ELEMENTS_PER_WORD` is network-only and survives at just `s_recv_data` and `s_send_data`.
Receive write-through was the one real restructure: a beat now spans two arrivals, so `tl.a.fire` is no longer the same event as `incoming_fire` — the first word stages in `wtStage` and only the second joins on the A channel.

Remaining levers:
1. **32-byte beats** — halves the remaining 9216 beat cycles, worth roughly `total -14%`. Costs a second `ELEMENTS_PER_WORD` split and staging four arrivals per beat instead of two. Weigh it; it is not obviously worth the write-through complexity.
2. **The `s_wait_write` fast-track is dead code** — it tests `chunkArrivedBitmap` in the same cycle that sets it, so the branch never fires and every incoming chunk waits for the background searcher instead. Predates the rework, so all measurements here are consistent; the gain is in `idle`, not `dma`.

Not available: the accelerator is not on the 128-bit system bus — it binds point-to-point to a private `TLRAM` at [NIC.scala:997](../chipyard/generators/icenet/src/main/scala/NIC.scala#L997) whose `beatBytes` derives from `memWidth`, so no bus width is wasted; and chunk-sized bursts trip TLMonitor, since `supportsGet = TransferSizes(1, beatBytes)` makes `maxTransfer` track the beat (`size > 4` at 16 B). Bursting needs a `TLFragmenter`.
`memBytesPerBeat` must stay a power of 2 — the address stride is a shift and `wtWordInBeat` a slice — and a `require` guards it.

**Sizing depends on DMA speed**, and the measured direction is that faster DMA *lowers* the requirement: steps 1-3 cut `poolempty` 18700 → 9810 → 777 → 585 even though step 2 also claims each block ~128 cycles earlier.
Only the ordering floor (`maxLevel × LAG`, capped by CHUNKS) is fixed, so run grid A before and after any DMA change.
