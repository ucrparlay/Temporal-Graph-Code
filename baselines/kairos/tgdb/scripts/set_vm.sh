#!/bin/sh

echo "Current VM overcommit settings:"
sudo sysctl -a | grep overcommit

echo ""
echo "Enabling VM overcommit..."
sudo sysctl -w vm.overcommit_memory=2
sudo sysctl -w vm.overcommit_ratio=400
echo "Done."

echo ""
echo "New VM overcommit settings:"
sudo sysctl -a | grep overcommit
