#!/bin/sh
# Fedora
set -e
sudo dnf install -y gcc-c++ make cmake ninja-build qt6-qtbase-devel qt6-qtmultimedia-devel \
  sqlite-devel zlib-devel sqlite rsync unzip perl
"$(dirname "$0")/build.sh"
