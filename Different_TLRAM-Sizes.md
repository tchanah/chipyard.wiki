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

**RX buffer** (only if a run aborts on `NIC.scala:537`) — the `localCpuQueue` depth at `NIC.scala:1444`, currently 6500.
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
| `total` | — | Every cycle of the collective. |
| `idle` | `s_idle` | Nothing to do — no packet arriving, no chunk ready. |
| `recv` | `s_recv_meta2`, `s_recv_data` | Streaming a packet in; 1 word/cycle when the NIC keeps up. |
| `dma` | `s_dma_*`, `s_wait_*` | TileLink read/write of chunk data to and from TLRAM. |
| `fpadd` | `s_fp_add_pipe` | FP add pipeline; 128 words per chunk-level in every format. |
| `send` | `s_send_*` | Streaming a packet out. |
| `waitalloc` | `s_wait_alloc` | **Blocked** — chunk ready to store, no free block. **The TLRAM cost.** |

The rest overlap the partition — never sum them in:

| Field | Meaning |
|-------|---------|
| `poolempty` | Cycles with zero free blocks, blocking or not. Pressure indicator, **not** a cost — it ran 21% of a passing run before the DMA rework and 1.9% after, with `waitalloc` at 0 throughout. |
| `tl_dwait` | Cycles in a wait state with no TileLink response yet: the exposed round-trip inside `dma`. `0` = TLRAM answers immediately. |
| `install_mem` | Cycles the NIC had data and was refused for lack of a free block. Excludes a chunk being written through during receive, which already owns its block. |
| `install_state` | Cycles the NIC had data and was refused because the FSM was busy. |
| `outnotready` | Cycles the accelerator had output ready and the NIC would not take it. |
| `blocks_hwm` | Peak **concurrent** blocks in use (freeing lowers it). Valid only when strictly below `numMemoryBlocks`. |

`TOTAL_CYCLES` in `logs/$RUN` is whole-collective latency including tester overhead.
`NIC.scala:537 … Aborting` is RX-queue overflow — raise `numMemoryBlocks`, lower `LAG`, or raise `localCpuQueue`.
Both marker lines are space-separated `key=value`, and a run needs both files: `.out` has the hardware prints, `logs/$RUN` the CPU-side ones.

---

## 6. What to sweep

> **Baseline (2026-08-01, post DMA steps 1-2).** blk16 / CHUNKS=16 / LAG=4 / J=0 / SEED=1 / SETS=2 / DLFloat, PASSED.
> `total=41544 idle=112 recv=8426 dma=18672 fpadd=6144 send=8190 waitalloc=0 poolempty=777 tl_dwait=0 install_mem=387 install_state=32019 outnotready=0 blocks_hwm=16`
> `TOTAL_CYCLES=108765` — so ~62% of wall clock is tester-side, not hardware.
>
> `dma` is 45% and `waitalloc` is **exactly 0**, so DMA binds and memory does not (§7).
> `blocks_hwm=16` of 16 is clipped, so the working set is ≥16 and still unmeasured — hence blk64 for grid A.
> Faster DMA has *lowered* memory pressure (§7), so blk16 is further from binding than when the study started, not closer.

**A and B are the automation's job** — one sim build, then `-D` flags only. C onward needs a Scala edit and a rebuild per point.

| # | Stage | Sim build | Runs | Owner |
|---|-------|-----------|------|-------|
| A | **Feasibility grid** — `CHUNKS ∈ {4,8,16,32}` x `LAG ∈ {0,1,2,4,8,12}` | blk64, once | 24 | **automation** |
| B | Variance — `JITTER ∈ {1,2,4}` x `SEED ∈ {1..5}` at A's tightest passing point | reuse A's | 15 | **automation** |
| C | Floor — sweep `numMemoryBlocks` **down** | 6-8 builds | 12-16 | automation, after A+B |
| D | DMA rework (§7) — steps 1-2 done, 3-4 open | separate config | — | manual |
| E | `maxChunks` area | Vivado | — | manual |

**A** maps the feasible region at fixed TLRAM: for each `(CHUNKS, LAG)`, does it pass and at what cost.
Primary outputs are `waitalloc` and `TOTAL_CYCLES`, which stay valid whether or not `blocks_hwm` clips — 24 points, zero rebuilds, so it is the cheapest way to find which corners are reachable before spending builds on C.

