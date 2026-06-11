# Design-Space Exploration — Verilator Sweeps

Four parameter axes to tune `RecursiveDoublingWithDMA`, with the exact edits and how to measure each in Verilator (metric = **cycles per collective**). 
Paths are relative to the `chipyard/` repo root.

## Measurement Setup

```bash
# rebuild sim after any Scala edit; rebuild C test after any C edit; then run
cd chipyard/sims/verilator && make CONFIG=RecursiveDoublingWithDMAConfig
cd chipyard/tests/collective && make recursivedoublingforchunksveri.riscv
cd chipyard/sims/verilator && make CONFIG=RecursiveDoublingWithDMAConfig \
     BINARY=../../tests/collective/recursivedoublingforchunksveri.riscv run-binary 2>&1 | tee logs/run
```

- **Add a cycle metric:** `recursivedoublingforchunksveri.c` only checks pass/fail. 
Copy the `rdcycle()` pattern from `tests/collective/latency_tester/recursivedoubling_latency.c` — grab `cycle_start` before the first packet, `cycle_end` at the final (Level 4) response, print the delta.
- **Speed up runs:** set `NUM_TEST_SETS = 1` (`recursivedoublingforchunksveri.c:41`).
- **Optional per-state cycle counter:** count cycles in `s_dma_*`, `s_fp_add_pipe`, and `s_wait_alloc`.
This one instrument serves every axis — `s_wait_alloc` = reuse/backpressure (Axes 1-2), `s_dma_*` vs `s_fp_add_pipe` = DMA-vs-compute split (Axes 3-4).
- Log one CSV row per config: `(tlramBytes, numMemoryBlocks, maxChunks, chunksRun, chunkBytes, fp32Adders, cycles, pass/fail)`.
`chunksRun` (= `MAX_CHUNKS_PER_LEVEL`) is the latency variable; `maxChunks` is just capacity.

---

## Axis 1 — TLRAM size

Data load is fixed (~1 MB working set); **TLRAM is the variable**. 
Big TLRAM holds all intermediate data (no reuse); small TLRAM forces block reuse → when no block is free, `io.in.ready` drops (`RecursiveDoublingWithDMA.scala:1277`) and the NIC backpressures.

- **Change:** `NIC.scala:984` TLRAM span (`0x100000-1` = 1 MB → `0x400000-1` = 4 MB) **and** `BoomConfigs.scala:88` add `numMemoryBlocks = TLRAM_bytes/1KB` (must agree).
- **Measure:** sweep the TLRAM-to-load ratio; cycles flat when memory is ample, rise when reuse is forced. 
**Caveat:** the C test only uses 4 chunks (`:42`), so with `numMemoryBlocks=1024` everything fits and you'll see nothing — drop `numMemoryBlocks` (or raise chunk count) so reuse is exercised.

## Axis 2 — `maxChunks` (capacity) and chunk count (data volume)

`maxChunks` is the per-level tracking **capacity** — raising it adds bookkeeping (per-level arrived/processed bitmaps `MAX_CHUNKS×levels×2`, packed block-index tables `MAX_CHUNKS×log2(blocks)`, wider `(1<<chunkIndex)` shifters) → **area cost**. 
Latency is driven by the **actual chunk count**, not the capacity: chunks process one at a time, the background searcher (`:1242`) scans linearly over `totalChunks × levels`, and at fixed TLRAM more chunks force reuse → backpressure (couples to Axis 1).

- **Change:** capacity → `BoomConfigs.scala:88` `maxChunks = <M>`. 
Chunk count actually run → C `MAX_CHUNKS_PER_LEVEL` (`recursivedoublingforchunksveri.c:42`), which must stay **≤** `maxChunks`.
- **Measure:** sweep `MAX_CHUNKS_PER_LEVEL` (data volume) → cycles rise with chunk count, steeper at small TLRAM. 
Sweeping `maxChunks` alone (capacity, count fixed) → flat cycles, only area changes.

## Axis 3 — Packet / chunk size

1 KB payload (128 words/chunk). Bigger packets only amortize per-packet overhead (pipeline is DMA-bound), so expect diminishing returns. 
Size is **hardcoded in several places**, not one param.

- **Change (Scala):** `RecursiveDoublingWithDMA.scala` `NUM_ELEMENTS_FP32`/`NUM_ELEMENTS_16BIT` (`:109-110`), `currentNumElements`/`currentNumDataWords` (`:247-250`), `NUM_WORDS_PER_CHUNK` (`:1004`), and `numElements` in `BoomConfigs.scala:88`.
- **Change (RAM + C):** TLRAM `NIC.scala:984` ≥ `numMemoryBlocks × bytesPerChunk`; C tester `BUF_SIZE` (`:31`), `NUM_ELEMENTS` (`:61/:64`), `NUM_PACKED_WORDS` (`:69`), `DATA_PAYLOAD_LEN` (`:37`).
*(If a packet exceeds ~1518 B, also raise `packetMaxBytes` `NIC.scala:44` and `inBufFlits` `Configs.scala:29` for jumbo frames — not needed at 1 KB.)*
- **Measure:** 2-3 discrete consistent sizes; compare cycles vs the 1 KB baseline.

## Axis 4 — FP adder count

`NUM_FP32_ADDERS=2`, `NUM_16BIT_ADDERS=4` (`RecursiveDoublingWithDMA.scala:116-117`), one word/cycle.
FP-add hides under DMA, so more adders alone do nothing — they help only if the `s_fp_add_pipe` loop (`:907-1004`) processes >1 word/cycle **and** the DMA path is widened.

- **Change:** lines 116-117 (counts) + rewrite the `s_fp_add_pipe` loop + widen DMA (`sourceIds`).
- **Measure:** add a per-state cycle counter (time in `s_dma_*` vs `s_fp_add_pipe`) to confirm the design is DMA-bound; adder-only changes should show ~flat cycles.

---

**Invariants:** `numMemoryBlocks` must equal `TLRAM span / bytesPerChunk`; for Axis 3,
`DATA_PAYLOAD_LEN` (C) == `bytesPerChunk` (HW) == `NUM_WORDS_PER_CHUNK × 8`. 
Always confirm `SUCCESS: Test PASSED` before trusting a cycle count.
