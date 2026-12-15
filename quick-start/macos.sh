#!/bin/sh
# macOS (Apple Silicon or Intel): needs Homebrew (brew.sh) and Xcode's command line tools
# (xcode-select --install).
set -e
brew install qt cmake ninja
QT_PREFIX="$(brew --prefix qt)" "$(dirname "$0")/build.sh"
