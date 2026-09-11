From a fresh clone to an 8-node FireSim run of the `RecursiveDoublingWithDMA` AllReduce accelerator.

Setup: Ubuntu 24.04, 8x Alveo U250, Chipyard `main`, FireSim `1.21.0`, branch `collective-v2026.09` in all three repos.
Validated 2026-09-11: an 8-node throughput run matched the paper run (FP32, 1 chunk, median 1679 vs 1684 cycles).
Every FireSim change is in the fork, so nothing is patched by hand.

## Repos

| Repo | Branch | Carries |
|---|---|---|
| [tchanah/chipyard](https://github.com/tchanah/chipyard) | `collective-v2026.09` (= `main`) | Configs, harness, testers, Ubuntu 24.04 build fixes |
| [tchanah/icenet](https://github.com/tchanah/icenet) | `collective-v2026.09` (= `master`) | Accelerator RTL and NIC integration |
| [tchanah/firesim](https://github.com/tchanah/firesim) | `collective-v2026.09` (= `main`), on the `1.21.0` tag | Switch MAC routing, PyTorch UDP bridge, workloads, `managerinit` defaults, local-time log names |

Chipyard pins the icenet and FireSim commits.
After committing in a submodule, `git add` it in chipyard and commit, or fresh clones will not get the change.

## 1. Machine setup (once per machine)

Vivado 2021.1 builds bitstreams; Vivado Lab 2023.1 programs over JTAG.

```bash
sudo apt install libtinfo-dev libncurses-dev
sudo ln -s /lib/x86_64-linux-gnu/libtinfo.so.6 /lib/x86_64-linux-gnu/libtinfo.so.5
sudo ln -s /lib/x86_64-linux-gnu/libncurses.so.6 /lib/x86_64-linux-gnu/libncurses.so.5

cd /tools/Xilinx/Vivado_Lab/2023.1/data/xicom/cable_drivers/lin64/install_script/install_drivers/
sudo ./install_drivers && sudo usermod -a -G dialout $USER   # relogin/reboot to take effect
```

XDMA/XVSEC: stock Xilinx repo doesn't support 6.4+ kernels — use the `joonho3020` fork, and rebuild both whenever the kernel *version* changes:

```bash
git clone https://github.com/joonho3020/dma_ip_drivers ~/dma_ip_drivers_24 && cd ~/dma_ip_drivers_24
git checkout ubuntu-24-xdma && cd XDMA/linux-kernel/xdma
sed -i '/^EXTRA_CFLAGS/a ccflags-y += -I$(topdir)/include $(XVC_FLAGS)' Makefile   # kernel 7.0.0 ignores EXTRA_CFLAGS
sudo make install

git clone https://github.com/joonho3020/dma_ip_drivers ~/dma_ip_drivers_xvsec_24 && cd ~/dma_ip_drivers_xvsec_24
git checkout ubuntu-24-xvsec && cd XVSEC/linux-kernel/
make clean all && sudo make install
sudo depmod -a && sudo modprobe xvsec   # doesn't auto-load like XDMA does; the U250 flow doesn't need it today, but install it for when FireSim does
```

FireSim host setup, once `chipyard` exists (per [`docs.fires.im`](https://docs.fires.im/en/latest/Local-FPGA-Initial-Setup.html#initial-local-setup)):

```bash
sudo cp <chipyard>/sims/firesim/deploy/sudo-scripts/* /usr/local/bin
sudo cp <chipyard>/sims/firesim/platforms/xilinx_alveo_u250/scripts/* /usr/local/bin
ln -s ~/.ssh/firesim.pem ~/firesim.pem        # deploy/firesim hardcodes this path
sudo chown $USER:$USER /opt/firesim-db.json   # must be owned by you, not just readable
```

Skip `addgroup firesim` + sudoers if you already have passwordless `sudo` — the scripts run via `sudo` regardless of group membership.

## 2. Clone and build

```bash
git clone -b collective-v2026.09 https://github.com/tchanah/chipyard.git
cd chipyard
./build-setup.sh riscv-tools          # hours; run it in tmux
git -C generators/icenet switch collective-v2026.09
git -C sims/firesim switch collective-v2026.09
```

Do **not** clone with `--recursive`: the private `software/spec2026` submodule aborts it and leaves empty submodule worktrees.
`build-setup.sh` initialises every submodule itself and skips spec2026.
The submodules come up detached at the pinned commits; the two `switch` lines are only needed before committing in them.
If `build-setup.sh` dies mid-run leaving a corrupted sbt boot jar (`missing scala.tools.nsc.Global`): `rm -rf sims/firesim/sim/.sbt/boot/scala-2.12.19`, then resume with `-s 1 -s 2 ...` for the steps already done (needs `source ./env.sh` first in that shell).

In every shell:

```bash
source <chipyard>/env.sh
cd <chipyard>/sims/firesim && source sourceme-manager.sh    # puts `firesim` on PATH; must be sourced from sims/firesim
```

## 3. FireSim configs

```bash
cd <chipyard>/sims/firesim/deploy
firesim managerinit --platform xilinx_alveo_u250
```

The fork's sample configs already produce the 8-node setup: the RD build recipe, 8 FPGAs, the switch topology, synthesized prints and the throughput workload.
The FPGA db is `/opt/firesim-db.json` (all 8 cards); do not edit it.

> [!IMPORTANT]
> Run and build directories default to `/scratch/chettige/FIRESIM_RUNS_DIR`.
> Other users must point `default_build_dir` in `config_build.yaml` and `default_simulation_dir` in `config_runtime.yaml` at their own `/scratch` folder.

## 4. Build the bitstream

```bash
tmux new -s firesim_build
firesim buildbitstream                # ~3.5 h at 60 MHz, EXPLORE
```

Add the `config_hwdb.yaml` entry printed at the end; it is also saved under `deploy/built-hwdb-entries/`.
If a harness or connector change does not seem to take effect, `rm -rf sims/firesim/sim/generated-src/*` and rebuild.

## 5. Build the tester binaries

Testers build with CMake; the old per-directory Makefiles are gone.

```bash
cd <chipyard>/tests
cmake -S . -B build -D CMAKE_BUILD_TYPE=Debug     # once
make -C build -j8 rdthroughput-node{0..7}
```

| Workload (`deploy/workloads/`) | Binaries (`tests/build/`) | Source (`tests/collective/`) |
|---|---|---|
| `recursivedoubling_throughput.json` | `rdthroughput-node{0..7}.riscv` | `throughput_tester/recursivedoubling_throughput.c` |
| `recursivedoubling_latency.json` | `rdlatency-node{0..7}.riscv` | `latency_tester/recursivedoubling_latency.c` |
| `recursivedoublingforchunks-baremetal.json` | `rdchunks-node{0..7}.riscv` | `recursivedoublingforchunks.c` |
| `pytorch_gloo.json` | `pytorch-listener-node{0..7}.riscv` | `pytorch_listener.c` |

Test knobs are `#define`s in the sources (e.g. `NUM_FP_FORMAT_CONFIGS`, `TEST_FP_FORMAT`); plusargs do not work.
Add a new tester to `tests/CMakeLists.txt` with `add_collective_test` (one instance) or `add_collective_node_tests` (8 ranks, `-DNODE_RANK`).

## 6. Run

Pick the workload with `workload_name` in `config_runtime.yaml`, then:

```bash
firesim infrasetup                    # flashes all 8 cards, builds the switch
firesim runworkload
```

Live output is in `/scratch/chettige/FIRESIM_RUNS_DIR/sim_slot_N/uartlog`; only node0 prints results.
A finished run is copied to `deploy/results-workload/<time>-<workload>/`, one `uartlog` per node plus `switch0/switchlog`.
To stop early, copy the slot uartlogs first (a killed run is **not** copied back), then Ctrl-C `runworkload` and run `firesim kill`.
The manager's `deploy/logs/*runworkload*.log` holds no results, only status polling.

`pytorch_gloo` uses the switch's UDP bridge on port 5684; it is in the fork but untested on `1.21.0`.
The host side is in `pytorch/third_party/gloo`; see [Packet Creation with Pytorch](Testing-with-Pytorch).

## 7. Verilator (single node)

```bash
cd <chipyard>/tests
cmake -S . -B build -D LLM_CHUNKS=1 -D LLM_SETS=1 -D LLM_LAG=0
make -C build recursivedoubling_llm
cd ../sims/verilator
make CONFIG=RecursiveDoublingWithDMAConfig LOADMEM=1 BINARY=../../tests/build/recursivedoubling_llm.riscv run-binary
```

The LLM tester's knobs are CMake cache variables: `LLM_CHUNKS`, `LLM_SETS`, `LLM_LAG`, `LLM_JITTER`, `LLM_SEED`, `LLM_FORMAT`.
FireSim node binaries do not run on Verilator; use `recursivedoubling_llm` or `recursivedoublingforchunksveri`.
Run procedure and field glossary: [Testing Different TLRAM Sizes](Different_TLRAM-Sizes).

> [!WARNING]
> `localCpuQueue` is 260 (sized for FireSim, in `NIC.scala`).
> At `CHUNKS=16 LAG=4` the LLM tester overflows it and trips the assert at `NIC.scala:542`; `CHUNKS=1 SETS=1` passes.

## Where the design lives

| What | Where |
|---|---|
| Accelerator | `generators/icenet/src/main/scala/collective/RecursiveDoublingWithDMA.scala` (`WithRecursiveDoublingWithDMA`) |
| NIC integration, TLRAM, queues | `generators/icenet/src/main/scala/NIC.scala` (`RecursiveDoublingWithDMAWrapper`, `RecursiveDoublingWithDMAConnector`) |
| Verilator harness | `generators/chipyard/src/main/scala/harness/HarnessBinders.scala` (`WithRecursiveDoublingWithDMAHarness`) |
| Verilator config | `generators/chipyard/src/main/scala/config/BoomConfigs.scala` (`RecursiveDoublingWithDMAConfig`) |
| FireSim config | `generators/firechip/chip/src/main/scala/TargetConfigs.scala` (`FireSimRecursiveDoublingWithDMARocketConfig`) |
| Testers | `tests/collective/`, built by `tests/CMakeLists.txt` |

## Operational notes

- The U250s are shared with OpenNIC work, which leaves cards on a shell with a second PCIe function (`913f`).
  To take a card back: remove both functions under `/sys/bus/pci/devices/`, flash by serial with `firesim-fpga-util.py --serial Xilinx/<uid> --bitstream <bit> --fpga-db /opt/firesim-db.json`, then **warm-reboot**.
  A rescan alone is not enough: the bridge window sized at boot has no room for the 32 MB user BAR, so `/dev/xdmaN_user` never appears and the driver asserts `fd != -1`.
  Never power-cycle; the JTAG-loaded shell survives a warm reboot but not power loss.
- When moving to a new tree or OS, empty `FIRESIM_RUNS_DIR` first — `infrasetup` never deletes old slot files.
- `xvsec` never loads on its own (it declares no PCI IDs); the U250 flow does not use it.
- Rebuild the XDMA/XVSEC drivers whenever the kernel version changes.

## Archive

The previous workflow (Chipyard `1.11.0` / FireSim `1.18.0` on Ubuntu 20.04, with hand-applied FireSim patches) is kept at [Complete Workflow for Building and Simulating a New Module](Complete-Workflow-for-Building-and-Simulating-a-New-Module).
Paper-era data from that tree is backed up in `/u/fpga/chettige/chipyard-build/paper-artifacts-ubuntu20/`.
