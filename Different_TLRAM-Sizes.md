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
| `poolempty` | Cycles with zero free blocks, blocking or not. Pressure indicator, **not** a cost — runs ~26% even when `waitalloc` is 0. |
| `tl_dwait` | Cycles in a wait state with no TileLink response yet: the exposed round-trip inside `dma`. `0` = TLRAM answers immediately. |
| `install_mem` | Cycles the NIC had data and was refused for lack of a free block. |
| `install_state` | Cycles the NIC had data and was refused because the FSM was busy. |
| `outnotready` | Cycles the accelerator had output ready and the NIC would not take it. |
| `blocks_hwm` | Peak **concurrent** blocks in use (freeing lowers it). Valid only when strictly below `numMemoryBlocks`. |

`TOTAL_CYCLES` in `logs/$RUN` is whole-collective latency including tester overhead.
`NIC.scala:537 … Aborting` is RX-queue overflow — raise `numMemoryBlocks`, lower `LAG`, or raise `localCpuQueue`.
Both marker lines are space-separated `key=value`, and a run needs both files: `.out` has the hardware prints, `logs/$RUN` the CPU-side ones.

---

## 6. What to sweep

> **Baseline (2026-07-30).** blk16 / CHUNKS=16 / LAG=4 / J=0 / SEED=1 / SETS=2 / DLFloat, PASSED.
> `total=72063 idle=103 recv=8426 dma=49200 fpadd=6144 send=8190 waitalloc=0 poolempty=18700 tl_dwait=0 install_mem=18154 install_state=54545 outnotready=0 blocks_hwm=16`
>
> `dma` is 68.3% and `waitalloc` is **exactly 0**, so DMA binds and memory does not (§7).
> `blocks_hwm=16` of 16 is clipped, so the working set is ≥16 and still unmeasured — hence blk64 for grid A.

**A and B are the automation's job** — one sim build, then `-D` flags only. C onward needs a Scala edit and a rebuild per point.

| # | Stage | Sim build | Runs | Owner |
|---|-------|-----------|------|-------|
| A | **Feasibility grid** — `CHUNKS ∈ {4,8,16,32}` x `LAG ∈ {0,1,2,4,8,12}` | blk64, once | 24 | **automation** |
| B | Variance — `JITTER ∈ {1,2,4}` x `SEED ∈ {1..5}` at A's tightest passing point | reuse A's | 15 | **automation** |
| C | Floor — sweep `numMemoryBlocks` **down** | 6-8 builds | 12-16 | automation, after A+B |
| D | DMA rework (§7) | separate config | — | manual |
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

`dma` is 68.3% of the run while `waitalloc` is 0, so TLRAM sizing currently tunes a resource that costs nothing.
Two properties explain the 49200 cycles, and neither is memory speed:

- **8-byte beats.** [`:637`](../chipyard/generators/icenet/src/main/scala/collective/RecursiveDoublingWithDMA.scala#L637) sets `tl.a.bits.size := log2Ceil(BYTES_PER_WORD)` against a 128-bit bus — half the bus idle on every beat.
- **One transaction in flight.** `source := 0.U` at `:638`/`:787`, responses filtered on source 0 at `:725`/`:812`. `sourceIds` already passes 8 and reaches `IdRange` at `:62`, unused.

`tl_dwait = 0` says the second costs nothing today: responses are always already valid on entry to a wait state, so there is no exposed latency to hide.
The cost is per-word FSM traversal — ~3.4 cycles per 8 bytes across ~14k words.

So reduce transaction *count*:
1. **16-byte beats** to match the bus — halves the traversals; contained change to the size field, address stride and packing.
2. **Multi-beat burst** — one `Get`/`Put` per chunk streaming 64 beats, removing the per-word state machine.

Source-ID pipelining is **not** indicated; revisit only if `tl_dwait` goes non-zero.
~20k of `dma` is unexplained by a 2-cycle-per-word model — double reads (phase 1 + phase 2) or A-channel backpressure; a `tl.a.valid && !tl.a.ready` counter would separate them.

**Sizing depends on DMA speed**, and the direction is not obvious: faster DMA frees blocks sooner but also accepts input sooner.
Only the ordering floor (`maxLevel × LAG`, capped by CHUNKS) is fixed, so run grid A before and after any DMA change.
