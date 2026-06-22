# Testing different TLRAM sizes (Verilator)

Two knobs, two builds, one run. All paths from the `chipyard/` repo root.

## 1. Set the knobs

**TLRAM size** — edit `generators/chipyard/src/main/scala/config/BoomConfigs.scala`, in
`RecursiveDoublingWithDMAConfig`:

```scala
new icenet.collective.WithRecursiveDoublingWithDMA(EnableDebug = true, maxChunks = 64, numMemoryBlocks = 16) ++
new icenet.WithIceNIC(inBufFlits = 16000) ++
```
- `numMemoryBlocks` = TLRAM size in KB (1 block = 1 KB). **Must be a power of 2** (2, 4, 8, 16, 32, 64, …).
- `inBufFlits` = NIC receive buffer. Raise it (e.g. 16000) if the run crashes on `NIC.scala:537` under tight memory.

**Chunk count** — passed at tester build time (next step), not edited in a file.

## 2. Build the tester  (fast — do this whenever chunk count changes)

```bash
cd tests/collective/llm-driven
make clean && make CHUNKS=8 SETS=1      # CHUNKS = chunks/level; SETS = repeats
```
`CHUNKS` must be `<= maxChunks` (64).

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
- `NIC.scala:537 … Aborting` — memory too small for the buffer to absorb backpressure → raise `numMemoryBlocks` or `inBufFlits`.

The `.out` file (second grep above) holds the hardware prints (`STATE_CYCLES`, `PASSED`/`Aborting`) and is **overwritten every run** — unlike you `logs/` file, which survives if uniquely named. 
Make sure to save it corresponding to the logs to ensure testing across multiple runs. 