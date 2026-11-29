#! /usr/bin/env bash

# this script runs just before nomacs and after
# all other AppImage bootstrap scripts

# prevent local libraries from preempting the AppImage versions
# this fixed a segfault on my system
export LD_LIBRARY_PATH=

# prevent searching local system for any Qt plugins, otherwise Qt
# may segfault or behave unexpectedly due to compiler settings or Qt version mismatch
export QT_PLUGIN_PATH="$this_dir/usr/plugins"
export QT_QPA_PLATFORM_PLUGIN_PATH=

# libheif hardcodes its plugins path, but provides this override
export LIBHEIF_PLUGIN_PATH="$this_dir/usr/lib/libheif/plugins"
