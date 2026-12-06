#!/usr/bin/env bash
set -euo pipefail

# Run from the configured build directory for a stable release tag.
tag=${1:?Expected the stable release tag}
version=$(sed -n 's/^#define NOMACS_VERSION_STR "\([^"]*\)"$/\1/p' DkVersion.h)
if [[ -z $version || $tag != "$version" ]]; then
    echo "Stable release tag '$tag' does not match the build version '$version'." >&2
    exit 1
fi

arch=$(uname -m)
case "$arch" in
    x86_64 | aarch64) ;;
    *)
        echo "No stable AppImage release asset is defined for '$arch'." >&2
        exit 1
        ;;
esac

# The AppImage and its update file must keep these names when uploaded to GitHub Releases.
export LDAI_OUTPUT="nomacs-linux-$arch.AppImage"
export LDAI_UPDATE_INFORMATION="gh-releases-zsync|nomacs|nomacs|latest|$LDAI_OUTPUT.zsync"
cmake --build . --target appimage

if [[ ! -s $LDAI_OUTPUT ]] || ! LC_ALL=C grep -aFxq "URL: $LDAI_OUTPUT" "$LDAI_OUTPUT.zsync"; then
    echo "The stable AppImage and its matching .zsync file were not generated." >&2
    exit 1
fi
