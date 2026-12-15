#!/bin/sh
# Arch Linux, Manjaro, EndeavourOS
set -e
sudo pacman -S --needed --noconfirm base-devel cmake ninja qt6-base qt6-multimedia sqlite zlib rsync unzip perl
"$(dirname "$0")/build.sh"
