Following document will run you through the full `Chipayard` build process as done on `UNO250` including the integrated `Firesim` Simulation workflow for a custom module that you constructed.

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
> After Cloning the Repo, make sure to follow the [FireSim Build Modifications for Functionality](https://github.com/tchanah/chipyard/wiki#%EF%B8%8F-firesim-build-modifications-for-functionality) directed on the homepage. 

04. Run the build as directed in the guide. (`./build-setup.sh riscv-tools`) Make sure to skip `initializing Conda environment` (flag `s 1`) if you're running multiple installations. 

05. For sanity, add the following to the end of your current `.bashrc`

```bash
source <location to chipyard repo>/chipyard/env.sh
source /tools/Xilinx/Vivado_Lab/2023.1/settings64.sh
source /tools/Xilinx/Vivado/2021.1/settings64.sh
```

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

```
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

    - In `config_runtime.yaml`, add the following configs.
        
        - Edit the `default_hw_config` in `target_config` to include the above made config.
        Make sure the replace the exisiting `default_hw_config`.
        ```yaml
        target_config:
            ...
            default_hw_config: alveo_u250_firesim_recursivedoubling
            ...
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

04. Build the bitstream for the simulation.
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

05. Update `config_hwdb.yaml` inside `chipyard/sims/firesim/deploy` with the following config fragment to integrate the newly generated bitstream to run the workload.
You can find the following config with the correct `bitstream_tar` location at the very end of the `buildbitsream` log, located at `chipyard/sims/firesim/deploy/logs`.
```yaml
# RecursiveDoubling configuration for Alveo U250
alveo_u250_firesim_recursivedoubling:
    bitstream_tar: file:///home/chettige/research/chipyard-build/chipyard/sims/firesim/deploy/results-build/2025-05-30--22-44-35-alveo_u250_firesim_recursivedoubling/cl_xilinx_alveo_u250-firesim-FireSim-FireSimRecursiveDoublingConfig-WithPrintfSynthesis_BaseXilinxAlveoU250Config/firesim.tar.gz
    deploy_quintuplet_override: null
    custom_runtime_config: null
```

06. Run the infrastrcutre setup and workload. 
If you have a already running simulation, make sure to terminate it as well.
```bash
firesim terminaterunfarm # to clear any old state
firesim infrasetup
firesim runworkload
```

07. Running the workload will show you a status screen with information which won't really show you the output. 
If you want to monitor the outputs, ssh into `localhost` and screen into the simulation.
```bash
ssh localhost
screen -r fsim0
```
Don't exit the screen (`CTRL+A` and type `:quit`) untill the simulation is done.
Else, quitting the screen would signal the system to end the simulation.
When the simulation is done, (You can wait for this without screening in) the log will be at `chipyard/sims/firesim/deploy/results-workload/2025-05-31--03-45-03-recursivedoubling-baremetal-recursivedoubling-test/recursivedoubling-baremetal0/uartlog`
