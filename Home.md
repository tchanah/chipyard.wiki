Welcome to the chipyard wiki!

## Build Modifications for Functionality 

Add this modifications for firesim repo when it's done

Edit the `chipyard/sims/firesim/sim/src/main/makefrag/firesim/config.mk` as follows

```
# Directory where target-specific sources are located.
# TARGET_SRC_DIRS ?= $(chipyard_dir)/generators/ # TODO: Add this back in
TARGET_SRC_DIRS ?= $(chipyard_dir)/generators/firechip

# Project for the target.
# TARGET_SBT_PROJECT := {file:${chipyard_dir}}firechip # TODO: Add this back in
TARGET_SBT_PROJECT := firesim

# Directory where sources are located.
# TARGET_SOURCE_DIRS = $(chipyard_dir)/generators # TODO: Add this back in
TARGET_SOURCE_DIRS = $(chipyard_dir)/generators/firechip
```

Edit `chipyard/sims/firesim/deploy/runtools/run_farm_deploy_managers.py` line `821` to force FPGA Config due to a read error. 

```
def slot_to_bdf(self, slotno: int) -> str:
        # get fpga information from db
        self.instance_logger(f"""Determine BDF for {slotno}""")
        #collect = run(f'cat {self.JSON_DB}')
        collect = '[{"uid": "Xilinx/21320627M01EA", "device": "xcu250_0", "bdf": "17:00.0"}]' # TODO: remove this
        db = json.loads(collect)
        assert slotno < len(db), f"Less FPGAs available than slots ({slotno} >= {len(db)})"
        return db[slotno]['bdf']
```