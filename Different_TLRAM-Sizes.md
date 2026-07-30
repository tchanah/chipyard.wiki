# Testing different TLRAM sizes (Verilator)

Set the knobs, two builds, one run. All paths from the `chipyard/` repo root.

## 1. Hardware knobs (need a sim rebuild)

**TLRAM size** — `generators/chipyard/src/main/scala/config/BoomConfigs.scala`, in
`RecursiveDoublingWithDMAConfig`:

```scala
new icenet.collective.WithRecursiveDoublingWithDMA(EnableDebug = true, maxChunks = 64, numMemoryBlocks = 16) ++
```
- `numMemoryBlocks` = TLRAM size in KB (1 block = 1 KB). **Must be a power of 2** (2, 4, 8, 16, 32, …).

**RX buffer** (only if a run crashes on `NIC.scala:537` under tight memory) —
`generators/icenet/src/main/scala/NIC.scala:1444`, the `localCpuQueue` depth:

```scala
val localCpuQueue = Module(new Queue(chiselTypeOf(netio.out.bits), 6500))
```
- All single-node traffic funnels through this queue; too small + sustained backpressure = `NIC.scala:537` abort. (`inBufFlits` does **not** help — it's upstream of the assertion.)

## 2. Build the tester  (fast — rebuild whenever any of these change)

```bash
cd tests/collective/llm-driven
make clean && make CHUNKS=16 LAG=12 JITTER=0 SEED=1 SETS=1
```
Tuning variables (all `-D` compile flags; default in parentheses):
- `CHUNKS` (4) — chunks sent per level (data volume). Must be `< maxChunks` (64).
- `SETS` (2) — full-collective repeats. Use `1` for a quick latency point.
- `LAG` (2) — arrival pipeline depth in chunks. `0` = chunk-major (min memory); `>= CHUNKS` = level-major (worst case, deadlock-prone). **Peak memory ≈ `maxLevel × LAG` (= 3×LAG for 8 nodes), because a chunk stays resident across all `maxLevel` hops. Rule of thumb: `numMemoryBlocks` must exceed `3×LAG` (or `CHUNKS`, whichever is smaller) or it deadlocks.**
- `JITTER` (0) — ± reorder window around each pipeline slot (`0` = clean deterministic order).
- `SEED` (1) — jitter pattern seed. **Fix it when comparing TLRAM sizes; sweep it for variance.**
- `FORMAT` (`FP_FORMAT_DLFLOAT`) — `FP_FORMAT_FP32` | `FP_FORMAT_BFLOAT16` | `FP_FORMAT_DLFLOAT`. Changes elements-per-chunk (256 vs 512) and the adder path, but **no sim rebuild** — the hardware selects its element count at runtime from the `fp_format` header byte. Payload stays 1024 B either way.

## 3. Build the Verilator simulator  (slow — only after editing BoomConfigs.scala)

```bash
cd sims/verilator
make CONFIG=RecursiveDoublingWithDMAConfig
```

## 4. Run

```bash
cd sims/verilator
RUN=run_blk16_ch16_lag4_j0_s1     # one unique name per config -- reused for both files below
make CONFIG=RecursiveDoublingWithDMAConfig \
     BINARY=../../tests/collective/llm-driven/recursivedoubling_llm.riscv \
     run-binary 2>&1 | tee logs/$RUN
cp output/chipyard.harness.TestHarness.RecursiveDoublingWithDMAConfig/recursivedoubling_llm.out logs/$RUN.out
```
The `cp` is not optional: that `.out` is the **only** source of `STATE_CYCLES` (and therefore of `memstall`), and it is overwritten by the very next run.

## 5. Read the result

```bash
grep -E "LATENCY_CSV|SUCCESS|DEADLOCK" logs/$RUN        # latency + pass/fail
grep "STATE_CYCLES" logs/$RUN.out | tail -1             # memstall / dma / fpadd / send
```
- `LATENCY_CSV … TOTAL_CYCLES=…` — total cycles for the collective (lower = faster).
- `STATE_CYCLES … memstall=…` — cycles stalled waiting for memory (0 = no reuse pressure).
- `NIC.scala:537 … Aborting` — sustained backpressure overflowed the RX queue → raise `numMemoryBlocks`, lower `LAG`, or raise `localCpuQueue` (NIC.scala:1444).

The `.out` holds the hardware prints (`STATE_CYCLES`, `PASSED`/`Aborting`) and the `logs/` file holds the CPU-side prints (`LATENCY_CSV`, `SUCCESS`), so a run is only fully readable with both.
Keeping the `$RUN` name identical across the two (see §4) is what makes a sweep reconstructable after the fact.

---

## 6. What to sweep

> **Baseline (2026-07-29, post-prebuild).** blk16 / CHUNKS=16 / LAG=4 / J=0 / SEED=1 / SETS=1 → `TOTAL_CYCLES=99731`, `cyc_total=72020`, `memstall=18700`, `dma=49200`, `fpadd=6144`, `send=8190`, PASSED.
> The tester now prebuilds packets outside the timing window and no longer blocks on `SEND_COMP`, which cut `cyc_total` 3.9x (283742 → 72020) and took the accelerator from 22% to 88% busy.
> `memstall` went 0 → 18700, so 16 blocks now genuinely bind and **the deadlock boundary has moved down**; pre-change numbers are not comparable.

Run the stages in order — 0-4 are `make` in seconds and they aim Stage 5, the only one that rebuilds the sim.

| Stage | Fixed | Sweep | Runs | Output |
|-------|-------|-------|------|--------|
| 0 Baseline | blk16, CHUNKS=16, LAG=4, J=0, SEED=1 | — | 1 | **done, see above** |
| 1 **Boundary** | blk16, CHUNKS=16, J=0 | `LAG ∈ {0,1,2,3,4,6,8}` | 7 | LAG where `memstall`>0, and where it hangs |
| 2 Volume | blk16, J=0 | `CHUNKS ∈ {4,8,16,32}` at 2 LAGs from S1 | 7 | how the boundary shifts with CHUNKS |
| 3 Variance | near-boundary config from S1 | `JITTER ∈ {1,2,4}` x `SEED ∈ {1..5}` | 15 | median + spread |
| 4 Format | stress config from S1 | `FORMAT ∈ {FP32, BFLOAT16, DLFLOAT}` | 3 | per-format cost — FP32 vs DLFloat already measured flat, see below |
| 5 TLRAM (hours) | stress config from S1-3 | `numMemoryBlocks ∈ {8,16,32,64}` | 4 builds | the actual TLRAM answer |

Stage 1 is the primary experiment; check its hangs against the §2 rule of thumb (`numMemoryBlocks <= min(3 x LAG, CHUNKS)`), which pre-change predicted the blk16/ch16 hang at LAG=12 correctly but is now untested — pressure already starts at LAG=4, well below the predicted hang point, so treat the rule as predicting the hang and `memstall` as the early warning.

**Record per run** (nothing aggregates these today — each run leaves only `logs/$RUN` and `logs/$RUN.out`, so collecting them is the automation's job):
```
knobs   : numMemoryBlocks, maxChunks, CHUNKS, LAG, JITTER, SEED, SETS, FORMAT, core
result  : PASS | HANG | ABORT
logs/$RUN     -> TOTAL_CYCLES                        (from the LATENCY_CSV line)
logs/$RUN.out -> cyc_total, memstall, dma, fpadd, send   (from the last STATE_CYCLES line)
```
Both marker lines are space-separated `key=value`, not comma-separated — `LATENCY_CSV` is a grep tag, not a format.
`memstall` is the headline metric, not `TOTAL_CYCLES` — it is the only number that reflects the hardware rather than the tester, and `memstall = 0` means TLRAM never bound.
The buckets are not disjoint (`memstall` counts any cycle with no free block, including cycles also spent in DMA), so never sum them or expect them to reach `cyc_total`.
**Validity check:** `dma`, `fpadd` and `send` are byte-driven, so at fixed CHUNKS they must stay identical across every LAG, JITTER, SEED **and FORMAT** — only `memstall` and `cyc_total` may move, and if the other three drift, the run is not comparable.

**Rules**
- `CHUNKS < maxChunks` **strictly** — `(1.U(MAX_CHUNKS.W)) << chunkIndex` silently drops bits at or above the width with no assert, and the symptom looks exactly like a deadlock, so guard it at build time.
- One core for the whole study, since the core is the packet feeder and sets the measured rate — for Rocket, first add `numMemoryBlocks` and `EnableDebug = true` to `RecursiveDoublingWithDMARocketConfig`, which currently defaults to 1024 blocks and emits no `STATE_CYCLES`.
- A hang is a data point, so record it with its knobs and a timeout rather than discarding the run.
- Save the `.out` beside every log using the `$RUN` recipe in §4, since without it the run has no `memstall` and cannot be used.

**Do not sweep `maxChunks`** — no loop is bounded by it (the chunk searcher runs against the runtime `totalChunksForCollective`), so cycles come out flat while each point costs a rebuild.
It is an area knob: measure it in Vivado utilization, not Verilator cycles.
Keep `SETS=1` except to exercise the collective-ID reset path.

**FORMAT is not a latency axis.** FP32 at the baseline config (blk16/ch16/LAG=4, `SETS=2`, PASSED) gave `cyc_total=72017` against DLFloat's `72020`, with `memstall=18700`, `dma=49200`, `fpadd=6144` and `send=8190` bit-identical in both.
The reason is that `fpadd` tracks words-per-chunk (payload / 8 = 128), not elements — 256 elements across 2 FP32 adders and 512 across 4 16-bit adders are the same 128 cycles — and payload is 1024 B in every format.
Treat FORMAT as a precision/correctness axis; BF16 is the only one not yet run, and it shares the packed path and adder module with DLFloat.