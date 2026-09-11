# Building Chipyard and Firesim

Recreation steps for getting Chipyard `main` (FireSim `1.21.0`) working on **Ubuntu 24.04.4 LTS**, Alveo
U250. Confirmed working end-to-end: Vivado build → drivers → FireSim manager → real RISC-V Linux boot on
the physical FPGA. Stock `FireSimRocketConfig` only — the collective accelerator workflow on top of this
setup is [Complete Workflow for the Collective Accelerator](Complete-Workflow-for-the-Collective-Accelerator).

## 1. Vivado on Ubuntu 24.04
```bash
sudo apt install libtinfo-dev libncurses-dev
sudo ln -s /lib/x86_64-linux-gnu/libtinfo.so.6 /lib/x86_64-linux-gnu/libtinfo.so.5
sudo ln -s /lib/x86_64-linux-gnu/libncurses.so.6 /lib/x86_64-linux-gnu/libncurses.so.5
```
Vivado Lab cable drivers:
```bash
cd /tools/Xilinx/Vivado_Lab/2023.1/data/xicom/cable_drivers/lin64/install_script/install_drivers/
sudo ./install_drivers && sudo usermod -a -G dialout $USER   # relogin/reboot to take effect
```

## 2. Clone + build
```bash
git clone --recursive https://github.com/ucb-bar/chipyard ~/research/chipyard-new/chipyard
cd ~/research/chipyard-new/chipyard
./build-setup.sh riscv-tools   # tmux, hours
```
- Point `FIRESIM_RUNS_DIR`/build dirs at `/scratch`, not home.
- If it dies mid-run leaving a corrupted sbt boot jar (`missing scala.tools.nsc.Global`):
  `rm -rf sims/firesim/sim/.sbt/boot/scala-2.12.19`, then resume with `-s 1 -s 2 ...` for the steps
  already done (needs `source ./env.sh` first in that shell).

## 3. XDMA / XVSEC drivers
Per [`docs.fires.im` § Local-FPGA-Initial-Setup](https://docs.fires.im/en/latest/Local-FPGA-Initial-Setup.html#initial-local-setup).
Stock Xilinx repo doesn't support 6.4+ kernels — use the `joonho3020` fork:
```bash
git clone https://github.com/joonho3020/dma_ip_drivers ~/dma_ip_drivers_24 && cd ~/dma_ip_drivers_24
git checkout ubuntu-24-xdma && cd XDMA/linux-kernel/xdma
sed -i '/^EXTRA_CFLAGS/a ccflags-y += -I$(topdir)/include $(XVC_FLAGS)' Makefile   # kernel 7.0.0 ignores EXTRA_CFLAGS
sudo make install

git clone https://github.com/joonho3020/dma_ip_drivers ~/dma_ip_drivers_xvsec_24 && cd ~/dma_ip_drivers_xvsec_24
git checkout ubuntu-24-xvsec && cd XVSEC/linux-kernel/
make clean all && sudo make install
sudo depmod -a && sudo modprobe xvsec   # doesn't auto-load like XDMA does
```
Rebuild both whenever the kernel *version* changes (not necessarily every reboot).

## 4. FireSim host setup
```bash
sudo cp sims/firesim/deploy/sudo-scripts/* /usr/local/bin
sudo cp sims/firesim/platforms/xilinx_alveo_u250/scripts/* /usr/local/bin
ln -s ~/.ssh/firesim.pem ~/firesim.pem        # deploy/firesim hardcodes this path
sudo chown $USER:$USER /opt/firesim-db.json   # must be owned by you, not just readable
```
Skip `addgroup firesim` + sudoers if you already have passwordless `sudo` — the scripts run via `sudo`
regardless of group membership.

## 5. Config files (`sims/firesim/deploy/`)
- **`config_build.yaml`**: `build_farm.base_recipe: externally_provisioned.yaml`, `default_build_dir:
  /scratch/FIRESIM_RUNS_DIR`, `builds_to_run: [alveo_u250_firesim_stock_rocket]`.
- **`config_build_recipes.yaml`**: add
  ```yaml
  alveo_u250_firesim_stock_rocket:
      PLATFORM: xilinx_alveo_u250
      TARGET_PROJECT: firesim
      DESIGN: FireSim
      TARGET_CONFIG: FireSimRocketConfig
      PLATFORM_CONFIG: WithPrintfSynthesis_BaseXilinxAlveoU250Config
      deploy_quintuplet: null
      platform_config_args: {fpga_frequency: 60, build_strategy: TIMING}
      post_build_hook: null
      metasim_customruntimeconfig: null
      bit_builder_recipe: bit-builder-recipes/xilinx_alveo_u250.yaml
  ```
- **`config_runtime.yaml`**: `run_farm.base_recipe: externally_provisioned.yaml`, `default_platform:
  XilinxAlveoU250InstanceDeployManager`, `default_simulation_dir: /scratch/FIRESIM_RUNS_DIR`,
  `default_fpga_db: /opt/firesim-db.json`, `run_farm_hosts_to_use: [localhost: one_fpgas_spec]`,
  `target_config.default_hw_config: alveo_u250_firesim_stock_rocket`, `workload.workload_name:
  br-base-uniform.json`.
- **`config_hwdb.yaml`**: add the `bitstream_tar` entry printed at the end of the build (step 6).

## 6. Build, deploy, run
```bash
tmux new -s firesim_build
firesim buildbitstream   # hours; prints the config_hwdb.yaml entry to add when done
firesim infrasetup
firesim runworkload
```
Watch it boot: `tail -f /scratch/FIRESIM_RUNS_DIR/sim_slot_0/uartlog` → ends at `buildroot login:`.

To stop: `terminaterunfarm` is a no-op for on-prem (`externally_provisioned`) setups by design — use
```bash
sudo pkill -f switch0; sudo pkill -f FireSim-xilinx_alveo_u250
```

See the archived [Complete Workflow § FireSim Build Modifications for Functionality](Complete-Workflow-for-Building-and-Simulating-a-New-Module)
for the `1.11.0`/`1.18.0` patch history — none of those patches were needed here.
