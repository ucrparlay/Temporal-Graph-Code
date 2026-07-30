#!/bin/sh

echo "Mounting NVME SSD..."
sudo mount -t auto /dev/nvme2n1 /data/

echo "Mounting PMEM..."
sudo mount -t auto -o dax /dev/pmem0 /mnt/pmem0

echo "Swapping on..."
sudo swapon /swapfile
