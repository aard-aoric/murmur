#!/bin/sh
# Debian, Ubuntu and their relatives
set -e
sudo apt-get update
sudo apt-get install -y build-essential cmake ninja-build qt6-base-dev qt6-multimedia-dev \
  libsqlite3-dev zlib1g-dev sqlite3 rsync unzip perl
"$(dirname "$0")/build.sh"