**B** validates A rather than standing alone.
LAG/JITTER/SEED are a synthetic stand-in for network disorder, so if A's tightest point swings across seeds then every single-seed point needs error bars; a tight result licenses one seed everywhere else.

**C** is the sizing answer: sweep `numMemoryBlocks` down to where `TOTAL_CYCLES` first rises or `waitalloc` first goes positive.
That is *how little* memory it can have, not *how much it would use* — a greedy allocator inflates the latter to fill any pool. Compare against `3 × LAG`.

**Reject the run, do not record it:**
- `idle + recv + dma + fpadd + send + waitalloc != total` → counters stale against the FSM
- `dma`/`fpadd`/`send` differ from another run at the same CHUNKS → not comparable; they are byte-driven and fixed across LAG, JITTER, SEED **and** FORMAT
- `CHUNKS >= maxChunks` → silent bit-drop that looks exactly like a deadlock
- missing `logs/$RUN.out` → no `STATE_SUMMARY`

**`blocks_hwm == numMemoryBlocks` invalidates that field only** — the peak is pinned to the pool, so it is a lower bound. Keep the rest of the row.
`install_mem > 0` always accompanies it (it can only tick when `numFreeBlocks == 0`) and is ordinary backpressure, not an error: the baseline above PASSED with `install_mem=18154`.

A HANG is a **result** — record it with its knobs and the `sim_fail` code.
**Do not sweep `maxChunks`**: nothing is bounded by it, so cycles come out flat while every point costs a rebuild. It is an area knob — measure it in Vivado.
Keep `SETS=1` except to exercise the collective-ID reset path, and one core for the whole study.

---

## 7. The DMA path is the real axis

`dma` is 45% of the run while `waitalloc` is 0, so TLRAM sizing still tunes a resource that costs nothing.
The count is exact, not approximate — beats are 8 B and one beat costs one cycle:

```
per chunk:  384 write beats + 768 read beats            = 1152
16 x 1152 + 48 (s_wait_read_done) + 192 (pass drain)    = 18672
```
Writes: processed only, L0/L1/L2 128 each — incoming writes are now free (step 2).
Reads: L1/L2/L3 each do **two** 128-beat passes — phase 1 reads `incomingBlockFields(level)`, phase 2 `processedBlockFields(level-1)`.

**Step 1 (2026-07-31)** split the issue/retire counters and rotated source IDs so requests pipeline: a beat costs 1 cycle instead of 2. `49200 → 24816`.
**Step 2 (2026-08-01)** issues each incoming word's Put as it lands in `s_recv_data`, so the 128 incoming write beats per chunk-level overlap `recv` instead of following it. `24816 → 18672`, `recv` unchanged.
`tl_dwait` stayed 0 through both — TLRAM answers in one cycle, so outstanding depth is not the limit.

Remaining levers:
1. **16-byte beats** — halves every traversal; `beatBytes = 16` at [NIC.scala:999](../chipyard/generators/icenet/src/main/scala/NIC.scala#L999) plus a DMA-only `MEM_ELEMENTS_PER_BEAT` split out of `ELEMENTS_PER_WORD`. → ~9300.
2. **The `s_wait_write` fast-track is dead code** — it tests `chunkArrivedBitmap` in the same cycle that sets it, so the branch never fires and every incoming chunk waits for the background searcher instead. Predates the rework, so all measurements here are consistent; the gain is in `idle`, not `dma`.

Not available: the accelerator is not on the 128-bit system bus — it binds point-to-point to a private `TLRAM(beatBytes = 8)` at [NIC.scala:997](../chipyard/generators/icenet/src/main/scala/NIC.scala#L997), so no bus width is wasted; and chunk-sized bursts trip TLMonitor, since `supportsGet = TransferSizes(1, beatBytes)` makes `maxTransfer == 8`. Bursting needs a `TLFragmenter`.

**Sizing depends on DMA speed**, and the measured direction is that faster DMA *lowers* the requirement: steps 1-2 cut `poolempty` 18700 → 777 even though step 2 also claims each block ~128 cycles earlier.
Only the ordering floor (`maxLevel × LAG`, capped by CHUNKS) is fixed, so run grid A before and after any DMA change.
