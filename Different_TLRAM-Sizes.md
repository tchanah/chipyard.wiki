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

## 3. Build the Verilator simulator  (slow — only after editing BoomConfigs.scala)

```bash
cd sims/verilator
make CONFIG=RecursiveDoublingWithDMAConfig
```

## 4. Run

```bash
cd sims/verilator
make CONFIG=RecursiveDoublingWithDMAConfig \
     BINARY=../../tests/collective/llm-driven/recursivedoubling_llm.riscv \
     run-binary 2>&1 | tee logs/run_blk16_ch8
```

## 5. Read the result

```bash
grep -E "LATENCY_CSV|SUCCESS|DEADLOCK" logs/run_blk16_ch8        # latency + pass/fail
grep "STATE_CYCLES" output/chipyard.harness.TestHarness.RecursiveDoublingWithDMAConfig/recursivedoubling_llm.out | tail -1
```
- `LATENCY_CSV … TOTAL_CYCLES=…` — total cycles for the collective (lower = faster).
- `STATE_CYCLES … memstall=…` — cycles stalled waiting for memory (0 = no reuse pressure).
- `NIC.scala:537 … Aborting` — sustained backpressure overflowed the RX queue → raise `numMemoryBlocks`, lower `LAG`, or raise `localCpuQueue` (NIC.scala:1444).

The `.out` file (second grep above) holds the hardware prints (`STATE_CYCLES`, `PASSED`/`Aborting`) and is **overwritten every run** — unlike you `logs/` file, which survives if uniquely named. 
Make sure to save it corresponding to the logs to ensure testing accross multiple runs. 