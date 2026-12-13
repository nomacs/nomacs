
# Versioning nomacs

For nomacs, we use old-school software versioning with ``MAJOR.MINOR.PATCH`` (e.g. 3.14.1). We have elaborated our versioning system such that installer scripts, cmake and nomacs automatically have the same version.

## Updating the Version

To change version that will appear in builds:
- In `ImageLounge/CMakeLists.txt` change `NOMACS_VERSION_*`.
- `git grep <current-version>` to find all occurrences and update them.

Everything else should update automatically when re-running cmake.

## Scripts [Outdated]

Version incrementing is deprecated, all builds are published
with the git hash as the absolute identifier and we do not track build system changes. If dependencies or build system changes require a new release, we bump the `PATCH` version instead.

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
