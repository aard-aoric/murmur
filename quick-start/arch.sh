#!/bin/sh
# Arch Linux, Manjaro, EndeavourOS
set -e
# qt6-multimedia-gstreamer: Murmur plays sounds through GStreamer when it is there (0.21.3; see CHANGELOG)
sudo pacman -S --needed --noconfirm base-devel cmake ninja qt6-base qt6-multimedia qt6-multimedia-gstreamer sqlite zlib rsync unzip perl
"$(dirname "$0")/build.sh"
