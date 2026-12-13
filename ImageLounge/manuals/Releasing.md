# Releasing

## Preparation

- Update build dependencies:
  - github: run docker workflow on main branch
  - AppVeyor: build windows dependencies locally and upload to @novomesk/downloads
- Update version numbers in the build: `CMakeList.txt`, `git grep 3.23.5`
- Commit and push the changes to the unstable or stable branch
- *Stable Release* Manually run Linux workflow in the stable release configuration (adds zsync support to AppImage)
- Wait for CI to finish, download and test all builds manually

## Github Release

- Draft a new release on github with the new version number (e.g. 3.23.6)
  - For non-stable releases, use the "Pre-release" checkbox and add a standard tag to the release name "Alpha", "Beta", "RC", etc.
- Add CI artifacts to the release on github. Do not modify or repack artifacts, just upload them as they came from CI.
- Use the same artifact names from previous releases, as they are used for automated updates.
- Upload windows artifacts to VirusTotal and check if they are clean. Add the VirusTotal links to the release notes.
- Seed release to testers.
- *Stable Release* After appropriate time has past to ensure stability:
  - Mark release as "Latest"
  - Update the manifest for automated updates
  - Check the direct links on nomacs.org are functional, update if needed

## Flatpak Release

- On https://github.com/flathub/org.nomacs.ImageLounge
  - Update the link/commit hash for the source code
  - Update the links/commit hashes for any updated dependencies
  - Build and test the flatpak locally
  - Commit and push changes to your fork of flathub
  - Create a pull request to flathub with your changes
  - Wait for the pull request to be merged and for the build to finish


### Old documentation follows
--------------

## Windows [OLD]

- Update Version Number (in `CMakeLists.txt` *and* `nomacs.rc`)
- Update translations
- Tag commit - Title: version (e.g. 3.2)
- Add changelog to Release on https://github.com/nomacs/nomacs/releases
- Batch build
  - nomacs x64
  - nomacs x86
  - nomacs-plugins x64
  - nomacs-plugins x86
- Run _INSTALL -> Project Only -> `Build only INSTALL`_ for every solution
- you need the WiX toolset [1]
- clean plugin folders in nomacs.x64 and nomacs.x86 (i.e. remove OpenCV dlls)
- increment installer version number in `nomacs-setup.wxs`: <?define ProductVersion = "3.7.5"?>
- double-click `make-msi-setup.bat`
- check if the newly created installer `noamcs-setup.msi` is signed
- upload `nomacs-setup.msi` to https://github.com/nomacs/nomacs/releases/
- if you think you are ready to triger automated updates:
    - open ssh with nomacs.org
    - ``cd /var/www/version``
    - ``sudo vim version_win_stable``
    - then update the version number

### nomacs portable

- copy the installer/nomacs.x64/ folder to projects/nomacs/releases and name it `nomacs-3.x.x`
- copy all files from portable-files to this new folder
- zip the `nomacs-3.x.x folder` and name it `nomacs-portable-win.zip`
- back-up the installer folder to the release folder
- upload the `nomacs-portable-win.zip` to https://github.com/nomacs/nomacs/releases/

### Certificate

- Install the Certificate (double click TU-code-signing-2018.p12)
- type `signtool sign /n "Technische Universität Wien" /t http://timestamp.digicert.com .\nomacs.%ARCH%\nomacs.exe`
- encode the file using `Central European OEM852`


## READ release

- Update Version Number in ReadFramework (in CMakeLists.txt and rdf.rc)
- Update version number in json for updated module in ReadModule

### nomacs

- make-installer.bat rename `nomacs-setup.msi` to `ReadFramework.msi`
- nomacs-setup.wxs comment default nomacs, uncomment read build
- nomacs-setup.wxs update ProductVersion

## Links
[1] http://wixtoolset.org/releases/
