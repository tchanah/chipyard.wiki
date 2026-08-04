Following document will run you through the full `Chipayard` build process as done on `UNO250` including the integrated `Firesim` Simulation workflow for a custom module that you constructed.

> [!NOTE]
> This page documents the original `1.11.0`/`1.18.0` setup on `UNO250` (1-FPGA machine). For the
> current Ubuntu 24.04.4 setup tracking Chipyard `main`/Firesim `1.21.0`, see
> [Building Chipyard and Firesim](Building-Chipyard-and-Firesim) — both pages stand on their own; this
> one stays as-is for reference alongside it.

## Building `Chipyard` and `Firesim`

We are using `Chiyard` Stable build `1.11.0` which incorporate `Firesim` build `1.18.0`. 

01. Follow [Initial Setup/Installation](https://docs.fires.im/en/1.18.0/Getting-Started-Guides/On-Premises-FPGA-Getting-Started/Initial-Setup/Xilinx-Alveo-U250.html) for `Firesim`.

02. In addition to `Vivado Lab 2023.1`, install `Vivado 2021.1` as well, as directed in the first step of the guide [here](https://docs.fires.im/en/1.18.0/Getting-Started-Guides/On-Premises-FPGA-Getting-Started/Building-a-FireSim-Bitstream/Xilinx-Alveo-U250.html#install-vivado-for-builds). 

    - As the Vivado setup download require authentication, you will have to download the installation files locally and then `scp` them into the remote system. (in our case `UNO250`) 
    Download [Vivado 2021.1 Linux Self Extracting Web Installer](https://www.xilinx.com/support/download/index.html/content/xilinx/en/downloadNav/vivado-design-tools/archive.html) and `scp` it to your remote system.

    ```bash
    scp ./Xilinx_Unified_2021.1_0610_2318_Lin64.bin uno250:/home/chettige/ 
    ```

    - Generate the installation Configuration File as directed [here](https://docs.amd.com/r/2021.1-English/ug973-vivado-release-notes-install-license/Generate-a-Configuration-File). 
    
    - Extract the installer as directed [here](https://docs.amd.com/r/2021.1-English/ug973-vivado-release-notes-install-license/Extract-Web-Installer-Batch-Mode-Client).

    - Then follow the next two steps to Acquire Auth Token and run the installer.  

03. Follow the `Chipyard` [Initial Repository Setup](https://chipyard.readthedocs.io/en/stable/Chipyard-Basics/Initial-Repo-Setup.html) guide until the `clone` operation. Instead of cloning the original repo, clone this repo and switch to `collective-v2025.4` branch. This repo would clone the custom `icenet` generator (`chipyard/generators/icenet`) as well and for that as well, checkout `collective-v2025.4` branch. 

    > [!IMPORTANT]
    > After Cloning the Repo, make sure to follow [FireSim Build Modifications for Functionality](#%EF%B8%8F-firesim-build-modifications-for-functionality) below. 

04. Run the build as directed in the guide. (`./build-setup.sh riscv-tools`) Make sure to skip `initializing Conda environment` (flag `s 1`) if you're running multiple installations. 

05. For sanity, add the following to the end of your current `.bashrc`

    ```bash
    source <location to chipyard repo>/chipyard/env.sh
    source /tools/Xilinx/Vivado_Lab/2023.1/settings64.sh
    source /tools/Xilinx/Vivado/2021.1/settings64.sh
    ```

## 🛠️ FireSim Build Modifications for Functionality

The following were **required on the `1.11.0`/`1.18.0` setup** (moved here from the wiki Home page).
Re-evaluated against `main`/`1.21.0` below each — don't reapply blindly on the newer setup.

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

> [!NOTE] **On `main`/`1.21.0`:** this file no longer exists — that per-target `config.mk` layout was
> restructured. `TARGET_SOURCE_DIRS` is now set directly in `sim/make/scala-build.mk` via
> `TARGET_SOURCE_DIRS ?= $(firesim_source_dirs)`. Nothing to reapply as-is; re-test once a custom
> target needs compiling (Phase B) in case an equivalent adjustment is needed there instead.

### 2. Override FPGA configuration (`run_farm_deploy_managers.py`)

Edit `chipyard/sims/firesim/deploy/runtools/run_farm_deploy_managers.py` line `821` to force FPGA Config due to a read error. This is the config for `UNO250` (1 FPGA):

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
For the separate 8-node machine, the following config is hard-coded instead:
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

> [!NOTE] **On `main`/`1.21.0`, on `UNO250`:** likely superseded, pending final confirmation.
> `slot_to_bdf(self, slotno, json_db)` now takes a real path sourced from `config_runtime.yaml`'s
> `default_fpga_db`, and a genuine `firesim enumeratefpgas` → `create_fpga_database` →
> `firesim-generate-fpga-db.py` mechanism writes it for real — no more broken/unpopulated `self.JSON_DB`
> read. An existing `/opt/firesim-db.json` on `UNO250` (dated 2025-05-14, pre-dating this guide) already
> contains exactly the 1-FPGA hardcoded values above — real, valid data, it just needed correct
> ownership (see [Building Chipyard and Firesim § 5](Building-Chipyard-and-Firesim)), not a code patch.
> Final confirmation pending a full `firesim infrasetup` run. The 8-node machine's config is unaffected
> by any of this `UNO250` work and should be re-evaluated separately on its own host.

## Creating Custom Modules and associated Configurations

> [!NOTE]  
> There is a comprehensive guide for creating custom packages and modules in [CollectiveCommunication wiki](https://github.iu.edu/OPEN/CollectiveCommunication/wiki/New-Package-in-Chipyard). But integrating them to a workflow with `icenet` proved to be very tricky. 
> Hence, this guide will show you how to create your modules inside the `icenet` package and how to integrate them to to be tested on `verilator` and `firesim`.

01. The module is defined at `icenet/src/main/scala/collective`. 
    As an example, the [RecursiveDoubling.scala](https://github.com/tchanah/icenet/blob/collective-v2025.4/src/main/scala/collective/RecursiveDoubling.scala) which perform the reductions for a 8 node system is defined here. 

02. Harness to define the connection between the module and the `icenet` is defined at `chipyard/generators/chipyard/src/main/scala/harness/HarnessBinders.scala`.
    As an example [`WithRecursiveDoublingHarness`](https://github.com/tchanah/chipyard/blob/381153f5d6851b9d940fe492a34411c5ada95444/generators/chipyard/src/main/scala/harness/HarnessBinders.scala#L341)

03. Harness connector is defined at `icenet/src/main/scala/NIC.scala`. 
    As an example [`RecursiveDoublingConnector`](https://github.com/tchanah/icenet/blob/7c14b69b647f0e06aa03150f82f22092e26771f5/src/main/scala/NIC.scala#L719)

04. Workload for the simulation are defined at `chipyard/tests/collective/`.
    As an example [`recursivedoubling.c`](https://github.com/tchanah/chipyard/blob/collective-v2025.4/tests/collective/recursivedoubling.c)
    After defining the workload, make sure to update the `Make` file located at `chipyard/tests/Makefile` and compile the workload to create the `.riscv` binary.
    As an example, add [`collective/recursivedoubling`](https://github.com/tchanah/chipyard/blob/381153f5d6851b9d940fe492a34411c5ada95444/tests/Makefile#L33) to the `PROGRAMS`.

## Simulating on `Verilator`

01. Configuration to simulate the system on `Verilator` is defined at `chipyard/generators/chipyard/src/main/scala/config/BoomConfigs.scala`.
    As an example [`RecursiveDoublingConfig`](https://github.com/tchanah/chipyard/blob/381153f5d6851b9d940fe492a34411c5ada95444/generators/chipyard/src/main/scala/config/BoomConfigs.scala#L72)

02. Run the build and the simulation inside the `chipyard/sims/verilator` folder. 
    As an example, following is the way to run the simulation for the above created `RecursiveDoubling` module. 
    The logs are saved under `logs/log_x`. 

    ```bash
    make CONFIG=RecursiveDoublingConfig BINARY=<location to chipyard repo>/chipyard/tests/collective/recursivedoubling.riscv run-binary >> logs/log_x
    ```

## Simulating on `Firesim`

01. Configuration to simulate the system on `Firesim` is defined at `chipyard/generators/firechip/src/main/scala/TargetConfigs.scala`.
    As an example [`FireSimRecursiveDoublingConfig`](https://github.com/tchanah/chipyard/blob/2abe33ea62da72f3b541065a6b09e286d2d3dd28/generators/firechip/src/main/scala/TargetConfigs.scala#L364)

    > [!NOTE]  
    > - Even though the environment set by your current `.bashrc` should have everything in order, there would be a high chance you have to source `sourceme-manager.sh` inside `chipyard/sims/firesim`
    > This further make sure the `ssh-agent` used for running workload is up and running. 
    > - There is a high chance you won't see the `config_*.yaml` files inside `chipyard/sims/firesim/deploy` folder. 
    > If that's the case, run ` firesim managerinit --platform xilinx_alveo_u250` as directed in the [`firesim` docs](https://docs.fires.im/en/1.18.0/Getting-Started-Guides/On-Premises-FPGA-Getting-Started/Repo-Setup/Xilinx-Alveo-U250.html#initializing-firesim-config-files).
    > Follow the rest of that doc as well to make sure the structure of the config files are in order. 
    > There's few more config edits defined in this [firesim docs](https://docs.fires.im/en/1.18.0/Getting-Started-Guides/On-Premises-FPGA-Getting-Started/Running-Simulations/Running-Single-Node-Simulation-Xilinx-Alveo-U250.html) page as well. 
    > All these edits will setup the correct structure of the configs.
    > We will be making more changes defined below to make sure the configs are compatible with the workloads and the custom modules.

02. Install the workload through `firemarshal`

    - Change into the `firemarshal` directory.
    ```bash
    cd chipyard/software/firemarshal
    ```
    
    - Create a `workloads` folder and define your workload. 
    In our case `chipyard/software/firemarshal/workloads/recursivedoubling-baremetal.json`.
    You can follow the following structure.
    Only change the location of the binary, depending on your workload.
    ```json
    {
        "name": "recursivedoubling-baremetal",
        "base": "bare-base.json",
        "bin": "../../../../tests/collective/recursivedoubling.riscv"
    }
    ```

    - Build and install the workload. 
    ```bash
    ./marshal -v build workloads/recursivedoubling-baremetal.json
    ./marshal -v install workloads/recursivedoubling-baremetal.json
    ```

    - This should create a config at `chipyard/sims/firesim/deploy/workloads/recursivedoubling-baremetal.json`.
    It should be something similar to following.
    ```json
    {
        "benchmark_name": "recursivedoubling-baremetal",
        "common_simulation_outputs": [
            "uartlog"
        ],
        "common_bootbinary": "../../../../../tests/collective/recursivedoubling.riscv",
        "common_rootfs": "../../../../../software/firemarshal/boards/default/installers/firesim/dummy.rootfs"
    }
    ```

    We skip the installation for 8 node setup but update the above file with the 8 binaries needed for testing. 
    Make sure to create a empty folder at `chipyard/sims/firesim/deploy/workloads/recursivedoublingforchunks-baremetal` for runtime requirements.
    In this case, the file is `chipyard/sims/firesim/deploy/workloads/recursivedoublingforchunks-baremetal.json` and the file contains:

    ```json
    {
        "benchmark_name": "recursivedoublingforchunks-baremetal",
        "common_simulation_outputs": [
            "uartlog",
            "synthesized-prints.out0"
        ],
        "common_rootfs": "../../../../../software/firemarshal/boards/default/installers/firesim/dummy.rootfs",
        "workloads": [
            {
                "name": "node0",
                "bootbinary": "../../../../../tests/collective/recursivedoublingforchunks-node0.riscv"
            },
            {
                "name": "node1",
                "bootbinary": "../../../../../tests/collective/recursivedoublingforchunks-node1.riscv"
            },
            {
                "name": "node2",
                "bootbinary": "../../../../../tests/collective/recursivedoublingforchunks-node2.riscv"
            },
            {
                "name": "node3",
                "bootbinary": "../../../../../tests/collective/recursivedoublingforchunks-node3.riscv"
            },
            {
                "name": "node4",
                "bootbinary": "../../../../../tests/collective/recursivedoublingforchunks-node4.riscv"
            },
            {
                "name": "node5",
                "bootbinary": "../../../../../tests/collective/recursivedoublingforchunks-node5.riscv"
            },
            {
                "name": "node6",
                "bootbinary": "../../../../../tests/collective/recursivedoublingforchunks-node6.riscv"
            },
            {
                "name": "node7",
                "bootbinary": "../../../../../tests/collective/recursivedoublingforchunks-node7.riscv"
            }
        ]
    }
    ```

    For PyTorch workload, create a empty folder at `chipyard/sims/firesim/deploy/workloads/pytorch_gloo` and create the file `chipyard/sims/firesim/deploy/workloads/pytorch_gloo.json` with the following content:

    ```json
    {
        "benchmark_name": "pytorch_gloo",
        "common_simulation_outputs": [
            "uartlog",
            "synthesized-prints.out0"
        ],
        "common_rootfs": "../../../../../software/firemarshal/boards/default/installers/firesim/dummy.rootfs",
        "workloads": [
            {
                "name": "node0",
                "bootbinary": "../../../../../tests/collective/pytorch_listener-node0.riscv"
            },
            {
                "name": "node1",
                "bootbinary": "../../../../../tests/collective/pytorch_listener-node1.riscv"
            },
            {
                "name": "node2",
                "bootbinary": "../../../../../tests/collective/pytorch_listener-node2.riscv"
            },
            {
                "name": "node3",
                "bootbinary": "../../../../../tests/collective/pytorch_listener-node3.riscv"
            },
            {
                "name": "node4",
                "bootbinary": "../../../../../tests/collective/pytorch_listener-node4.riscv"
            },
            {
                "name": "node5",
                "bootbinary": "../../../../../tests/collective/pytorch_listener-node5.riscv"
            },
            {
                "name": "node6",
                "bootbinary": "../../../../../tests/collective/pytorch_listener-node6.riscv"
            },
            {
                "name": "node7",
                "bootbinary": "../../../../../tests/collective/pytorch_listener-node7.riscv"
            }
        ]
    }
    ```

03. Edit the configs inside `chipyard/sims/firesim/deploy` to run the workloads. 

    - Add your config in `TargetConfig` to `config_build_recipes.yaml`.
        You can follow the following structure. 
        ```yaml
        # RecursiveDoubling configuration for Alveo U250
        alveo_u250_firesim_recursivedoubling:
            PLATFORM: xilinx_alveo_u250
            TARGET_PROJECT: firesim
            DESIGN: FireSim
            TARGET_CONFIG: FireSimRecursiveDoublingConfig
            PLATFORM_CONFIG: WithPrintfSynthesis_BaseXilinxAlveoU250Config
            deploy_quintuplet: null
            platform_config_args:
                fpga_frequency: 60
                build_strategy: TIMING
            post_build_hook: null
            metasim_customruntimeconfig: null
            bit_builder_recipe: bit-builder-recipes/xilinx_alveo_u250.yaml
        ```

        The config I'm using for the 8 node sim is follows. 

        ```yaml
        # RecursiveDoublingforChunks configuration for Alveo U250
        alveo_u250_firesim_recursivedoublingforchunks:
            PLATFORM: xilinx_alveo_u250
            TARGET_PROJECT: firesim
            DESIGN: FireSim
            TARGET_CONFIG: FireSimRecursiveDoublingWithDMARocketConfig
            PLATFORM_CONFIG: WithPrintfSynthesis_BaseXilinxAlveoU250Config
            deploy_quintuplet: null
            platform_config_args:
                fpga_frequency: 60
                build_strategy: TIMING
            post_build_hook: null
            metasim_customruntimeconfig: null
            bit_builder_recipe: bit-builder-recipes/xilinx_alveo_u250.yaml
        ```

        When build doesn't mean timing, had to switch `fpga_frequency` to `55` and `build_strategy` to `EXPLORE`.
        Play with this depending on the design.

    - In `config_build.yaml`, add the following configs.
        - Edit the `default_build_dir` in `build_farm` with the relevant directory. 
            I'm sticking with the same directory as `FIRESIM_RUNS_DIR`
            ```yaml
            build_farm:
                base_recipe: build-farm-recipes/externally_provisioned.yaml
                recipe_arg_overrides:
                    # REQUIRED: (replace this) default location of build directory on build host.
                    default_build_dir: /home/fpga/chettige/chipyard-build/FIRESIM_RUNS_DIR
            ```
        
        - Add the above config made in `config_build_recipes.yaml` to `builds_to_run`.
            Make sure to comment out any other configs inside `builds_to_run`.
            ```yaml
            builds_to_run:
                - alveo_u250_firesim_recursivedoubling
            ```

            For 8 node sim, use `- alveo_u250_firesim_recursivedoublingforchunks` instead. 

    - In `config_runtime.yaml`, add the following configs.

        - Edit `default_simulation_dir` in `run_farm` to direct to the same directory as `FIRESIM_RUNS_DIR`.
            ```yaml
            run_farm:
                ...
                default_simulation_dir: /home/fpga/chettige/chipyard-build/FIRESIM_RUNS_DIR
                ...
            ```

            Keep default one fpga setting for single FPGA setup. 
            But for 8 node setup, use the following `run_farm_hosts_to_use` config.
            ```yaml
            run_farm:
                ...
                run_farm_hosts_to_use:
                    - localhost: eight_fpgas_spec
                ...
            ```
        
        - Edit the `default_hw_config` in `target_config` to include the above made config.
            Make sure the replace the exisiting `default_hw_config`.
            ```yaml
            target_config:
                ...
                default_hw_config: alveo_u250_firesim_recursivedoubling
                ...
            ```

            We change it as follows for 8 node setup.
            ```yaml
            target_config:
                # 8-node topology for recursive doubling test
                # Use example_8config which includes switches for inter-node communication
                topology: example_8config
                no_net_num_nodes: 8
                link_latency: 6405
                switching_latency: 10
                net_bandwidth: 200
                profile_interval: -1

                # This references a section from config_hwdb.yaml for fpga-accelerated simulation
                # or from config_build_recipes.yaml for metasimulation
                # In homogeneous configurations, use this to set the hardware config deployed
                # for all simulators
                default_hw_config: alveo_u250_firesim_recursivedoublingforchunks

                # Advanced: Specify any extra plusargs you would like to provide when
                # booting the simulator (in both FPGA-sim and metasim modes). This is
                # a string, with the contents formatted as if you were passing the plusargs
                # at command line, e.g. "+a=1 +b=2"
                # 
                # For 8-node test: Each node needs +node_rank=X where X is 0-7.
                # FireSim automatically passes +macaddr0, +macaddr1, etc. per node.
                # The MAC addresses follow pattern 00:12:6D:00:00:XX where XX is the node index.
                # However, the Chisel module uses PlusArg("node_rank") which is a single value.
                # 
                # Solution: Modify runtime_config.py to add per-node +node_rank PlusArgs
                # (similar to how +macaddr is handled), OR modify Chisel to derive rank from MAC.
                # 
                # For now, we'll rely on MAC-based rank derivation (if implemented) or
                # manually add +node_rank PlusArgs via a custom mapper/runtime config modification.
                # 
                # +print-file enables synthesized printf output to file (otherwise goes to stderr)
                plusarg_passthrough: "+print-file=synthesized-prints.out"
            ```

        - Edit the `workload` to match our workload.
            We are running a baremetal workload. 
            ```yaml
            workload:
                workload_name: recursivedoubling-baremetal.json
                terminate_on_completion: yes
                suffix_tag: recursivedoubling-test
                workload_type: baremetal
                workload_args: []
                skip_rootfs: true
            ```

            Use `recursivedoublingforchunks-baremetal.json` for the 8 node system `workload_name`.

            Following is the workload for the PyTorch test.
            ```yaml
            workload:
                workload_name: pytorch_gloo.json
                terminate_on_completion: no
                suffix_tag: pytorch-gloo-test
                workload_type: baremetal
                workload_args: []
                skip_rootfs: true
            ```

04. Make following other changes as well.

    - Update `chipyard/sims/firesim/sim/make/goldengate.mk` to remove dedup.

        ```makefile
        $(simulator_verilog).intermediate: $(FIRRTL_FILE) $(ANNO_FILE) $(FIRESIM_MAIN_CP)
            $(call run_jar_scala_main,$(FIRESIM_MAIN_CP),midas.stage.GoldenGateMain,\
                -i $(FIRRTL_FILE) \
                -td $(GENERATED_DIR) \
                -faf $(ANNO_FILE) \
                -ggcp $(PLATFORM_CONFIG_PACKAGE) \
                -ggcs $(PLATFORM_CONFIG) \
                --output-filename-base $(BASE_FILE_NAME)) 
        #	    --no-dedup)
        ``` 
        Commenting out `--no-dedup` will allow FIRRTL to detect they're identical modules and generates only one module definition and instantiat it relevant number of times.
        This might lead to complicated issues. 
        Right now, (12/31/2025) our system builds with dedup.
        Add this back in if the build fails.

    - Update `get_mac2port` defintion in `chipyard/sims/firesim/deploy/runtools/switch_model_config.py` as follows.

        ```python
        # produce mac2port array portion of config
        def get_mac2port(self) -> str:
            """ This takes a python array that represents the mac to port mapping,
            and converts it to a C++ array """

            mac2port_pythonarray = self.fsimswitchnode.switch_table
            assert mac2port_pythonarray is not None

            # Fix for Recursive Doubling Accelerator MACs
            # The switch simulator crashes if the MAC address is out of bounds of the array,
            # or if it maps to a port that doesn't exist.
            # We increase the size to cover the typical 16-bit MAC LSB range.
            MAC_ARRAY_SIZE = 65536
            broadcast_val = 0xFFFF # BROADCAST_ADJUSTED
            
            # Initialize with broadcast (safe)
            full_mapping = [broadcast_val] * MAC_ARRAY_SIZE
            
            # Copy existing mapping (Node/Tester MACs)
            # Note: switch_table indices correspond to MAC addresses
            for mac, port in enumerate(mac2port_pythonarray):
                full_mapping[mac] = port

            # Add explicit mapping for Accelerator MACs (Offset 0x22)
            # Assuming 8 nodes, map 0x22+i -> Port i
            # This allows traffic destined to Accel MAC to reach the correct node.
            ACCEL_MAC_OFFSET = 0x22
            for i in range(8):
                full_mapping[ACCEL_MAC_OFFSET + i] = i

            # Add explicit mapping for Tester MACs (Offset 0x02)
            # Required for return traffic (accelerator -> CPU)
            TESTER_MAC_OFFSET = 0x02
            for i in range(8):
                full_mapping[TESTER_MAC_OFFSET + i] = i  # 0x02→Port0, 0x03→Port1, etc.
            
            # Add explicit mapping for PyTorch Host MACs (Offset 0x12)
            # Required for PyTorch UDP offload traffic
            PYTORCH_MAC_OFFSET = 0x12
            for i in range(8):
                full_mapping[PYTORCH_MAC_OFFSET + i] = i  # 0x12→Port0, 0x13→Port1, etc.

            commaseparated = ""
            for elem in full_mapping:
                commaseparated += str(elem) + ", "

            #remove extraneous ", "
            commaseparated = commaseparated[:-2]
            commaseparated = "{" + commaseparated + "};"

            retstr = """
        #ifdef MACPORTSCONFIG
        uint16_t mac2port[{}]  {}
        #endif
        """.format(MAC_ARRAY_SIZE, commaseparated)
            return retstr
        ```

        This inserts the routes for our accelerator as we have MACs for the accelerator and different MACs for the tester.
    
    - For sanity, update `chipyard/sims/firesim/deploy/runtools/runtime_config.py` to make sure the build logs are time-stamped in local time.
        
        On line 8, import `localtime`, instead of `gmtime`.
        ```python
        from time import strftime, localtime
        ```

        Around line 800, use `localtime` instead of `gmtime`.
        ```python
        def __init__(self, args: argparse.Namespace) -> None:
            """ This reads runtime configuration files, massages them into formats that
            the rest of the manager expects, and keeps track of other info. """
            self.launch_time = strftime("%Y-%m-%d--%H-%M-%S", localtime())
            ...
        ```

        Similarly, update `chipyard/sims/firesim/deploy/firesim` as well. 
        Do a similar update to import statements.
        Then update line 489 to use `localtime` instead of `gmtime`.
        ```python
        # logging setup
        def logfilename() -> str:
            """ Construct a unique log file name from: date + 16 char random. """
            timeline = strftime("%Y-%m-%d--%H-%M-%S", localtime())
            ...
        ```

        - Update `chipyard/sims/firesim/target-design/switch/switch.cc` with the content of the file [`switch.cc`](https://github.com/tchanah/chipyard/wiki/switch.cc) and also add the file [`udpport.h`](https://github.com/tchanah/chipyard/wiki/udpport.h) to the same folder. 



05. Build the bitstream for the simulation.
    If you're making a simulation incoprating `icenet` as we direct here, this will take somehwere around 4 hours to complete.
    Grab a coffee, a book, or simply watch one of the Lord of the Rings Extended Edition films while the synthesis is going on. 
    But before you begin, make sure to delete the generated sources because there a chance the changes to harness and connector 
    are not determined to be synthesized. 
    ```bash
    rm -rf chipyard/sims/firesim/sim/generated-src/*
    ```

    ```bash
    firesim buildbitstream
    ```

    > [!WARNING]  
    > Config inside `TargetConfig` is vital when building the bitstream. 
    > There can be working configs which don't include all the modules and workflows which will build sucessfully but don't work at all. (Trust me, I made 3 or 4 - 4 hour builds like that)
    > This is where the print statements inside the Harness and Other configs comes in handy.
    > In our case, `[Chipyard Harness Binder]` prints and the `[PacketModifierConnector]` prints need to appear in the build log if the harness is properly integrated.
    > Make sure to check the log while it's running to ensure above integrations are happening properly. (In my case, above prints appear in around `line 400` of the log. For a build log with 11400+ lines, that's a huge time saver.)

    > [!WARNING]  
    > The build and the following commands takes up a lot of time and there's a high chance the remote connection will be disconnected before completeion.
    > Use `tmux` to allow the comands to run in the system even when the `ssh` is diconnected. 
    > ```
    > tmux ls     // List active sessions
    > tmux attach -t firesim_build     // Attach th the exisitng session
    > tmux new -s firesim_build     // Ceate a new session
    > tmux kill-session -t firesim_build     // Kill the session
    >```
    > To kill the session while inside, press `ctrl+b` + `Enter`
    > To detach from the current session while inside it, so that it can left to run, press `ctrl+b` + `d`

    > [!IMPORTANT]
    > If you're facing stackoverflow errors when running above command, there's a high chance the debug prints are the culprit. 
    > Make sure to turn off debugging in `TargetConfig` and you will most probably be set.

    > [!IMPORTANT]
    > If the system power cycles, there's  a high chance Xilinx XDMA and XVSEC drivers are unmounted. Follow guide [here](https://docs.fires.im/en/1.18.0/Getting-Started-Guides/On-Premises-FPGA-Getting-Started/Initial-Setup/Xilinx-Alveo-U250.html#install-the-xilinx-xdma-and-xvsec-drivers)

06. Update `config_hwdb.yaml` inside `chipyard/sims/firesim/deploy` with the following config fragment to integrate the newly generated bitstream to run the workload.
    You can find the following config with the correct `bitstream_tar` location at the very end of the `buildbitsream` log, located at `chipyard/sims/firesim/deploy/logs`.
    ```yaml
    # RecursiveDoubling configuration for Alveo U250
    alveo_u250_firesim_recursivedoubling:
        bitstream_tar: file:///home/chettige/research/chipyard-build/chipyard/sims/firesim/deploy/results-build/2025-05-30--22-44-35-alveo_u250_firesim_recursivedoubling/cl_xilinx_alveo_u250-firesim-FireSim-FireSimRecursiveDoublingConfig-WithPrintfSynthesis_BaseXilinxAlveoU250Config/firesim.tar.gz
        deploy_quintuplet_override: null
        custom_runtime_config: null
    ```

07. Run the infrastrcutre setup and workload. 
    If you have a already running simulation, make sure to terminate it as well.
    ```bash
    firesim terminaterunfarm && sudo pkill -f switch0 && sudo pkill -f FireSim-xilinx_alveo_u250
    firesim infrasetup && firesim runworkload
    ```

    > [!WARNING]  
    > If you're running an old bitstream, for some weird reason, drivers are not mounted from the `results-build` directory. 
    > They use the latest drivers from `chipyard/sims/firesim/sim/output/xilinx_alveo_u250/xilinx_alveo_u250-firesim-FireSim-FireSimRecursiveDoublingWithDMARocketConfig-WithPrintfSynthesis_BaseXilinxAlveoU250Config/FireSim-xilinx_alveo_u250` (Note the subfolder name will be different depeding on the config used)
    > So before you run, make sure to copy the drivers from the `results-build` directory to the `output` directory.

08. Running the workload will show you a status screen with information which won't really show you the output. 
    If you want to monitor the outputs, ssh into `localhost` and screen into the simulation.
    ```bash
    ssh localhost
    screen -r fsim0
    ```
    Don't exit the screen (`CTRL+A` and type `:quit`) untill the simulation is done.
    Else, quitting the screen would signal the system to end the simulation.
    When the simulation is done, (You can wait for this without screening in) the log will be at `chipyard/sims/firesim/deploy/results-workload/2025-05-31--03-45-03-recursivedoubling-baremetal-recursivedoubling-test/recursivedoubling-baremetal0/uartlog`

    Easier way to monitor the outputs is heading to `/u/fpga/chettige/chipyard-build/FIRESIM_RUNS_DIR/`.
    There, each node will have a seperate directory and `sim_slot_0/uartlog` is log for node 0 and `synthesized-prints.out0` is the synthesized print from the accelerator.