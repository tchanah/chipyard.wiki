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

> **Baseline (2026-08-03, DMA rework complete, `memWidth=256`).** blk16 / CHUNKS=16 / LAG=4 / J=0 / SEED=1 / SETS=2 / DLFloat, PASSED.
> `total=27720 idle=112 recv=8426 dma=4848 fpadd=6144 send=8190 waitalloc=0 poolempty=489 tl_dwait=0 install_mem=99 install_state=18579 outnotready=0 blocks_hwm=16`
> `TOTAL_CYCLES=103979` — tester-bound and not a hardware number (§5).
>
> History at this config: `total` 41544 → 32328 → 27720, `dma` 18672 → 9456 → 4848.
>
> `dma` is now 17% and `waitalloc` is **exactly 0**, so memory still does not bind (§7).
> `blocks_hwm=16` of 16 is clipped, so the working set is ≥16 and still unmeasured — hence blk64 for grid A.
> Faster DMA has *lowered* memory pressure (§7), so blk16 is further from binding than when the study started, not closer.

**A and B are the automation's job** — one sim build, then `-D` flags only. C onward needs a Scala edit and a rebuild per point.

| # | Stage | Sim build | Runs | Owner |
|---|-------|-----------|------|-------|
| A | **Feasibility grid** — `CHUNKS ∈ {4,8,16,32}` x `LAG ∈ {0,1,2,4,8,12}` | blk64, once | 24 | **automation** |
| B | Variance — `JITTER ∈ {1,2,4}` x `SEED ∈ {1..5}` at A's tightest passing point | reuse A's | 15 | **automation** |
| C | Floor — sweep `numMemoryBlocks` **down** | 6-8 builds | 12-16 | automation, after A+B |
| D | DMA rework (§7) — **complete**, frozen at 32 B | separate config | — | manual |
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
`install_mem > 0` always accompanies it (it can only tick when `numFreeBlocks == 0`) and is ordinary backpressure, not an error: the baseline above PASSED with `install_mem=99`.

A HANG is a **result** — record it with its knobs and the `sim_fail` code.
**Do not sweep `maxChunks`**: nothing is bounded by it, so cycles come out flat while every point costs a rebuild. It is an area knob — measure it in Vivado.
Keep `SETS=1` except to exercise the collective-ID reset path, and one core for the whole study.

---

## 7. The DMA path — reworked, now frozen

`cyc_dma` fell 49200 → 4848 over four changes and is 17% of `total`. `waitalloc` stayed exactly 0 throughout, so memory never bound.

**Beat model**, exact to the cycle at every width tested:

```
16 chunks x 9 transfers x memBeatsPerChunk + 240 fixed
```
9 = 3 write passes (L0-L2 processed only; incoming writes are free since step 2) + 6 read passes (L1-L3, each doing phase 1 from `incomingBlockFields(level)` and phase 2 from `processedBlockFields(level-1)`).
The 240 is `s_wait_read_done` plus drain tails, and is beat-width independent.

| Step | Change | `cyc_dma` |
|---|---|---|
| 1 (07-31) | Split issue/retire counters, rotate source IDs — a beat costs 1 cycle, not 2 | 49200 → 24816 |
| 2 (08-01) | Put each incoming word as it lands in `s_recv_data`, overlapping `recv` | 24816 → 18672 |
| 3 (08-03) | `memWidth = 128` — 16 B beats | 18672 → 9456 |
| 3b (08-03) | `memWidth = 256` — 32 B beats | 9456 → 4848 |

Steps 3 and 3b each moved `total` by exactly the same amount as `cyc_dma` with `idle` unmoved, so DMA time is time the collective does not spend.
`tl_dwait` stayed 0 throughout — TLRAM answers in one cycle, so outstanding depth is never the limit.

**Widening is one number.** `memWidth` sits beside `dataWidth`, which stays at `NET_IF_WIDTH` because it also drives `io.in`/`io.out`.
Beat geometry lives in the `mem*` params and `MEM_*` constants; `ELEMENTS_PER_WORD` is network-only, surviving at just `s_recv_data` and `s_send_data`.
Receive write-through is the only real restructure and is already generic in `WORDS_PER_BEAT`: `tl.a.fire` is no longer the same event as `incoming_fire`, so words stage in `wtStage` and only the last of each beat joins on the A channel.

**Frozen at 32 B (2026-08-03)** — not infeasibility, but diminishing returns against a deliverable.

| `memWidth` | `cyc_dma` | `total` | |
|---|---|---|---|
| 256 (32 B) | 4848 | 27720 | current |
| 512 (64 B) | 2544 | 25416 | predicted, -8.3% |
| 1024 (128 B) | 1392 | 24264 | predicted |

`total` floors at **23112** with the DMA at zero: `recv + send = 16616` is 72% of it and is pinned at 64 bits/cycle by `NET_IF_WIDTH`, shared with the NIC.
Everything left is small — 64 B is -8.3%, eliding the fast-track read pass ~768 cycles, and the dead `s_wait_write` fast-track ≤112 since its gain is in `idle` and `idle` is 112.

Two costs that do **not** scale with width, both checked:
- **Buffers** — `readWordCount * EPB + i` with constant `i` and power-of-2 `EPB` is `Cat(readWordCount, i)`, so each element is written from one fixed lane on an aligned contiguous write. Comparators go *down* as the beat widens.
- **BRAM** — `TLRAM` builds a byte-masked `SyncReadMem` with no `ram_style`, so Vivado infers BRAM (not URAM). Widening halves depth and doubles width at constant bit count: ~256 BRAM36 for the 1 MB production size at any width, of 2688 on the XCU250. `numMemoryBlocks` costs BRAM; `memWidth` does not.

What does scale is routing — ~1024 wires for a 512-bit A plus D — and that only bites if the placer splits the accelerator from its private RAM across SLRs. Only `buildbitstream` can answer it.

Not available: the accelerator is not on the 128-bit system bus — it binds point-to-point to a private `TLRAM` at [NIC.scala:997](../chipyard/generators/icenet/src/main/scala/NIC.scala#L997) whose `beatBytes` derives from `memWidth`, so no bus width is wasted; and chunk-sized bursts trip TLMonitor, since `supportsGet = TransferSizes(1, beatBytes)` makes `maxTransfer` track the beat (`size > 4` at 16 B). Bursting needs a `TLFragmenter`.
`memBytesPerBeat` must stay a power of 2 — the address stride is a shift and `wtWordInBeat` a slice — and a `require` guards it.

**Sizing depends on DMA speed**, and the measured direction is that faster DMA *lowers* the requirement: steps 1-3 cut `poolempty` 18700 → 9810 → 777 → 585 even though step 2 also claims each block ~128 cycles earlier.
Only the ordering floor (`maxLevel × LAG`, capped by CHUNKS) is fixed, so run grid A before and after any DMA change.
