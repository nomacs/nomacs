@echo off

IF NOT EXIST pkgconf (
  git clone --depth 1 -b pkgconf-3.0.11 https://github.com/pkgconf/pkgconf.git pkgconf
)

IF NOT EXIST zlib (
  git clone --depth 1 -b 2.3.3 https://github.com/zlib-ng/zlib-ng.git zlib 
)

IF NOT EXIST libjpeg-turbo (
  git clone --depth 1 -b 3.2.2 https://github.com/libjpeg-turbo/libjpeg-turbo.git libjpeg-turbo
)

IF NOT EXIST openjpeg (
  git clone --depth 1 -b v2.5.4 https://github.com/uclouvain/openjpeg.git openjpeg 
)

IF NOT EXIST dav1d (
  git clone --depth 1 -b 1.6.0 https://code.videolan.org/videolan/dav1d.git dav1d 
)

IF NOT EXIST lcms2 (
  git clone --depth 1 -b lcms2.20 https://github.com/mm2/Little-CMS.git lcms2
)

IF NOT EXIST libjxl (
  git clone --depth 1 --shallow-submodules --recursive -b v0.13.x https://github.com/libjxl/libjxl.git libjxl 
)

IF NOT EXIST libaom (
  git clone --depth 1 -b v3.15.3 https://aomedia.googlesource.com/aom libaom 
)

IF NOT EXIST libwebp (
  git clone -b v1.6.0 --depth 1 https://chromium.googlesource.com/webm/libwebp libwebp
)

IF NOT EXIST libavif (
  git clone --depth 1 -b v1.4.2 https://github.com/AOMediaCodec/libavif.git libavif
  cd libavif\ext
  git clone --single-branch https://chromium.googlesource.com/libyuv/libyuv
  cd libyuv
  git checkout 26e56be0f
  cd ..\..\..
)

IF NOT EXIST openexr (
  git clone --depth 1 -b RB-3.5 https://github.com/AcademySoftwareFoundation/openexr.git openexr
)

IF NOT EXIST xz (
  git clone --depth 1 -b v5.8.5 https://github.com/tukaani-project/xz.git xz
)

IF NOT EXIST zstd (
  git clone --depth 1 -b v1.6.0 https://github.com/facebook/zstd.git zstd
)

IF NOT EXIST libtiff (
  git clone --depth 1 -b v4.7.2 https://gitlab.com/libtiff/libtiff.git libtiff
)

IF NOT EXIST opencv (
  git clone --depth 1 -b 5.1.0 https://github.com/opencv/opencv.git opencv
)

IF NOT EXIST libexpat (
  git clone --depth 1 -b R_2_11_0 https://github.com/libexpat/libexpat.git libexpat
)

IF NOT EXIST exiv2 (
  git clone --depth 1 -b v0.28.9 https://github.com/Exiv2/exiv2.git exiv2
)

IF NOT EXIST libraw (
  mkdir libraw
  cd libraw
  git clone --depth 1 https://github.com/LibRaw/LibRaw-cmake.git
  git clone --depth 1 -b 0.22.3 https://github.com/LibRaw/LibRaw.git
  copy ..\!patches\libraw-build-source.txt CMakeLists.txt
  cd ..
)

IF NOT EXIST quazip (
  git clone --depth 1 -b v1.7.2 https://github.com/stachenov/quazip.git quazip
)

IF NOT EXIST libde265 (
  git clone --depth 1 https://github.com/strukturag/libde265.git libde265
)

IF NOT EXIST openh264 (
  git clone --depth 1 -b v2.7.0 https://github.com/cisco/openh264.git openh264
)

IF NOT EXIST x264 (
  git clone --depth 1 -b stable https://code.videolan.org/videolan/x264.git x264
)

IF NOT EXIST libheif (
  git clone --depth 1 -b v1.23.7 https://github.com/strukturag/libheif.git libheif
)

IF NOT EXIST extra-cmake-modules (
  git clone --depth 1 -b v6.33.0 https://invent.kde.org/frameworks/extra-cmake-modules.git extra-cmake-modules
)

IF NOT EXIST jxrlib (
  git clone --depth 1 https://github.com/mircomir/jxrlib.git jxrlib
)

IF NOT EXIST karchive (
  git clone --depth 1 -b v6.33.0 https://invent.kde.org/frameworks/karchive.git karchive
)

IF NOT EXIST kimageformats (
  git clone --single-branch https://invent.kde.org/frameworks/kimageformats.git kimageformats
  cd kimageformats
  git checkout 34e02756a5708c9bb672c222ddea965af3f8d260
  cd ..
)

IF NOT EXIST qtimageformats (
  mkdir qtimageformats
  copy !patches\qtimageformats-build-source.txt qtimageformats\CMakeLists.txt
  copy !patches\qtimageformats-metainfo.yaml qtimageformats\metainfo.yaml
  copy !patches\qtimageformats-versioninfo.rc.in qtimageformats\versioninfo.rc.in
  cd qtimageformats
  git clone --depth 1 -b 6.12 https://github.com/qt/qtimageformats.git qtimageformats
  cd ..
)

IF NOT EXIST kdsingleapplication (
  git clone --depth 1 -b v1.2.1 https://github.com/KDAB/KDSingleApplication.git kdsingleapplication
)
