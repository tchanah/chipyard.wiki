Guide for installing `Pytorch` from source is available at [CollectiveCommunication Wiki](https://github.iu.edu/OPEN/CollectiveCommunication/wiki/Magramal-GPU-Setup-and-Configuration#installing-pytorch-from-source). 

> [!IMPORTANT]
> Make sure to rebuild `Pytorch` after making changed. `export USE_CUDA=0` and then `python setup.py develop`

## Testing the System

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