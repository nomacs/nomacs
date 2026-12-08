# Versioning nomacs
For nomacs, we use old-school software versioning with ``MAJOR.MINOR.BUILD`` (i.e. 3.14.1449). We have elaborated our versioning system such that installer scripts, cmake and nomacs automatically have the same version.

## Updating the Version

To change version that will appear in builds:
- In `ImageLounge/CMakeLists.txt` change `NOMACS_VERSION_*`.
- Change `scripts/utils/version.cache` to match.

Everything else should update automatically when re-running cmake.

## Stable AppImage release assets

After updating the version files, run the **Linux workflow** manually on the
release branch or tag. For a stable release, enable `appimage_updates` to
produce a `nomacs-linux-<arch>.AppImage` and matching `.AppImage.zsync` for
each release architecture. Validate the AppImages and attach both files to
the draft release with their original names. Publish the validated draft as
the latest release so AppImageUpdate can find the update files.

Leave `appimage_updates` off for beta releases and development builds. The
option is off by default.

## Scripts
While [versionincrement.py](../../scripts/versionincrement.py) increments the current (globally used) nomacs version by updating [version.cache](../../scripts/utils/version.cache):
```bash
python scripts/versionincrement.py 3.14
```
[versionupdate.py](../../scripts/versionupdate.py) will manipulate the version string of input files:
```bash
python scripts/versionupdate.py build/DkVersion.h
```
To prevent unnecessary git conflicts, we copy versioned files (`-versioned` is in .gitignore):
```bash
python scripts/versionupdate.py installer/nomacs-setup.wxs --copy
```

## CMake
Typically you don't need to touch any of the scripts above, because CMake does everything if `-DENABLE_INCREMENTER=ON` is set.  
Currently we manipulate these files:
- ./installer/nomacs-setup.wxs -> ./installer/nomacs-setup-versioned.wxs
- ./installer/nomacs-setup.iss -> ./installer/nomacs-setup-versioned.iss
- ./build/DkVersion.h
