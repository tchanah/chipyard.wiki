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