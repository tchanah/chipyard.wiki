# Building Chipyard and Firesim

> **Living doc.** Fresh-clone setup on **Ubuntu 24.04.4 LTS**, tracking Chipyard `main` (FireSim `1.21.0`)
> instead of the pinned `1.11.0`/`1.18.0` combo in
> [Complete Workflow for Building and Simulating a New Module](Complete-Workflow-for-Building-and-Simulating-a-New-Module).

## Versions
- Chipyard `main` → FireSim `1.21.0`.
- Vivado `2021.1` (required for Alveo U250 builds) + Vivado Lab `2023.1` (JTAG/cable tooling).

## 1. Vivado on Ubuntu 24.04
Noble dropped `libtinfo5`/`libncurses5`, which Vivado needs:
```bash
sudo apt install libtinfo-dev libncurses-dev
sudo ln -s /lib/x86_64-linux-gnu/libtinfo.so.6 /lib/x86_64-linux-gnu/libtinfo.so.5
sudo ln -s /lib/x86_64-linux-gnu/libncurses.so.6 /lib/x86_64-linux-gnu/libncurses.so.5
```
Also re-run Vivado Lab's cable driver install (udev rules don't survive a fresh OS install):
```bash
cd /tools/Xilinx/Vivado_Lab/2023.1/data/xicom/cable_drivers/lin64/install_script/install_drivers/
sudo ./install_drivers && sudo usermod -a -G dialout $USER
```

## 2. Clone
```bash
git clone --recursive https://github.com/ucb-bar/chipyard ~/research/chipyard-new/chipyard
```
Fresh clone, not an in-place submodule bump — Chipyard's docs warn against that.

## 3. `build-setup.sh riscv-tools`
Wraps FireSim setup internally (step 6 = `scripts/firesim-setup.sh`) — no separate FireSim setup needed.
- Long (hours), run in `tmux`. Point build-output dirs (`FIRESIM_RUNS_DIR`, etc.) at `/scratch`, not
  home — hit "no space left on device" once; `conda clean --all -y` reclaims ~26G if it recurs.
- A disk-full mid-run can leave a **corrupted sbt boot jar** that silently isn't re-fetched (sbt doesn't
  checksum "already retrieved" files). Symptom: `missing scala.tools.nsc.Global`. Fix:
  `rm -rf sims/firesim/sim/.sbt/boot/scala-2.12.19` and retry.
- Resuming with `-s N` needs `source ./env.sh` first (sets `$RISCV`; steps 3/10 hard-fail without it).

## 4. FireSim local-FPGA host setup
Per [`docs.fires.im` § Local-FPGA-Initial-Setup](https://docs.fires.im/en/latest/Local-FPGA-Initial-Setup.html#initial-local-setup),
verified against the `1.21.0` tag itself. Stock Xilinx driver repo doesn't support 6.4+ kernels — use
`github.com/joonho3020/dma_ip_drivers`, branches `ubuntu-24-xdma` / `ubuntu-24-xvsec`. Rebuild whenever
the kernel *version* changes (not necessarily every reboot).

Two gotchas hit on kernel `7.0.0-28-generic`:
- **XDMA's Makefile uses the legacy `EXTRA_CFLAGS` var — this kernel's Kbuild ignores it entirely**,
  so the `-I` include path never reaches the compiler → `libxdma_api.h: No such file or directory`.
  Fix in `XDMA/linux-kernel/xdma/Makefile`:
  ```bash
  sed -i '/^EXTRA_CFLAGS/a ccflags-y += -I$(topdir)/include $(XVC_FLAGS)' Makefile
  ```
  (XVSEC's Makefile already uses `ccflags-y` — no patch needed there.)
- **XVSEC builds/installs but doesn't auto-load** (XDMA does, via PCI-ID auto-probe on `10ee:903f`).
  After `make install`: `sudo depmod -a && sudo modprobe xvsec`.

Also standard: `firesim` group, `openssh-server`, `/etc/security/limits.conf` hard file limit. None of
this survives a fresh OS reinstall (even if `/home`/`/tools` do) — kernel modules, `/etc/group`, limits,
udev rules are OS-partition state.

## 5. FireSim manager quirks (1.21.0)
- **`deploy/firesim` hardcodes `~/firesim.pem`**, but the docs create the key at `~/.ssh/firesim.pem`.
  Fix without duplicating the key: `ln -s ~/.ssh/firesim.pem ~/firesim.pem`.
- **`default_fpga_db` (`config_runtime.yaml`) must be *owned* by your user**, not just readable —
  `create_fpga_database` unconditionally overwrites it every `enumeratefpgas`/`infrasetup`. Fix ownership
  in place, don't relocate it even if a valid file already exists there: `sudo chown $USER:$USER <path>`.

See [Complete Workflow § FireSim Build Modifications for Functionality](Complete-Workflow-for-Building-and-Simulating-a-New-Module)
for the `1.11.0`/`1.18.0` source-patch history and re-evaluated status on `main`/`1.21.0`.

## Status
- [x] Vivado 2021.1 (libtinfo/libncurses fix) — confirmed, build reached real synthesis with no errors
- [x] `build-setup.sh riscv-tools` — completed clean
- [x] Verilator smoke test (`RocketConfig` + `rv64ui-p-simple`) — passed
- [x] Cable drivers, XDMA, XVSEC — all loaded (`lsmod` confirmed)
- [x] FireSim manager SSH layer — confirmed working
- [ ] Stock `FireSimRocketConfig` bitstream build (`alveo_u250_firesim_stock_rocket`) — **running**,
      into Vivado `synth_1`
- [ ] `firesim infrasetup && firesim runworkload` with `br-base-uniform.json` — pending build; the real
      test of whether the old `slot_to_bdf` hardcode is still needed
- [ ] Phase B: re-point `icenet` to `tchanah/icenet`, cherry-pick fork commits, port `tests/Makefile` →
      `tests/CMakeLists.txt`
