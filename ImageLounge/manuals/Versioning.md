# Versioning nomacs
For nomacs, we use old-school software versioning with ``MAJOR.MINOR.BUILD`` (i.e. 3.14.1449). We have elaborated our versioning system such that installer scripts, cmake and nomacs automatically have the same version.

## Updating the Version

To change version that will appear in builds:
- In `ImageLounge/CMakeLists.txt` change `NOMACS_VERSION_*`.
- Change `scripts/utils/version.cache` to match.

Everything else should update automatically when re-running cmake.

## Stable AppImage release assets

Publishing a stable release on GitHub starts the **Linux workflow** on the
release tag. The release builds produce a
`nomacs-linux-<arch>.AppImage` and matching `.AppImage.zsync` for each
architecture. Download both files from the workflow artifacts and attach them
to the release without renaming them. AppImageUpdate uses GitHub's `latest`
stable release as the update target. Beta releases and development builds
do not embed that target.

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
