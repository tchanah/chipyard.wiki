Welcome to the Chipyard Wiki! 🎉

This page serves as a central hub for important information and quick guides related to Chipyard.

## Guides

- [Complete Workflow for Building and Simulating a New Module](https://github.com/tchanah/chipyard/wiki/Complete-Workflow-for-Building-and-Simulating-a-New-Module)
- [Packet Creation with Pytorch](https://github.com/tchanah/chipyard/wiki/Testing-with-Pytorch)
- [Design-Space Exploration — Verilator Sweeps](https://github.com/tchanah/chipyard/wiki/Design-Space-Exploration)
- [Testing Different TLRAM Sizes (Verilator)](https://github.com/tchanah/chipyard/wiki/Different_TLRAM-Sizes)

## 🛠️ FireSim Build Modifications for Functionality

The following modifications are **temporarily required** for the FireSim repository to ensure specific functionality. Please apply these changes as described below.

### 1. Makefile Configuration (`config.mk`)

**Edit** the file `chipyard/sims/firesim/sim/src/main/makefrag/firesim/config.mk` as follows:

```makefile
# Directory where target-specific sources are located.
# TARGET_SRC_DIRS ?= $(chipyard_dir)/generators/ # TODO: Add this back in
TARGET_SRC_DIRS ?= $(chipyard_dir)/generators/firechip

# Directory where sources are located.
# TARGET_SOURCE_DIRS = $(chipyard_dir)/generators # TODO: Add this back in
TARGET_SOURCE_DIRS = $(chipyard_dir)/generators/firechip
```
### 2. Override FPGA configuration (`run_farm_deploy_managers.py`)

Edit `chipyard/sims/firesim/deploy/runtools/run_farm_deploy_managers.py` line `821` to force FPGA Config due to a read error. 

```python
def slot_to_bdf(self, slotno: int) -> str:
        # get fpga information from db
        self.instance_logger(f"""Determine BDF for {slotno}""")
        #collect = run(f'cat {self.JSON_DB}')
        collect = '[{"uid": "Xilinx/21320627M01EA", "device": "xcu250_0", "bdf": "17:00.0"}]' # TODO: remove this
        db = json.loads(collect)
        assert slotno < len(db), f"Less FPGAs available than slots ({slotno} >= {len(db)})"
        return db[slotno]['bdf']
```
For 8 node system, the following config is hard-coded. 
```python
def slot_to_bdf(self, slotno: int) -> str:
        # get fpga information from db
        self.instance_logger(f"""Determine BDF for {slotno}""")
        # collect = run(f'cat {self.JSON_DB}')
        collect = '[{"uid": "Xilinx/213308367035A", "device": "xcu250_0", "bdf": "25:00.0"}, {"uid": "Xilinx/21330836700WA", "device": "xcu250_0_1", "bdf": "81:00.0"}, {"uid": "Xilinx/21330836904VA", "device": "xcu250_0_2", "bdf": "c1:00.0"}, {"uid": "Xilinx/21330836904EA", "device": "xcu250_0_3", "bdf": "61:00.0"}, {"uid": "Xilinx/21330836700MA", "device": "xcu250_0_4", "bdf": "01:00.0"}, {"uid": "Xilinx/21330836701DA", "device": "xcu250_0_5", "bdf": "a1:00.0"}, {"uid": "Xilinx/21330836904HA", "device": "xcu250_0_6", "bdf": "e1:00.0"}, {"uid": "Xilinx/213308367021A", "device": "xcu250_0_7", "bdf": "41:00.0"}]'
        db = json.loads(collect)
        assert slotno < len(db), f"Less FPGAs available than slots ({slotno} >= {len(db)})"
        return db[slotno]['bdf']
```