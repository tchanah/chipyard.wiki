Guide for installing `Pytorch` from source is available at [CollectiveCommunication Wiki](https://github.iu.edu/OPEN/CollectiveCommunication/wiki/Magramal-GPU-Setup-and-Configuration#installing-pytorch-from-source). 

> [!IMPORTANT]
> Make sure to rebuild `Pytorch` after making changed. `export USE_CUDA=0`, `export USE_MPI=1` and then `python setup.py develop`

## New Testing the System

Terminal 1 which runs the tester:

```
./run_allreduce_debug.sh logs/log_26_01_14_g
```

In this script, make the following changes accordingly.

* `UDP_MOD_DRY_RUN` - Used to make sure return packets are not expexcted. Useful for debugging the changes without hardware involvement.
* `NUM_CHUNKS` - Current hardware max out at 1024 chunks. 
* `UDP_MOD_LOG_PACKETS` - Logs packets and other debug prints. 

Terminal 2 if capturing the packets:

```
sudo tshark -i lo -f "udp port 5684" -w /tmp/udpmod.pcap
sudo chown "chettige:students" /tmp/udpmod.pcap
sudo mv /tmp/udpmod.pcap /u/fpga/chettige/pytorch/third_party/gloo/tests/pcaps/udpmod_26_01_14_g.pcap
```

## Old Testing the System

Currently we are only testing the packet creation.

01. One one terminal, run the following to send all the packets. 

```
cd pytorch/third_party/gloo/tests
USE_FBGEMM=0 FPGA_HOST=127.0.0.1 UDP_MOD_DRY_RUN=1 LOG_SEND_RECV=1 torchrun --nproc_per_node=8 test_script.py
```
On another terminal run `tshark` to capture them

```
sudo tshark -i lo -f "udp port 5683" -w /tmp/udpmod.pcap
sudo chown "chettige:students" /tmp/udpmod.pcap
sudo mv /tmp/udpmod.pcap /u/fpga/chettige/pytorch/third_party/gloo/tests/pcaps
```