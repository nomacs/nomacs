#!/usr/bin/env bash
export PATH=/opt/local/bin:$PATH
set -e
sudo port -fp uninstall installed
sudo dscl . -delete /Users/macports
sudo dscl . -delete /Groups/macports
sudo rm -rf /opt/local
