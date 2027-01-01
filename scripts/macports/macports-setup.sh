#/usr/bin/env bash
set -e

NMC_SRC="$1" # required: path to nomacs sources

export CMAKE_INSTALL_PREFIX="/opt/local"
export PATH="/opt/local/bin:$PATH"

export OPENCV_TAG="4.14.0"
export QUAZIP_TAG="v1.7.2"
export KDSINGLEAPPLICATION_TAG="v1.2.1"
export ECM_TAG="v6.33.0"
export KIMAGEFORMATS_TAG="v6.33.0"

if [[ ! -d "${NMC_SRC}/ImageLounge" ]]; then
  echo "error: expected path to nomacs sources in first argument"
  exit 1;
fi

if true; then
  echo "::group::Install MacPorts"
  rm -f MacPorts-*.pkg
  curl -O -L https://github.com/macports/macports-base/releases/download/v2.12.7/MacPorts-2.12.7-15-Sequoia.pkg
  sudo installer -pkg MacPorts-*.pkg -target /
  sudo port selfupdate
  echo "::endgroup::"
fi

if true; then
  echo "::group::Install Default Dependencies"
  sudo port -N install cmake ninja gtest create-dmg qt6-qtbase qt6-qt5compat qt6-qttranslations exiv2 libraw tiff
  echo "::endgroup::"
fi

if true; then
  echo "::group::Build OpenCV"
  rm -rf opencv
  git clone --depth 1 -b ${OPENCV_TAG} https://github.com/opencv/opencv
  (cd opencv && "$NMC_SRC/scripts/build-opencv.sh")
  echo "::endgroup::"
fi

if true; then
  echo "::group::Build Quazip"
  rm -rf quazip
  git clone --depth 1 -b ${QUAZIP_TAG}  https://github.com/stachenov/quazip
  mkdir quazip/build
  (cd quazip/build  && cmake .. -G Ninja && ninja && sudo ninja install)
  echo "::endgroup::"
fi

if true; then
  echo "::group::Build KDSingleApplication"
  rm -rf kdsa
  git clone --depth 1 -b ${KDSINGLEAPPLICATION_TAG} https://github.com/KDAB/KDSingleApplication kdsa
  mkdir kdsa/build
  (cd kdsa/build  && cmake .. -G Ninja && ninja && sudo ninja install)
  echo "::endgroup::"
fi

# disable what follows if you don't want kimageformats

if true; then
  echo "::group::Install KImageFormats Dependencies"
  sudo port -N install openjpeg openexr libjxl libavif libheif
  echo "::endgroup::"
fi

if true; then
  echo "::group::Build ECM"
  rm -rf ecm
  git clone --depth 1 -b ${ECM_TAG} https://github.com/kde/extra-cmake-modules ecm
  mkdir ecm/build
  (cd ecm/build  && cmake .. -G Ninja && ninja && sudo ninja install)
  echo "::endgroup::"
fi

if true; then
  echo "::group::Build KImageFormats"
  rm -rf kimageformats
  git clone --depth 1 -b ${KIMAGEFORMATS_TAG} https://github.com/kde/kimageformats kimageformats
  mkdir kimageformats/build
  (cd kimageformats/build \
    && cmake .. -G Ninja \
      -D CMAKE_PREFIX_PATH=/opt/local/libexec/qt6 \
      -D KIMAGEFORMATS_HEIF=ON \
    && ninja \
    && sudo cp -v bin/imageformats/*.dylib /opt/local/libexec/qt6/plugins/imageformats/)
  echo "::endgroup::"
fi

echo MacPorts Setup Complete!
