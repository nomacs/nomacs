/*******************************************************************************************************
 DkImageStorage.cpp
 Created on:	12.07.2013

 nomacs is a fast and small image viewer with the capability of synchronizing multiple instances

 Copyright (C) 2011-2013 Markus Diem <markus@nomacs.org>
 Copyright (C) 2011-2013 Stefan Fiel <stefan@nomacs.org>
 Copyright (C) 2011-2013 Florian Kleber <florian@nomacs.org>

 This file is part of nomacs.

 nomacs is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.

 nomacs is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with this program.  If not, see <http://www.gnu.org/licenses/>.

 *******************************************************************************************************/

#include "DkImageStorage.h"

#include "DkActionManager.h"
#include "DkImageProc.h"
#include "DkMath.h"
#include "DkNativeImage.h"
#include "DkSettings.h"
#include "DkThumbs.h"

#include <QColorSpace>
#include <QFloat16>
#include <QFontDatabase>
#include <QIconEngine>
#include <QPainter>
#include <QPixmap>
#include <QPixmapCache>
#include <QSvgRenderer>
#include <QTextDocument>
#include <QtConcurrentMap>
#include <QtConcurrentRun>
#include <qmath.h>

#ifdef WITH_OPENCV
#include "opencv2/imgproc/imgproc.hpp"
#endif

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

#if defined(Q_OS_WIN) && !defined(SOCK_STREAM)
#include <winsock2.h> // needed since libraw 0.16
#endif

namespace nmc
{
// DkImage --------------------------------------------------------------------

/**
 * Returns a string with the buffer size of an image.
 * @param imgSize the image size
 * @param depth the image depth
 * @return QString a human readable string containing the buffer size
 **/
QString DkImage::getBufferSize(const QSize &imgSize, const int depth)
{
    double size = (double)imgSize.width() * (double)imgSize.height() * (double)(depth / 8.0f);
    QString sizeStr;
    qDebug() << "dimension: " << size;

    if (size >= 1024 * 1024 * 1024) {
        return QString::number(size / (1024.0f * 1024.0f * 1024.0f), 'f', 2) + " GB";
    } else if (size >= 1024 * 1024) {
        return QString::number(size / (1024.0f * 1024.0f), 'f', 2) + " MB";
    } else if (size >= 1024) {
        return QString::number(size / 1024.0f, 'f', 2) + " KB";
    } else {
        return QString::number(size, 'f', 2) + " B";
    }
}

/**
 * Returns a the buffer size of an image.
 * @param imgSize the image size
 * @param depth the image depth
 * @return buffer size in MB
 **/
float DkImage::getBufferSizeFloat(const QSize &imgSize, const int depth)
{
    double size = (double)imgSize.width() * (double)imgSize.height() * (double)(depth / 8.0f);
    QString sizeStr;

    return (float)size / (1024.0f * 1024.0f);
}

QImage DkImage::allocateLike(const QImage &src, const QSize &newSize, QImage::Format format)
{
    auto size = newSize.isEmpty() ? src.size() : newSize;
    auto fmt = format == QImage::Format_Invalid ? src.format() : format;

    QImage dst{size, fmt};

    dst.setDotsPerMeterX(src.dotsPerMeterX());
    dst.setDotsPerMeterY(src.dotsPerMeterY());
    dst.setColorSpace(src.colorSpace());
    dst.setColorTable(src.colorTable());
    dst.setDevicePixelRatio(src.devicePixelRatio());
    for (const auto &key : src.textKeys()) {
        dst.setText(key, src.text(key));
    }

    return dst;
}

static QImage convertToColorSpace(const QImage &src, QImage::Format dstFormat, const QColorSpace &dstColorSpace)
{
    QImage img = src;
#if QT_VERSION < QT_VERSION_CHECK(6, 8, 0)
    img.convertToColorSpace(dstColorSpace);
    img.convertTo(dstFormat);
#else
    if (src.pixelFormat().colorModel() == QPixelFormat::Indexed) {
        img.convertTo(dstFormat);
    }
    img.convertToColorSpace(dstColorSpace, dstFormat);
#endif
    return img;
}

static QImage convertToLinear(const QImage &src)
{
    QImage img = src;

    QImage::Format format;
    if (img.pixelFormat().colorModel() == QPixelFormat::Grayscale) {
        // If we can't give a format to convertToColorSpace (Qt < 6.8),
        // it keeps pixel format unchanged, leading to invalid colorspace conversion
        format = QImage::Format_Grayscale16;
    } else {
        format = img.depth() <= 32 ? QImage::Format_RGBA64 : QImage::Format_RGBA32FPx4;
    }

    return convertToColorSpace(src, format, QColorSpace::SRgbLinear);
}

/**
 * This function resizes an image according to the interpolation method specified.
 * @param src the image to resize
 * @param newSize the new size
 * @param factor the resize factor
 * @param interpolation the interpolation method
 * @return QImage the resized image
 **/
QImage DkImage::resizeImage(const QImage &src,
                            const QSize &newSize,
                            double factor /* = 1.0 */,
                            int interpolation /* = ipl_cubic */,
                            bool correctGamma /* = true */)
{
    QSize nSize = newSize;

    // nothing to do
    if (src.size() == nSize && factor == 1.0)
        return src;

    if (factor != 1.0)
        nSize = QSize(qRound(src.width() * factor), qRound(src.height() * factor));

    if (nSize.width() < 1 || nSize.height() < 1) {
        return QImage();
    }

    // FIXME: enlarging large images can easily overrun system memory

    if (correctGamma && !src.colorSpace().isValid()) {
        correctGamma = false;
        qWarning() << "[resizeImage] gamma correction disabled, source has no valid colorspace";
    }

    try {
        QImage inImg = correctGamma ? convertToLinear(src) : src;

#if WITH_OPENCV
        int ipl = cv::INTER_CUBIC;
        switch (interpolation) {
        case ipl_nearest:
            ipl = cv::INTER_NEAREST;
            break;
        case ipl_area:
            ipl = cv::INTER_AREA;
            break;
        case ipl_linear:
            ipl = cv::INTER_LINEAR;
            break;
        case ipl_cubic:
            ipl = cv::INTER_CUBIC;
            break;
        case ipl_lanczos:
            ipl = cv::INTER_LANCZOS4;
            break;
        }

        auto input = DkNativeImage::fromConstImage(inImg);
        auto output = input.allocateLike(nSize);
        cv::resize(input.constMat(), output.mat(), cv::Size(nSize.width(), nSize.height()), 0, 0, ipl);
        QImage outImg = output.img();
#else
        auto ipl = interpolation == ipl_nearest ? Qt::FastTransformation : Qt::SmoothTransformation;
        QImage outImg = inImg.scaled(nSize, Qt::IgnoreAspectRatio, ipl);
#endif
        // Output indexed to ARGB32 for consistency with other manipulators.
        // Also we have no dither options so it looks bad, usually.
        QImage::Format outFormat = src.format();
        if (outFormat == QImage::Format_Indexed8) {
            outFormat = DkImage::alphaChannelUsed(src) ? QImage::Format_ARGB32 : QImage::Format_BGR888;
        }

        if (correctGamma) {
            outImg = convertToColorSpace(outImg, outFormat, src.colorSpace());
        } else {
            outImg.convertTo(outFormat);
        }
        return outImg;
    } catch (...) {
        qWarning() << "[resizeImage] resize failed";
        return src;
    }
}

// return true if all values in a channel equal value
template<typename T>
static bool isChannelEqual(const QImage &img, int channel, int numChannels, T value)
{
    Q_ASSERT(channel >= 0 && channel < numChannels);
    Q_ASSERT(static_cast<size_t>(img.depth()) == sizeof(T) * 8 * numChannels);
    auto *channels = reinterpret_cast<const T *>(img.constBits());
    size_t stride = img.bytesPerLine() / sizeof(T);
    const int height = img.height();
    const int width = img.width();
    for (int h = 0; h < height; ++h) {
        for (int w = 0; w < width; ++w) {
            if (channels[w * numChannels + channel] != value) {
                return false;
            }
        }
        channels += stride;
    }
    return true;
}

bool DkImage::alphaChannelUsed(const QImage &img)
{
    bool hasAlpha = img.hasAlphaChannel();
    if (!hasAlpha) {
        return false;
    }

    switch (img.format()) {
    case QImage::Format_Indexed8:
        return hasAlpha; // QImage::hasAlphaChannel already scanned colortable
    case QImage::Format_Alpha8:
        return !isChannelEqual<uint8_t>(img, 0, 1, 0xFF);
    case QImage::Format_ARGB32:
    case QImage::Format_ARGB32_Premultiplied:
    case QImage::Format_RGBA8888:
    case QImage::Format_RGBA8888_Premultiplied: {
        return !isChannelEqual<uint8_t>(img, 3, 4, 0xFF);
    }
    case QImage::Format_RGBA64:
    case QImage::Format_RGBA64_Premultiplied: {
        return !isChannelEqual<uint16_t>(img, 3, 4, 0xFFFF);
    }
    case QImage::Format_RGBA16FPx4:
    case QImage::Format_RGBA16FPx4_Premultiplied: {
        return !isChannelEqual<uint16_t>(img, 3, 4, 0x3C00);
    }
    case QImage::Format_RGBA32FPx4:
    case QImage::Format_RGBA32FPx4_Premultiplied: {
        return !isChannelEqual<float>(img, 3, 4, 1.0f);
    } break;
    default:
        // supposedly Qt image loaders will never give 16-bit or 24-bit images w/alpha channel,
        // although there is format support for it
        qWarning() << "[alphaChannelUsed] unsupported format" << img.format();
    }

    return false;
}

QImage DkImage::thresholdImage(const QImage &img, double thr, bool color)
{
    if (img.isNull() || img.format() == QImage::Format_Alpha8) {
        return img;
    }

    Q_ASSERT(!std::isnan(thr));
    Q_ASSERT(img.pixelFormat().premultiplied() == QPixelFormat::NotPremultiplied);
    const auto cutoff = static_cast<uchar>(std::fmax(0.0, std::fmin(thr, 255.0)));
    QImage::Format outputFormat = QImage::Format_Grayscale8;
    if (color) {
        switch (img.format()) {
        case QImage::Format_Grayscale8:
        case QImage::Format_RGB888:
        case QImage::Format_BGR888:
        case QImage::Format_RGB32:
        case QImage::Format_ARGB32:
        case QImage::Format_RGBX8888:
        case QImage::Format_RGBA8888:
            outputFormat = img.format();
            break;
        default:
            outputFormat = img.hasAlphaChannel() ? QImage::Format_ARGB32 : QImage::Format_RGB32;
            break;
        }
    }

    QImage result = img;
    result.convertTo(outputFormat);
    uchar *rowData = result.bits();
    const int width = result.width();
    const int height = result.height();
    const qsizetype stride = result.bytesPerLine();
    if (outputFormat == QImage::Format_ARGB32 || outputFormat == QImage::Format_RGB32) {
        for (int row = 0; row < height; ++row, rowData += stride) {
            auto *pixels = reinterpret_cast<QRgb *>(rowData);
            for (int col = 0; col < width; ++col) {
                const QRgb pixel = pixels[col];
                pixels[col] = qRgba(qRed(pixel) > cutoff ? 255 : 0,
                                    qGreen(pixel) > cutoff ? 255 : 0,
                                    qBlue(pixel) > cutoff ? 255 : 0,
                                    qAlpha(pixel));
            }
        }
    } else if (outputFormat == QImage::Format_RGBX8888 || outputFormat == QImage::Format_RGBA8888) {
        for (int row = 0; row < height; ++row, rowData += stride) {
            auto *pixel = rowData;
            for (int col = 0; col < width; ++col, pixel += 4) {
                pixel[0] = pixel[0] > cutoff ? 255 : 0;
                pixel[1] = pixel[1] > cutoff ? 255 : 0;
                pixel[2] = pixel[2] > cutoff ? 255 : 0;
            }
        }
    } else {
        const qsizetype sampleCount = static_cast<qsizetype>(width) * (result.depth() / 8);
        for (int row = 0; row < height; ++row, rowData += stride) {
            for (qsizetype i = 0; i < sampleCount; ++i) {
                rowData[i] = rowData[i] > cutoff ? 255 : 0;
            }
        }
    }

    result.setColorSpace(QColorSpace::SRgb);
    return result;
}

QImage DkImage::flipImage(const QImage &image, Qt::Orientations flags)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
    return image.flipped(flags);
#else
    return image.mirrored(flags & Qt::Horizontal, flags & Qt::Vertical);
#endif
}

template<typename T>
QImage transposeImage(const QImage &imgIn)
{
    QImage imgOut = DkImage::allocateLike(imgIn, imgIn.size().transposed());

    const int h = imgIn.height();
    const int w = imgIn.width();
    const uchar *ptrIn = imgIn.constBits();
    const int outBPL = imgOut.bytesPerLine();
    const int inBPL = imgIn.bytesPerLine();
    for (int i = 0; i < h; i++) {
        const T *lineIn = reinterpret_cast<const T *>(ptrIn);
        auto *ptrOut = const_cast<uchar *>(imgOut.constBits() + i * sizeof(T));
        for (int j = 0; j < w; j++) {
            T *out = reinterpret_cast<T *>(ptrOut);
            *out = lineIn[j];
            ptrOut += outBPL;
        }
        ptrIn += inBPL;
    }

    return imgOut;
}

QImage transposeImage24(const QImage &imgIn)
{
    // NOTE: this implementation is more general (any depth that is multiple of 8 can be handled),
    // but somehow several times slower than the above transposeImage.

    QImage imgOut = DkImage::allocateLike(imgIn, imgIn.size().transposed());

    const int h = imgIn.height();
    const int w = imgIn.width();
    const int outBPL = imgOut.bytesPerLine();
    uchar *outBits = imgOut.bits();
    const int charPerPixel = imgIn.depth() / CHAR_BIT;
    for (int i = 0; i < h; i++) {
        const uchar *ptrIn = imgIn.constScanLine(i);
        uchar *ptrOut = outBits + i * charPerPixel;
        for (int j = 0; j < w; j++) {
            memcpy(ptrOut + outBPL * j, ptrIn + charPerPixel * j, charPerPixel);
        }
    }

    return imgOut;
}

#ifdef WITH_OPENCV
QImage rotateImageCVMat(const QImage &imgIn, cv::RotateFlags rot, int type)
{
    QSize size = rot == cv::ROTATE_180 ? imgIn.size() : imgIn.size().transposed();
    QImage imgOut = DkImage::allocateLike(imgIn, size);

    const cv::Mat matIn = cv::Mat(imgIn.height(),
                                  imgIn.width(),
                                  type,
                                  (uchar *)imgIn.constBits(),
                                  imgIn.bytesPerLine());
    cv::Mat matOut = cv::Mat(imgOut.height(), imgOut.width(), type, imgOut.bits(), imgOut.bytesPerLine());

    cv::rotate(matIn, matOut, rot);
    return imgOut;
}
#endif

QImage DkImage::rotateImage(const QImage &img, double angle)
{
    angle = std::fmod(angle, 360);
    if (angle < 0) {
        angle += 360;
    }

    if (angle == 0) {
        return img;
    }

    if (angle == 90 || angle == 180 || angle == 270) {
        // Fast path

#ifdef WITH_OPENCV
        cv::RotateFlags rot{};
        if (angle == 180) {
            rot = cv::ROTATE_180;
        } else if (angle == 90) {
            rot = cv::ROTATE_90_CLOCKWISE;
        } else {
            rot = cv::ROTATE_90_COUNTERCLOCKWISE;
        }

        // The pixel depth matters, but the color interpretation does not.
        switch (img.depth()) {
        case 1:
            return rotateImageCVMat(img.convertToFormat(QImage::Format_Indexed8), rot, CV_8U);
        case 8:
            return rotateImageCVMat(img, rot, CV_8U);
        case 16:
            return rotateImageCVMat(img, rot, CV_16U);
        case 24:
            return rotateImageCVMat(img, rot, CV_8UC3);
        case 32:
            return rotateImageCVMat(img, rot, CV_32F);
        case 64:
            return rotateImageCVMat(img, rot, CV_64F);
        default:
            return rotateImageCVMat(img.convertToFormat(QImage::Format_ARGB32), rot, CV_32F);
        }
#else
        if (angle == 180) {
            return DkImage::flipImage(img, Qt::Horizontal | Qt::Vertical);
        }

        QImage imgIn = img;

        if (angle == 90) {
            switch (imgIn.depth()) {
            case 1:
                imgIn = imgIn.convertToFormat(QImage::Format_Indexed8);
                imgIn = transposeImage<uint8_t>(imgIn);
                break;
            case 8:
                imgIn = transposeImage<uint8_t>(imgIn);
                break;
            case 16:
                imgIn = transposeImage<uint16_t>(imgIn);
                break;
            case 24:
                imgIn = transposeImage24(imgIn);
                break;
            case 32:
                imgIn = transposeImage<uint32_t>(imgIn);
                break;
            case 64:
                imgIn = transposeImage<uint64_t>(imgIn);
                break;
            default:
                imgIn = imgIn.convertToFormat(QImage::Format_ARGB32);
                return transposeImage<uint32_t>(imgIn);
            }

            return DkImage::flipImage(imgIn, Qt::Horizontal);
        }

        if (angle == 270) {
            imgIn = DkImage::flipImage(imgIn, Qt::Horizontal);

            switch (imgIn.depth()) {
            case 1:
                imgIn = imgIn.convertToFormat(QImage::Format_Indexed8);
                return transposeImage<uint8_t>(imgIn);
            case 8:
                return transposeImage<uint8_t>(imgIn);
            case 16:
                return transposeImage<uint16_t>(imgIn);
            case 24:
                return transposeImage24(imgIn);
            case 32:
                return transposeImage<uint32_t>(imgIn);
            case 64:
                return transposeImage<uint64_t>(imgIn);
            default:
                imgIn = imgIn.convertToFormat(QImage::Format_ARGB32);
                return transposeImage<uint32_t>(imgIn);
            }
        }
#endif
    }

    // we need this or else we get RGBA image with gray colorspace (Qt bug??)
    QImage tmp = img;
    if (tmp.pixelFormat().colorModel() == QPixelFormat::Grayscale && tmp.colorSpace().isValid()) {
        tmp.convertToColorSpace(QColorSpace::SRgb);
    }

    QTransform tx;
    tx.rotate(angle);

    tmp = tmp.transformed(tx, Qt::SmoothTransformation);
    unpremultiply(tmp);
    return tmp;
}

#if WITH_OPENCV

// rgb->grayscale conversion in linear light
class DkGrayScaleKernel : public DkKernelBase
{
    friend class DkKernelBase;

public:
    Q_DISABLE_COPY(DkGrayScaleKernel)
    DkGrayScaleKernel() = delete;
    ~DkGrayScaleKernel() override = default;

    DkGrayScaleKernel(const QImage &img)
        : mSrc{DkNativeImage::fromConstImage(img)}
    {
    }

protected:
    const DkNativeImage mSrc;
    DkNativeImage mDst{};
    QColorTransform mSrcToLinear{};

    template<typename SrcFmt, typename DstFmt>
    static bool kernel(const std::any &arg, const DkWorkRange &range)
    {
        using SrcType = typename SrcFmt::ChannelType;
        using DstType = typename DstFmt::ChannelType;

        auto &self = *(std::any_cast<DkGrayScaleKernel *>(arg));
        const auto &src = self.mSrc.constMat();
        auto &dst = self.mDst.mat();
        auto &srcToLinear = self.mSrcToLinear;

        Q_ASSERT(SrcFmt::Channels > 1); // input rgb or argb
        Q_ASSERT(DstFmt::Channels == 1 || DstFmt::Channels == 4); // output gray or argb

        Q_ASSERT(SrcFmt::isCompatibleWith(src));
        Q_ASSERT(DstFmt::isCompatibleWith(dst));
        Q_ASSERT(src.size == dst.size);
        Q_ASSERT(range.isWithin(0, src.rows));

        const int srcChannelsPerRow = src.cols * SrcFmt::Channels;

        // Qt color conversion is very slow per-pixel so load up a row and convert it all at once
        // TODO: optimize this so buffer fits in L1 or L2 cache (no read/write to main memory!)
        QImage scratchBuf(src.cols, 1, QImage::Format_RGBA32FPx4);
        auto *scratchPtr = reinterpret_cast<float *>(scratchBuf.bits());

        for (int row = range.begin; row < range.end; ++row) {
            const auto *srcPtr = src.ptr<SrcType>(row);

            // get normalized input values [0,1] for this entire row
            float *normPtr = scratchPtr;
            for (int col = 0; col < srcChannelsPerRow; col += SrcFmt::Channels, normPtr += 4) {
                const SrcType *pixel = srcPtr + col;
                auto [r, g, b, a] = SrcFmt::loadFloat(pixel);
                normPtr[0] = r, normPtr[1] = g, normPtr[2] = b, normPtr[3] = a;
            }

            // transform source colorspace to srgb linear; might reallocate image (not in new versions)
            // Qt prior to 6.4.2 steps on the alpha channel of float images, but that is barely in use anymore
            scratchBuf.applyColorTransform(srcToLinear);
            scratchPtr = reinterpret_cast<float *>(scratchBuf.bits());

            const float *linPtr = scratchPtr;
            auto *dstPtr = dst.ptr<DstType>(row);
            for (int col = 0; col < src.cols; col++, linPtr += 4, dstPtr += DstFmt::Channels) {
                float r = linPtr[0], g = linPtr[1], b = linPtr[2], a = linPtr[3];

                // D65 srgb linear to XYZ. We only care about the luminance (Y) for grayscale conversion
                // there is no normalization step as Y=1.0 is reference white
                float y = 0.2126729f * r + 0.7151522f * g + 0.0721750f * b;

                // Let's convert to srgb-ish gamma 2.2, close enough for this and OK without a color profile
                // for float formats we are expected to output linear values (and colorspace)
                float ys;
                if constexpr (std::is_same_v<DstType, float>) {
                    ys = y;
                } else {
                    y = qBound(0.0, y, 1.0f);
                    ys = std::pow(y, 1.0f / 2.2f);
                }

                DstFmt::store(dstPtr, RgbaFloat{ys, ys, ys, a});
            }
        }
        return true;
    }

    static constexpr FmtMap kMapOpaque = {{{ImgFmt::BGR888, ImgFmt::Gray16}, // output to wide Grayscale
                                           {ImgFmt::RGB888, ImgFmt::Gray16},
                                           {ImgFmt::ARGB32, ImgFmt::Gray16},
                                           {ImgFmt::RGBA8888, ImgFmt::Gray16},
                                           {ImgFmt::RGBA64, ImgFmt::Gray16},
                                           {ImgFmt::RGBAFP32, ImgFmt::Gray16}}};

    static constexpr FmtMap kMapAlpha = {{{ImgFmt::ARGB32, ImgFmt::RGBA64}, // output to wider RGBA type
                                          {ImgFmt::RGBA8888, ImgFmt::RGBA64},
                                          {ImgFmt::RGBA64, ImgFmt::RGBAFP32},
                                          {ImgFmt::RGBAFP32, ImgFmt::RGBAFP32}}};

    static constexpr int kCaps = cap_bgr | cap_rgb;
    static constexpr DispatchTable kTableOpaque = makeTable<DkGrayScaleKernel>(kMapOpaque);
    static constexpr DispatchTable kTableAlpha = makeTable<DkGrayScaleKernel>(kMapAlpha);

public:
    bool run() override
    {
        QColorSpace srcColorSpace = mSrc.img().colorSpace();
        if (!srcColorSpace.isValid()) {
            srcColorSpace = QColorSpace{QColorSpace::SRgb}; // FIXME: DkImage::defaultColorSpace(img)
        }

        mSrcToLinear = srcColorSpace.transformationToColorSpace(QColorSpace::SRgbLinear);

        bool usesAlpha = DkImage::alphaChannelUsed(mSrc.img());

        auto map = usesAlpha ? kMapAlpha : kMapOpaque;
        auto table = usesAlpha ? kTableAlpha : kTableOpaque;

        auto srcFormat = qtImageFormatToNative(mSrc.img().format());
        auto dstFormat = findFormat(map, srcFormat);
        if (dstFormat == ImgFmt::Invalid) {
            return false;
        }

        auto qtFormat = nativeFormatToQtFormat(dstFormat);
        auto &src = mSrc.img();
        QImage dst = DkImage::allocateLike(src, src.size(), qtFormat);

        QColorSpace dstColorSpace;
        if (usesAlpha) {
            if (qtFormat == QImage::Format_RGBA32FPx4) {
                dstColorSpace = QColorSpace{QColorSpace::Primaries::SRgb, QColorSpace::TransferFunction::Linear};
                dstColorSpace.setDescription("sRGB Linear");
            } else {
                dstColorSpace = QColorSpace{QColorSpace::Primaries::SRgb, QColorSpace::TransferFunction::Gamma, 2.2f};
                dstColorSpace.setDescription("sRGB Gamma 2.2");
            }
        } else {
#if QT_VERSION < QT_VERSION_CHECK(6, 8, 0)
            // Qt < 6.8 does not support gray colorspaces, best we can do is not assign one, which gives us ~sRGB
            dstColorSpace = {};
#else
            dstColorSpace = QColorSpace{QPointF{0.3127, 0.3290}, QColorSpace::TransferFunction::Gamma, 2.2f};
            dstColorSpace.setDescription("D65 Gamma 2.2 Grayscale");
#endif
        }
        dst.setColorSpace(dstColorSpace);

        mDst = DkNativeImage::fromImage(std::move(dst));

        return dispatch(table, kCaps, mSrc.img().format(), this, {0, mSrc.img().height()});
    }

    QImage result() const override
    {
        return mDst.img();
    }
};

#endif // WITH_OPENCV

QImage DkImage::grayscaleImage(const QImage &src)
{
#if WITH_OPENCV
    DkGrayScaleKernel kernel{src};
    return kernel.run() ? kernel.result() : QImage{};
#else
    if (src.pixelFormat().colorModel() == QPixelFormat::ColorModel::Grayscale) {
        return src;
    }
#if QT_VERSION < QT_VERSION_CHECK(6, 8, 0)
    // Qt <6.8 does not support gray colorspaces.
    return src.convertedTo(QImage::Format_Grayscale16);
#else
    // This works similarly but we can't preserve alpha channel
    QColorSpace dstColorSpace{QPointF{0.3127, 0.3290}, QColorSpace::TransferFunction::Gamma, 2.2};
    dstColorSpace.setDescription("D65 Gamma 2.2 Grayscale");
    return src.convertedToColorSpace(dstColorSpace);
#endif
#endif
}

// 3-channel, 256-bin histogram with stats
// if input has one channel (channel 2,3 are set to default values)
template<typename T>
struct Histogram {
    static constexpr int kNumChannels = 3;
    static constexpr int kNumBins = 256;
    std::array<std::array<uint32_t, kNumBins>, kNumChannels> bins;
    std::array<T, kNumChannels> min, max;
    int numPixels, numBlack, numWhite; // pixel counts

    Histogram()
    {
        bins.fill({});
        min.fill(std::numeric_limits<T>::max());
        max.fill(std::numeric_limits<T>::min());
        numPixels = numBlack = numWhite = 0;
    }

    void add(const Histogram<T> &h)
    {
        for (unsigned i = 0; i < h.bins.size(); ++i) {
            for (unsigned j = 0; j < h.bins[i].size(); ++j)
                bins[i][j] += h.bins[i][j];
        }
        for (unsigned i = 0; i < h.bins.size(); ++i) {
            min[i] = std::min(min[i], h.min[i]);
        }
        for (unsigned i = 0; i < h.bins.size(); ++i) {
            max[i] = std::max(max[i], h.max[i]);
        }
        numPixels += h.numPixels;
        numBlack += h.numBlack;
        numWhite += h.numWhite;
    }

    // minimum sample
    T globalMin() const
    {
        return std::min({min[0], min[1], min[2]});
    }

    // maximum sample
    T globalMax() const
    {
        return std::max({max[0], max[1], max[2]});
    }

    // return bin representing at least <fraction> of samples, counting from bin 0
    // e.g. the quantile at 0.5 contains the median sample
    int quantile(int channel, float fraction) const
    {
        Q_ASSERT(channel >= 0 && channel < 3);
        Q_ASSERT(fraction >= 0.0f && fraction <= 1.0f);

        const auto &bin = bins[channel];
        int numBins = static_cast<int>(bin.size());

        int totalSum = 0;
        for (int i = 0; i < numBins; ++i) {
            totalSum += bin[i];
        }
        int cutoff = totalSum * fraction;

        int partialSum = 0;
        for (int i = 0; i < numBins; ++i) {
            partialSum += bin[i];
            if (partialSum >= cutoff) {
                return i;
            }
        }
        Q_UNREACHABLE();
        return numBins - 1;
    }

    // empty bins coincident across channels == missing brightness level
    int numEmptyLevels() const
    {
        int empty = 0;
        for (int bin = 0; bin < kNumBins; ++bin) {
            int sum = 0;
            for (int channel = 0; channel < kNumChannels; ++channel) {
                sum += bins[channel][bin];
            }
            if (sum == 0) {
                empty++;
            }
        }
        return empty;
    }

    // bin with the most samples
    int maxBin(int channel) const
    {
        Q_ASSERT(channel >= 0 && channel < kNumChannels);
        const auto &ch = bins[channel];
        auto maxIt = std::max_element(ch.begin(), ch.end());
        return std::distance(ch.begin(), maxIt);
    }

    // count of max bin from all channels
    int maxCount() const
    {
        int maxCount = 0;
        for (int channel = 0; channel < kNumChannels; ++channel) {
            int count = bins[channel][maxBin(channel)];
            if (count > maxCount) {
                maxCount = count;
            }
        }
        return maxCount;
    }
};

#if WITH_OPENCV

// channel 0 may be blue or red; the caller must swap values if needed
template<typename Format>
static auto histogram(const cv::Mat &mat, const DkWorkRange &range)
{
    using ChannelType = typename Format::ChannelType;

    static constexpr bool isFloat = std::is_floating_point_v<ChannelType>;
    static_assert(isFloat || std::numeric_limits<ChannelType>::max() == Format::Scale);

    static constexpr int numChannels = qMin(3, Format::Channels);

    Histogram<ChannelType> h;

    forEachPixel<Format>(mat, range, [&](const ChannelType *pixel) {
        if constexpr (Format::Channels == 4) {
            if (pixel[3] == 0) { // don't count transparent pixels
                return;
            }
        }

        for (int channel = 0; channel < numChannels; ++channel) {
            ChannelType value = pixel[channel];

            h.min[channel] = std::min(value, h.min[channel]);
            h.max[channel] = std::max(value, h.max[channel]);

            if constexpr (!isFloat) { // float images often go beyond [0,1]
                int bucket = value * 255 / Format::Scale;
                Q_ASSERT(unsigned(channel) < h.bins.size());
                Q_ASSERT(bucket >= 0 && unsigned(bucket) < h.bins[channel].size());
                h.bins[channel][bucket]++;
            }
        }

        h.numPixels++;

        if constexpr (numChannels == 1) {
            // the <= because HDR can be beyond [0,1]
            if (pixel[0] <= 0) {
                h.numBlack++;
            } else if (pixel[0] >= Format::Scale) {
                h.numWhite++;
            }
        }

        if constexpr (numChannels == 3) {
            if (pixel[0] <= 0 && pixel[1] <= 0 && pixel[2] <= 0) {
                h.numBlack++;
            } else if (pixel[0] >= Format::Scale && pixel[1] >= Format::Scale && pixel[2] >= Format::Scale) {
                h.numWhite++;
            }
        }
    });

    if (!isFloat) {
        return h;
    }

    // float types can exceed [0,1], normalize them before counting
    // TODO: for HDR we need more buckets on the ends, with log scaling probably
    auto mn = h.globalMin();
    auto mx = h.globalMax();

    if (mx - mn <= 0) {
        return h;
    }

    forEachPixel<Format>(mat, range, [&](const ChannelType *pixel) {
        if constexpr (Format::Channels == 4) {
            if (pixel[3] == 0) {
                return;
            }
        }

        for (int channel = 0; channel < numChannels; ++channel) {
            ChannelType norm = (pixel[channel] - mn) / (mx - mn);
            int bucket = norm * 255 / Format::Scale;
            if constexpr (isFloat) {
                bucket = qBound(0, bucket, 255);
            }
            Q_ASSERT(bucket >= 0 && bucket <= 255);
            h.bins[channel][bucket]++;
        }
    });

    return h;
}

template<typename Format>
static auto histogramThreaded(const cv::Mat &mat)
{
    using HistType = Histogram<typename Format::ChannelType>;

    auto slices = DkWorkRange{0, mat.rows}.partition();

    // instead of using locking, we can combine partial histograms from each worker
    QFuture<HistType> f = QtConcurrent::mappedReduced<HistType>(
        slices,
        [&](const DkWorkRange &slice) {
            return histogram<Format>(mat, slice);
        },
        [](HistType &r1, const HistType &r2) {
            r1.add(r2); // combine histograms
        },
        HistType{},
        QtConcurrent::UnorderedReduce);
    return f.takeResult();
}

// normalize image with a per-channel min/max (computed from histKernel probably)
template<typename Format>
static void normalize(cv::Mat &mat,
                      const DkWorkRange &range,
                      const std::array<typename Format::ChannelType, 3> &min,
                      const std::array<typename Format::ChannelType, 3> &max)
{
    using ChannelType = typename Format::ChannelType;

    static constexpr bool isFloat = std::is_floating_point_v<ChannelType>;
    static constexpr bool isByte = std::is_same_v<ChannelType, uint8_t>;
    static constexpr bool isShort = std::is_same_v<ChannelType, uint16_t>;

    forEachChannel<Format>(mat, range, [&](ChannelType &value, int channel) {
        ChannelType mn = min[channel];
        ChannelType mx = max[channel];

        Q_ASSERT(isFloat || (mn >= 0 && mx <= Format::Scale));
        Q_ASSERT(mx - mn > 0); // div by zero

        if constexpr (isFloat) {
            ChannelType norm = (value - mn) / (mx - mn);
            value = norm;
        } else if constexpr (isByte) {
            // breaking this out to get slightly more optimal version for each
            // if clipping histogram we could have value-mn < 0 => 0,
            // likewise the multiply could overflow if not unsigned
            uint8_t d = value > mn ? value - mn : 0u;
            uint16_t norm = uint16_t(Format::Scale) * d / uint8_t(mx - mn);
            value = qMin(norm, uint16_t(Format::Scale));
        } else if constexpr (isShort) {
            uint16_t d = value > mn ? value - mn : 0u;
            uint32_t norm = uint32_t(Format::Scale) * d / uint16_t(mx - mn);
            value = qMin(norm, uint32_t(Format::Scale));
        } else {
            throw "unsupported type";
        }
    });
}

// normalize to min/max of all channels (global normalization)
struct DkNormalizeKernel : public DkKernelBase {
    friend class DkKernelBase;

public:
    Q_DISABLE_COPY(DkNormalizeKernel)
    DkNormalizeKernel() = delete;
    ~DkNormalizeKernel() override = default;

    DkNormalizeKernel(QImage &&img)
        : mImg(DkNativeImage::fromImage(std::move(img)))
    {
    }

protected:
    DkNativeImage mImg;

    template<typename Format>
    static bool kernel(const std::any &arg, const DkWorkRange &range)
    {
        Q_UNUSED(range)

        // use histogram pass to get min/max rather than have another kernel
        auto &self = *(std::any_cast<DkNormalizeKernel *>(arg));
        auto &mat = self.mImg.mat();
        auto hist = histogramThreaded<Format>(mat);
        auto mn = hist.globalMin();
        auto mx = hist.globalMax();
        Q_ASSERT(mx >= mn);

        if (mx - mn == 0 || (mx - mn) == Format::Scale) {
            qInfo() << "[Normalize] histogram is already normalized";
            return false;
        }

        auto slices = range.partition();
        QtConcurrent::blockingMap(slices, [&](const DkWorkRange &slice) {
            normalize<Format>(mat, slice, {mn, mn, mn}, {mx, mx, mx});
        });

        return true;
    }

    static constexpr int kCaps = cap_gray | cap_rgb_invariant | cap_serial;
    static constexpr FmtList kFormats = listForKernelCaps(kCaps);
    static constexpr DispatchTable kTable = makeTable<DkNormalizeKernel>(kFormats);

public:
    bool run() override
    {
        return dispatch(kTable, kCaps, mImg.img().format(), this, {0, mImg.img().height()});
    }

    QImage result() const override
    {
        return mImg.img();
    }
};
#endif // WITH_OPENCV

std::optional<QImage> DkImage::normImage(QImage &&src)
{
#if WITH_OPENCV
    DkNormalizeKernel kernel{std::move(src)};
    if (kernel.run()) {
        return kernel.result();
    }
#else
    Q_UNUSED(src)
#endif
    return std::nullopt;
}

#if WITH_OPENCV

class DkAutoAdjustKernel : public DkKernelBase
{
    friend class DkKernelBase;

public:
    Q_DISABLE_COPY(DkAutoAdjustKernel)
    DkAutoAdjustKernel() = delete;
    ~DkAutoAdjustKernel() override = default;

    DkAutoAdjustKernel(QImage &&img)
        : mImg(DkNativeImage::fromImage(std::move(img)))
    {
    }

protected:
    DkNativeImage mImg;

    template<typename Format>
    static bool kernel(const std::any &arg, const DkWorkRange &range)
    {
        using ChannelType = typename Format::ChannelType;

        auto &self = *(std::any_cast<DkAutoAdjustKernel *>(arg));
        auto &mat = self.mImg.mat();

        auto hist = histogramThreaded<Format>(mat);

        // clip histogram on both ends by 0.5%, for each channel (which causes a color shift)
        // old nomacs did not cut on the low end for some reason
        constexpr int numChannels = qMin(3, Format::Channels);
        std::array<ChannelType, 3> min, max;
        for (unsigned i = 0; i < numChannels; ++i) {
            max[i] = hist.quantile(i, 0.995f) * Format::Scale / 255.0;
            min[i] = hist.quantile(i, 0.005f) * Format::Scale / 255.0;
        }

        // check if all channels are normalized (cut has no effect)
        int normalized = 0;
        for (unsigned i = 0; i < numChannels; ++i) {
            if ((min[i] >= max[i]) || (max[i] - min[i] == Format::Scale)) {
                normalized++;
            }
        }

        if (normalized == numChannels) {
            qInfo() << "[AutoAdjust] cannot adjust, histogram is already clipping";
            return false;
        }

        auto slices = range.partition();
        QtConcurrent::blockingMap(slices, [&](const DkWorkRange &slice) {
            normalize<Format>(mat, slice, min, max);
        });

        return true;
    }

    static constexpr int kCaps = cap_gray | cap_rgb_invariant | cap_serial;
    static constexpr FmtList kFormats = listForKernelCaps(kCaps);
    static constexpr DispatchTable kTable = makeTable<DkAutoAdjustKernel>(kFormats);

public:
    bool run() override
    {
        return dispatch(kTable, kCaps, mImg.img().format(), this, {0, mImg.img().height()});
    }

    QImage result() const override
    {
        return mImg.img();
    }
};
#endif // WITH_OPENCV

std::optional<QImage> DkImage::autoAdjustImage(QImage &&img)
{
#if WITH_OPENCV
    DkAutoAdjustKernel kernel{std::move(img)};
    if (kernel.run()) {
        return kernel.result();
    }
#else
    Q_UNUSED(img)
#endif
    return std::nullopt;
}

QPixmap DkImage::makeSquare(const QPixmap &pm)
{
    QRect r(QPoint(), pm.size());

    if (r.width() > r.height()) {
        r.setX(qFloor((r.width() - r.height()) * 0.5f));
        r.setWidth(r.height());
    } else {
        r.setY(qFloor((r.height() - r.width()) * 0.5f));
        r.setHeight(r.width());
    }

    return pm.copy(r);
}

QPixmap DkImage::merge(const QVector<QImage> &imgs)
{
    if (imgs.size() > 10) {
        qWarning() << "DkImage::merge is built for a small amount of images, you gave me: " << imgs.size();
    }

    QPixmap pm;
    int margin = 10;
    int x = 0;
    QPainter p;

    for (const QImage &img : imgs) {
        // init on first
        if (pm.isNull()) {
            pm = QPixmap(img.height() * imgs.size() + margin * (imgs.size() - 1), img.height());
            pm.fill(QColor(0, 0, 0, 0));

            p.begin(&pm);
        }

        QPixmap cpm = DkImage::makeSquare(QPixmap::fromImage(img));
        QRect r(QPoint(x, 0), QSize(pm.height(), pm.height()));
        p.drawPixmap(r, cpm);
        x += r.width() + margin;
    }

    return pm;
}

// get the best format for adding alpha channel to image
static QImage::Format alphaFormat(const QImage &img)
{
    QImage::Format format = img.format();
    QPixelFormat pf = img.pixelFormat();
    if (pf.alphaUsage() == QPixelFormat::UsesAlpha)
        return format;

    switch (format) {
    case QImage::Format_RGBX64:
        format = QImage::Format_RGBA64;
        break;
    case QImage::Format_RGBX16FPx4:
        format = QImage::Format_RGBA16FPx4;
        break;
    case QImage::Format_RGBX32FPx4:
        format = QImage::Format_RGBA32FPx4;
        break;
    default:
        format = QImage::Format_ARGB32;
    }

    return format;
}

QImage DkImage::cropToImage(const QImage &src, const DkRotatingRect &rect, const QColor &fillColor)
{
    QTransform tForm;
    QPointF cImgSize;
    rect.getTransform(tForm, cImgSize);

    // illegal?
    if (cImgSize.x() < 0.5f || cImgSize.y() < 0.5f)
        return src;

    // If the rotation angle is a right angle we disable interpolation.
    // We can also use QImage::copy() to keep the format identical

    // FIXME: getAngle() is imprecise for tiny crops (1x1, 2x2 etc), so we need large epsilon
    // This works, but requires angle has limited precision (in degrees, 2 decimal places)
    const double epsilon = 1e-5;

    double radians = rect.getAngle();
    double rightAngle = radians / (CV_PI * 0.5);
    double error = std::abs(std::round(rightAngle) - rightAngle);
    bool rotated = error > epsilon;

    QRect cropRect = tForm.inverted().mapRect(QRectF{0.0, 0.0, cImgSize.x(), cImgSize.y()}).toRect();
    bool inscribed = src.rect().contains(cropRect);

    if (inscribed && !rotated) {
        return src.copy(cropRect);
    }

    // Add alpha channel only if we must
    QImage::Format outFormat = src.format();
    if (!inscribed && fillColor.alpha() < 255) {
        outFormat = alphaFormat(src);
    }

    // QPainter segfaults if the target is indexed
    if (outFormat == QImage::Format_Indexed8) {
        outFormat = QImage::Format_ARGB32;
    }

    const QSize imgSize{qRound(cImgSize.x()), qRound(cImgSize.y())};
    QImage img = DkImage::allocateLike(src, imgSize, outFormat);

    if (outFormat == QImage::Format_Mono || outFormat == QImage::Format_MonoLSB) {
        img.fill(fillColor.lightness() < 127 ? 0 : 1);
    } else {
        img.fill(fillColor);
    }

    QPainter painter(&img);
    painter.setWorldTransform(tForm);

    if (rotated) {
        painter.setRenderHints(QPainter::SmoothPixmapTransform);
    }

    painter.setCompositionMode(QPainter::CompositionMode_Source); // do not blend with fill color
    painter.drawImage(QPoint{}, src);

    return img;
}

QImage DkImage::attachImage(const QImage &img, const QImage &addition, Qt::Edge edge, bool fitSize)
{
    if (img.isNull() || addition.isNull()) {
        return {};
    }

    const bool horizontal = edge == Qt::LeftEdge || edge == Qt::RightEdge;

    QSize addSize = addition.size();
    if (fitSize) {
        const double factor = horizontal ? static_cast<double>(img.height()) / addSize.height()
                                         : static_cast<double>(img.width()) / addSize.width();
        const double length = std::round((horizontal ? addSize.width() : addSize.height()) * factor);
        if (length > std::numeric_limits<int>::max()) {
            qWarning() << "[attachImage] resized image is too large";
            return {};
        }
        const int newLength = std::max(1, static_cast<int>(length));
        addSize = horizontal ? QSize{newLength, img.height()} : QSize{img.width(), newLength};
    }

    const qint64 width = horizontal ? qint64{img.width()} + addSize.width() : std::max(img.width(), addSize.width());
    const qint64 height = horizontal ? std::max(img.height(), addSize.height())
                                     : qint64{img.height()} + addSize.height();
    if (std::max(width, height) > std::numeric_limits<int>::max()) {
        qWarning() << "[attachImage] joined image is too large";
        return {};
    }

    const bool hasGap = horizontal ? img.height() != addSize.height() : img.width() != addSize.width();
    const bool needsAlpha = hasGap || img.hasAlphaChannel() || alphaChannelUsed(addition);

    // Keep the format of the base image if it can represent both images
    QImage::Format format = img.format();
    const QPixelFormat::ColorModel colorModel = img.pixelFormat().colorModel();
    const bool keepGray = colorModel == QPixelFormat::Grayscale && addition.format() == format && !needsAlpha;
    const bool toRgb = colorModel != QPixelFormat::RGB && !keepGray;
    if (toRgb && format == QImage::Format_Grayscale16) {
        format = needsAlpha ? QImage::Format_RGBA64 : QImage::Format_RGBX64;
    } else if (toRgb) {
        format = needsAlpha ? QImage::Format_ARGB32 : QImage::Format_RGB32;
    } else if (needsAlpha) {
        format = alphaFormat(img);
    }

    // Untagged images are assumed to be sRGB. If gray or CMYK is converted to RGB, the profile of the
    // base image is no longer applicable. Also some profiles can only be used as source.
    QColorSpace colorSpace = img.colorSpace();
    bool useSRgb = !colorSpace.isValid() || (toRgb && colorModel != QPixelFormat::Indexed);
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    useSRgb = useSRgb || !colorSpace.isValidTarget();
#endif
    if (useSRgb) {
        colorSpace = QColorSpace::SRgb;
    }

    const auto convert = [&](QImage src) {
        if (!src.colorSpace().isValid()) {
            src.setColorSpace(QColorSpace::SRgb);
        }
        return src.colorSpace() == colorSpace ? src.convertToFormat(format)
                                              : convertToColorSpace(src, format, colorSpace);
    };

    const QImage base = convert(img);
    QImage add = convert(addition);
    if (base.isNull() || add.isNull()) {
        qWarning() << "[attachImage] could not convert images to" << format;
        return {};
    }

    if (add.size() != addSize) {
        const bool downsample = addSize.width() < add.width();
        add = resizeImage(add, addSize, 1.0, downsample ? ipl_area : ipl_cubic);
        if (add.size() != addSize || add.format() != format) {
            qWarning() << "[attachImage] could not resize image to" << addSize;
            return {};
        }
    }

    QImage joined = allocateLike(base, QSize{static_cast<int>(width), static_cast<int>(height)});
    if (joined.isNull()) {
        qWarning() << "[attachImage] could not allocate image" << width << height;
        return {};
    }
    if (hasGap) {
        joined.fill(Qt::transparent);
    }

    // All images have the same format, so copy pixels instead of painting them. This is lossless.
    const int pixelBytes = joined.depth() / 8;
    const auto copyTo = [&](const QImage &src, int x, int y) {
        for (int row = 0; row < src.height(); ++row) {
            memcpy(joined.scanLine(y + row) + static_cast<qsizetype>(x) * pixelBytes,
                   src.constScanLine(row),
                   static_cast<size_t>(src.width()) * pixelBytes);
        }
    };

    copyTo(base, edge == Qt::LeftEdge ? add.width() : 0, edge == Qt::TopEdge ? add.height() : 0);
    copyTo(add, edge == Qt::RightEdge ? base.width() : 0, edge == Qt::BottomEdge ? base.height() : 0);

    return joined;
}

#ifdef WITH_OPENCV

class DkHsvKernel : public DkKernelBase
{
    friend class DkKernelBase;

public:
    DkHsvKernel() = delete;
    Q_DISABLE_COPY(DkHsvKernel)
    DkHsvKernel(QImage &&img, float hue, float saturation, float brightness)
        : mImg(DkNativeImage::fromImage(std::move(img), DkNativeImage::map_anyrgb))
        , mHue(hue)
        , mSaturation(saturation)
        , mBrightness(brightness)
    {
    }
    ~DkHsvKernel() override = default;

protected:
    DkNativeImage mImg;
    const float mHue, mSaturation, mBrightness;

    // float for hsv->rgb avoids most division and has the precision we need for wide formats
    // this performs quite well, OpenCVs 8-bit hsv is only about 20% faster and only for
    // small images.
    static RgbFloat rgbToHsv(const RgbFloat &rgb)
    {
        auto [r, g, b] = rgb;
        const float cmax = std::max(r, std::max(g, b));
        const float cmin = std::min(r, std::min(g, b));
        const float delta = cmax - cmin;

        float h, s, v;
        v = cmax;

        if (delta > 0.0f) {
            const float invDelta = 1.0f / delta;
            if (r >= g && r >= b) {
                float t = (g - b) * invDelta;
                if (t < 0.0f) {
                    t += 6.0f;
                }
                h = t;
            } else if (g >= b) {
                h = ((b - r) * invDelta + 2.0f);
            } else {
                h = ((r - g) * invDelta + 4.0f);
            }
            h *= 60.0f;
            s = delta * (1.0f / cmax); // cmax > 0 here
        } else {
            h = 0.0f; // grayscale
            s = 0.0f;
        }
        return {h, s, v};
    }

    static RgbFloat hsvToRgb(const HsvFloat &hsv)
    {
        auto [h, s, v] = hsv;
        Q_ASSERT(h >= 0.0f && h <= 360.0f);
        Q_ASSERT(s >= 0.0f && s <= 1.0f);
        Q_ASSERT(v >= 0.0f && v <= 1.0f);

        const float invSectorSize = 1.0f / 60.0f;
        float hh = h * invSectorSize;
        int sector = (int)hh;
        float frac = hh - sector;

        float p = v * (1.0f - s);
        float q = v * (1.0f - s * frac);
        float t = v * (1.0f - s * (1.0f - frac));

        // clang-format off
        float r, g, b;
        switch (sector) {
        case 0:  r = v, g = t, b = p; break;
        case 1:  r = q, g = v, b = p; break;
        case 2:  r = p, g = v, b = t; break;
        case 3:  r = p, g = q, b = v; break;
        case 4:  r = t, g = p, b = v; break;
        default: r = v, g = p, b = q; break;
        }
        // clang-format on
        return {r, g, b};
    }

    template<typename Format>
    static bool kernel(const std::any &arg, const DkWorkRange &range)
    {
        using ChannelType = typename Format::ChannelType;

        auto &self = *(std::any_cast<DkHsvKernel *>(arg));
        auto &mat = self.mImg.mat();
        const float hueAdd = self.mHue; // [-180,180]
        const float satScale = self.mSaturation / 100.0 + 1.0; // [-100,100] => [0,2]
        const float valAdd = self.mBrightness / 100.0; // [-100,100] => [-1,1]

        forEachPixel<Format>(mat, range, [&](ChannelType *pixel) {
            auto [r, g, b, /* unused */ _a] = Format::loadFloat(pixel);

            auto [h, s, v] = rgbToHsv(RgbFloat{r, g, b}); // h:[0,360] s:[0,1] v:[0,1]

            h += hueAdd, s *= satScale, v += valAdd;

            if (h < 0.0f) {
                h += 360.0f;
            } else if (h > 360.0f) {
                h -= 360.0f;
            }
            s = qBound(0.0f, s, 1.0f);
            v = qBound(0.0f, v, 1.0f);

            auto rgb = hsvToRgb(HsvFloat{h, s, v});

            Format::store(pixel, rgb);
        });

        return true;
    }

    static constexpr int kCaps = cap_gray | cap_bgr | cap_rgb;
    static constexpr FmtList kFormats = listForKernelCaps(kCaps);
    static constexpr DispatchTable kTable = makeTable<DkHsvKernel>(kFormats);

public:
    bool run() override
    {
        return dispatch(kTable, kCaps, mImg.img().format(), this, {0, mImg.img().height()});
    }

    QImage result() const override
    {
        return mImg.img();
    }
};
#endif // WITH_OPENCV

std::optional<QImage> DkImage::hueSaturation(QImage &&img, float hue, float sat, float brightness)
{
    if (hue == 0 && sat == 0 && brightness == 0) {
        return std::nullopt;
    }

#ifdef WITH_OPENCV
    DkHsvKernel kernel{std::move(img), hue, sat, brightness};
    if (kernel.run()) {
        return kernel.result();
    }
#else
    Q_UNUSED(img)
#endif
    return std::nullopt;
}

#if WITH_OPENCV

static cv::Mat exposureLut(double exposure)
{
    Q_ASSERT(exposure != 0.0); // log(0) is undefined

    int maxVal = std::numeric_limits<unsigned short>::max();
    cv::Mat lut(1, maxVal + 1, CV_16UC1);
    auto *ptrLut = lut.ptr<unsigned short>();

    double smooth = 0.5;
    double cStops = std::log(exposure) / std::log(2.0);
    double range = cStops * 2.0;
    double linRange = std::pow(2.0, range);
    double x1 = (maxVal + 1.0) / linRange - 1.0;
    double y1 = x1 * exposure;
    double y2 = maxVal * (1.0 + (1.0 - smooth) * (exposure - 1.0));
    double sq3x = std::pow(x1 * x1 * maxVal, 1.0 / 3.0);
    double B = (y2 - y1 + exposure * (3.0 * x1 - 3.0 * sq3x)) / (maxVal + 2.0 * x1 - 3.0 * sq3x);
    double A = (exposure - B) * 3.0 * std::pow(x1 * x1, 1.0 / 3.0);
    double CC = y2 - A * std::pow(maxVal, 1.0 / 3.0) - B * maxVal;

    for (int i = 0; i < lut.cols; i++) {
        double val = i;
        double valE = 0.0;

        if (exposure < 1.0) {
            valE = val * std::exp(exposure / 10.0); // /10 - make it slower -> we go down till -20
        } else if (i < x1) {
            valE = val * exposure;
        } else {
            valE = A * std::pow(val, 1.0 / 3.0) + B * val + CC;
        }

        if (valE < 0)
            ptrLut[i] = 0;
        else if (valE > maxVal)
            ptrLut[i] = (unsigned short)maxVal;
        else
            ptrLut[i] = (unsigned short)qRound(valE);
    }
    return lut;
}

static cv::Mat gammaLut(double gamma)
{
    int maxVal = std::numeric_limits<unsigned short>::max();
    cv::Mat lut(1, maxVal + 1, CV_16UC1);
    auto *ptrLut = lut.ptr<unsigned short>();

    for (int i = 0; i < lut.cols; i++) {
        double val = gamma <= 0.0 ? 0.0 : std::pow((double)i / maxVal, 1.0 / gamma) * maxVal;
        ptrLut[i] = (unsigned short)qRound(val);
    }

    return lut;
}

static cv::Mat offsetLut(double offset)
{
    int maxVal = std::numeric_limits<unsigned short>::max();
    cv::Mat lut(1, maxVal + 1, CV_16UC1);
    auto *ptrLut = lut.ptr<unsigned short>();

    int k = offset * maxVal;
    for (int i = 0; i < lut.cols; i++) {
        ptrLut[i] = qBound(0, i + k, maxVal);
    }

    return lut;
}

static cv::Mat combineLuts(const cv::Mat &a, const cv::Mat &b)
{
    int maxVal = std::numeric_limits<unsigned short>::max();
    cv::Mat out(1, maxVal + 1, CV_16UC1);
    auto *ptrOut = out.ptr<unsigned short>();
    auto *ptrA = a.ptr<unsigned short>();
    auto *ptrB = b.ptr<unsigned short>();

    for (int i = 0; i < out.cols; i++) {
        ptrOut[i] = ptrB[ptrA[i]];
    }
    return out;
}

// kernel to apply a 16-bit LUT equally to all channels
class DkLutKernel : DkKernelBase
{
    friend class DkKernelBase; // needs visibility to kernel()
public:
    Q_DISABLE_COPY(DkLutKernel)
    DkLutKernel() = delete;
    DkLutKernel(QImage &&img, cv::Mat &lut)
        : mImg(DkNativeImage::fromImage(std::move(img), DkNativeImage::map_anyrgb))
        , mLut{lut}
    {
    }
    ~DkLutKernel() override = default;

protected:
    DkNativeImage mImg; // input/output
    const cv::Mat &mLut; // 16-bit lookup table

    template<typename Format>
    static bool kernel(const std::any &arg, const DkWorkRange &range)
    {
        using ChannelType = typename Format::ChannelType;

        constexpr int U16_Max = std::numeric_limits<uint16_t>::max();

        auto &self = *(std::any_cast<DkLutKernel *>(arg));
        auto &mat = self.mImg.mat();
        const auto &lut = self.mLut;

        Q_ASSERT(lut.rows == 1 && lut.cols == (U16_Max + 1) && lut.type() == CV_16UC1);

        const auto *lutPtr = lut.ptr<uint16_t>();

        // scale factor from src value to 16-bit
        constexpr int64_t srcScale = U16_Max / Format::Scale;

        forEachChannel<Format>(mat, range, [&](ChannelType &channel, int /* unused */) {
            int value = channel * srcScale; // uint16_t too small (HDR >1.0), promote to int
            value = qBound(0, value, U16_Max); // TODO: clipping solution for HDR (tonemap to [0,1] before LUT?)
            value = lutPtr[value];
            if constexpr (std::is_same_v<ChannelType, float>) {
                channel = value * (1.0f / srcScale); // fp math required (output [0.0,1.0])
            } else {
                channel = value / srcScale;
            }
        });

        return true;
    }

    static constexpr int kCaps = cap_gray | cap_rgb_invariant;
    static constexpr FmtList kFormats = listForKernelCaps(kCaps);
    static constexpr DispatchTable kTable = makeTable<DkLutKernel>(kFormats);

public:
    bool run() override
    {
        return dispatch(kTable, kCaps, mImg.img().format(), this, {0, mImg.img().height()});
    }

    QImage result() const override
    {
        return mImg.img();
    }
};
#endif // WITH_OPENCV

std::optional<QImage> DkImage::exposure(QImage &&img, double exposure, double offset, double gamma)
{
    if (exposure == 0.0 && offset == 0.0 && gamma == 1.0) {
        return std::nullopt;
    }

#ifdef WITH_OPENCV

    cv::Mat lut = offsetLut(offset);

    lut = combineLuts(lut, gammaLut(gamma));

    if (exposure != 0.0) {
        lut = combineLuts(lut, exposureLut(exposure));
    }

    DkLutKernel lutKernel{std::move(img), lut};
    if (lutKernel.run()) {
        return lutKernel.result();
    }
#else
    Q_UNUSED(img)
#endif // WITH_OPENCV

    return std::nullopt;
}

// blend two colors with the standard source-over operator
static QColor compositeOver(const QColor &dst, const QColor &src)
{
    float sa = src.alphaF();
    float da = dst.alphaF();
    float outA = sa + da * (1.0f - sa);
    if (outA == 0.0f) {
        return Qt::transparent;
    }

    float outR = (src.redF() * sa + dst.redF() * da * (1.0f - sa)) / outA;
    float outG = (src.greenF() * sa + dst.greenF() * da * (1.0f - sa)) / outA;
    float outB = (src.blueF() * sa + dst.blueF() * da * (1.0f - sa)) / outA;
    return QColor::fromRgbF(outR, outG, outB, outA);
}

QImage DkImage::bgColor(const QImage &src, const QColor &col)
{
    if (!DkImage::alphaChannelUsed(src)) {
        qWarning() << "[bgColor] no alpha channel or alpha channel is fully opaque";
        return src;
    }

    QImage::Format opaqueFormat = QImage::Format_Invalid;

    switch (src.format()) {
    case QImage::Format_Indexed8: {
        QList<QRgb> colorTable = src.colorTable();
        for (QRgb &rgba : colorTable) {
            if (qAlpha(rgba) != 255) {
                rgba = compositeOver(col, QColor::fromRgba(rgba)).rgba();
            }
        }
        QImage dst = src;
        dst.setColorTable(colorTable);
        return dst;
    }
    case QImage::Format_RGBA64:
    case QImage::Format_RGBA64_Premultiplied:
        opaqueFormat = QImage::Format_RGBX64;
        break;
    case QImage::Format_RGBA16FPx4:
    case QImage::Format_RGBA16FPx4_Premultiplied:
        opaqueFormat = QImage::Format_RGBX16FPx4;
        break;
    case QImage::Format_RGBA32FPx4:
    case QImage::Format_RGBA32FPx4_Premultiplied:
        opaqueFormat = QImage::Format_RGBX32FPx4;
        break;
    default:
        opaqueFormat = QImage::Format_RGB32;
    }

    QImage dst = DkImage::allocateLike(src, {}, opaqueFormat);
    dst.fill(col);

    QPainter p(&dst);
    p.drawImage(QPoint(0, 0), src);

    return dst;
}

QByteArray DkImage::extractImageFromDataStream(const QByteArray &ba,
                                               const QByteArray &beginSignature,
                                               const QByteArray &endSignature,
                                               bool debugOutput)
{
    int bIdx = ba.indexOf(beginSignature);

    if (bIdx == -1) {
        qDebug() << "[ExtractImage] could not locate" << beginSignature;
        return QByteArray();
    }

    int eIdx = ba.indexOf(endSignature, bIdx);

    if (eIdx == -1) {
        qDebug() << "[ExtractImage] could not locate" << endSignature;
        return QByteArray();
    }

    QByteArray bac = ba.mid(bIdx, eIdx + endSignature.size() - bIdx);

    if (debugOutput) {
        qDebug() << "extracting image from stream...";
        qDebug() << "cropping: [" << bIdx << eIdx << "]";
        qDebug() << "original size: " << ba.size() / 1024.0 << "KB" << "new size: " << bac.size() / 1024.0 << "KB"
                 << "difference:" << (ba.size() - bac.size()) / 1024 << "KB";
    }

    return bac;
}

bool DkImage::fixSamsungPanorama(QByteArray &ba)
{
    // this code is based on python code from bcyrill
    // see: https://gist.github.com/bcyrill/e59fda6c7ffe23c7c4b08a990804b269
    // it fixes SAMSUNG panorama images that are not standard conformant by adding an EOI marker to the QByteArray
    // see also: https://github.com/nomacs/nomacs/issues/254

    if (ba.size() < 8)
        return false;

    QByteArray trailer = ba.right(4);

    // is it a samsung panorama jpg?
    if (trailer != QByteArray("SEFT"))
        return false;

    // TODO saveify:
    int sefhPos = intFromByteArray(ba, ba.size() - 8) + 8;
    trailer = ba.right(sefhPos);

    // trailer starts with "SEFH"?
    if (trailer.left(4) != QByteArray("SEFH"))
        return false;

    int endPos = ba.size();
    int dirPos = endPos - sefhPos;

    int count = intFromByteArray(trailer, 8);

    int firstBlock = 0;
    bool isPano = false;

    for (int idx = 0; idx < count; idx++) {
        int e = 12 + 12 * idx;

        int noff = intFromByteArray(trailer, e + 4);
        int size = intFromByteArray(trailer, e + 8);

        if (firstBlock < noff)
            firstBlock = noff;

        QByteArray cdata = ba.mid(dirPos - noff, size);

        int eoff = intFromByteArray(cdata, 4);
        QString pi = cdata.mid(8, eoff);

        if (pi == "Panorama_Shot_Info")
            isPano = true;
    }

    if (!isPano)
        return false;

    int dataPos = dirPos - firstBlock;

    // ok, append the missing marker
    QByteArray nb;
    nb.append(ba.left(dataPos));
    nb.append(QByteArray("\xff\xd9"));
    nb.append(ba.right(dataPos));
    qDebug() << "SAMSUNG panorma fix: EOI marker injected";

    ba = nb;
    return true;
}

int DkImage::intFromByteArray(const QByteArray &ba, int pos)
{
    // TODO saveify:
    QByteArray tmp = ba.mid(pos, 4);
    const int *val = (const int *)(tmp.constData());

    return *val;
}

QColorSpace DkImage::targetColorSpace(const QWidget *widget)
{
    // TODO: add an "Auto" setting and use platform-specific APIs or wait for Qt to get one
    Q_UNUSED(widget)

    // This could be slow to read from disk so keep a cache
    static int targetId = 0;
    static QColorSpace colorSpace;

    const auto &dpy = DkSettingsManager::param().display();

    if (targetId != dpy.targetColorSpace) {
        targetId = dpy.targetColorSpace;
        colorSpace = profileForId(targetId);
    }

    return colorSpace;
}

QColorSpace DkImage::loadIccProfile(const QString &filePath)
{
    if (filePath.isEmpty()) {
        qWarning() << "[loadIccProfile] empty file path";
        return {};
    }

    QFile profile(filePath);
    if (!profile.open(QFile::ReadOnly)) {
        qWarning() << "[loadIccProfile] open failed" << profile.error() << profile.errorString() << filePath;
        return {};
    }

    auto colorSpace = QColorSpace::fromIccProfile(profile.readAll());
    if (!colorSpace.isValid()) {
        qWarning() << "[loadIccProfile] invalid color profile" << filePath;
    }
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    else if (!colorSpace.isValidTarget()) {
        qWarning() << "[loadIccProfile] unsupported for output" << filePath;
    }
#endif

    return colorSpace;
}

QColorSpace DkImage::profileForId(int id)
{
    QColorSpace colorSpace;
    if (id >= 0 && id < 100) {
        const auto profiles = builtinProfiles();
        auto it = std::find_if(profiles.begin(), profiles.end(), [id](auto &pair) {
            return pair.first == id;
        });
        if (it != profiles.end()) {
            colorSpace = it->second;
        }
    } else if (id < 1000) {
        int iccIndex = id - 100;
        colorSpace = loadIccProfile(DkSettingsManager::param().display().iccProfiles.value(iccIndex));
    }
    return colorSpace;
}

QVector<std::pair<int, QColorSpace>> DkImage::builtinProfiles()
{
    QColorSpace unmanaged{};
    unmanaged.setDescription(QObject::tr("Unmanaged"));

    // sRGB with true gamma as most displays do not implement sRGB transfer function
    QColorSpace srgbGamma22{QColorSpace::Primaries::SRgb, QColorSpace::TransferFunction::Gamma, 2.2f};
    srgbGamma22.setDescription("sRGB (Gamma 2.2)");

    return {{0, unmanaged},
            {QColorSpace::SRgb, QColorSpace{QColorSpace::SRgb}},
            {50, srgbGamma22},
            {QColorSpace::DisplayP3, QColorSpace{QColorSpace::DisplayP3}},
            {QColorSpace::AdobeRgb, QColorSpace{QColorSpace::AdobeRgb}}};
}

QImage::Format DkImage::renderFormat(QImage::Format imageFormat)
{
    QImage::Format format = imageFormat;
    switch (imageFormat) {
    case QImage::Format_RGB32:
    case QImage::Format_ARGB32:
    case QImage::Format_RGBX32FPx4:
    case QImage::Format_RGBA32FPx4:
    case QImage::Format_RGBX64:
    case QImage::Format_RGBA64:
    case QImage::Format_Grayscale8:
    case QImage::Format_Grayscale16:
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    case QImage::Format_CMYK8888:
#endif
        // native formats for colorspace conversion - see: QImage::colorTransformed
        // premultiplied formats excluded since it saves some processing when color converting
        break;
    case QImage::Format_Mono:
    case QImage::Format_MonoLSB:
        format = QImage::Format_Grayscale8;
        break;
    case QImage::Format_Indexed8:
    case QImage::Format_ARGB8565_Premultiplied:
    case QImage::Format_ARGB6666_Premultiplied:
    case QImage::Format_ARGB8555_Premultiplied:
    case QImage::Format_ARGB4444_Premultiplied:
    case QImage::Format_RGBA8888:
    case QImage::Format_RGBA8888_Premultiplied:
    case QImage::Format_RGB16:
    case QImage::Format_RGB444:
    case QImage::Format_RGB555:
    case QImage::Format_RGB666:
    case QImage::Format_RGB888:
    case QImage::Format_BGR888:
    case QImage::Format_RGBX8888:
    case QImage::Format_Alpha8:
    case QImage::Format_ARGB32_Premultiplied:
        format = QImage::Format_ARGB32;
        break;
    case QImage::Format_BGR30:
    case QImage::Format_RGB30:
        format = QImage::Format_RGBX64;
        break;
    case QImage::Format_A2BGR30_Premultiplied:
    case QImage::Format_A2RGB30_Premultiplied:
    case QImage::Format_RGBA64_Premultiplied:
        format = QImage::Format_RGBA64;
        break;
    case QImage::Format_RGBX16FPx4:
    case QImage::Format_RGBA16FPx4:
    case QImage::Format_RGBA16FPx4_Premultiplied:
    case QImage::Format_RGBA32FPx4_Premultiplied:
        format = QImage::Format_RGBA32FPx4;
        break;
    case QImage::Format_Invalid:
    case QImage::NImageFormats:
        Q_UNREACHABLE();
        break;
    }
    return format;
}

QImage DkImage::convertToColorSpaceInPlace(const QWidget *target, QImage &img)
{
    return convertToColorSpaceInPlace(targetColorSpace(target), img);
}

QImage DkImage::convertToColorSpaceInPlace(const QColorSpace &target, QImage &img)
{
    if (target == QColorSpace{}) {
        return img; // colorspace conversion is disabled
    }
#if QT_VERSION < QT_VERSION_CHECK(6, 8, 0)
    if (!target.isValid()) {
#else
    if (!target.isValidTarget()) {
#endif
        qWarning() << "[convertToColorSpace] invalid target" << target;
        return img;
    }

    QColorSpace source = img.colorSpace();
    if (!source.isValid()) {
        qWarning() << "[convertToColorSpace] invalid source" << source;
    }

#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    // The output pixel format must have the same color model,
    // otherwise grayscale and cmyk will not always be correct
    if (target.colorModel() == QColorSpace::ColorModel::Rgb //
        && img.pixelFormat().colorModel() != QPixelFormat::ColorModel::RGB) {
        return img.convertedToColorSpace(target, targetFormat());
    }
#endif

    img.convertToColorSpace(target);

    return img;
}

QPixmap DkImage::colorizePixmap(const QPixmap &icon, const QColor &col, float opacity)
{
    if (icon.isNull())
        return icon;

    QPixmap glow = icon.copy();
    QPixmap sGlow = glow.copy();
    sGlow.fill(col);

    QPainter painter(&glow);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.setCompositionMode(QPainter::CompositionMode_SourceIn); // check if this is the right composition mode
    painter.setOpacity(opacity);
    painter.drawPixmap(glow.rect(), sGlow);

    return glow;
}

QPixmap DkImage::loadIcon(const QString &filePath, const QSize &size, const QColor &col)
{
    if (filePath.isEmpty())
        return QPixmap();

    QSize s = size * DkSettingsManager::param().dpiScaleFactor();
    if (size.isEmpty()) {
        int eis = DkSettingsManager::param().effectiveIconSize();
        s = QSize(eis, eis);
    }

    QPixmap icon = loadFromSvg(filePath, s);

    QColor c = (col.isValid()) ? col : DkSettingsManager::param().display().iconColor;

    if (c.alpha() != 0)
        icon = colorizePixmap(icon, c);

    return icon;
}

QPixmap DkImage::loadIcon(const QString &filePath, const QColor &col, const QSize &size)
{
    QSize is = size;

    if (is.isNull()) {
        int s = DkSettingsManager::param().effectiveIconSize();
        is = QSize(s, s);
    }

    QPixmap icon = loadFromSvg(filePath, is);
    icon = colorizePixmap(icon, col);

    return icon;
}

QPixmap DkImage::loadFromSvg(const QString &filePath, const QSize &size)
{
    QSharedPointer<QSvgRenderer> svg(new QSvgRenderer(filePath));

    QPixmap pm(size);
    pm.fill(QColor(0, 0, 0, 0)); // clear background

    QPainter p(&pm);
    svg->render(&p);

    return pm;
}

class DkSvgIconEngine : public QIconEngine
{
public:
    DkSvgIconEngine(const QString &filePath, const QColor &color)
        : mColor(color)
    {
        static_assert(QIcon::State::Off + QIcon::State::On == 1);
        mFiles.resize(2); // On/Off state only; 0 or 1
        mFiles[QIcon::State::Off] = filePath;
    }

private:
    DkSvgIconEngine() = default;

    QString iconName() override
    {
        // return the default icon file path via QIcon::name()
        return mFiles[QIcon::State::Off];
    }

    void addFile(const QString &fileName, const QSize &size, QIcon::Mode mode, QIcon::State state) override
    {
        Q_UNUSED(size) // not supported; we always render the requested size
        Q_UNUSED(mode) // not supported; modes besides normal are automagically generated
        mFiles[state & 1] = fileName;
    }

    void paint(QPainter *painter, const QRect &bounds, QIcon::Mode mode, QIcon::State state) override
    {
        QPixmap pix = pixmap(bounds.size(), mode, state);
        painter->drawPixmap(bounds, pix);
    }

    QPixmap pixmap(const QSize &size, QIcon::Mode mode, QIcon::State state) override
    {
        //  we don't support these modes yet, so don't render or cache them
        if (mode == QIcon::Mode::Active || mode == QIcon::Mode::Selected)
            mode = QIcon::Mode::Normal;

        // we could have two svg files via addFile, select the right one
        // if we don't have the requested file, fallback to normal/off (the default)
        QString filePath = mFiles[state & 1];
        if (filePath.isEmpty())
            filePath = mFiles[QIcon::State::Off];
        if (filePath.isEmpty())
            return {};

        QColor color = mColor;
        if (!mColor.isValid())
            color = DkSettingsManager::param().display().iconColor;
        if (mode == QIcon::Mode::Disabled)
            color = Qt::gray; // TODO: pull from theme

        QString key = QStringLiteral("icon.%1.%2.%3.%4.%5.%6")
                          .arg(filePath)
                          .arg(color.name())
                          .arg(size.width())
                          .arg(size.height())
                          .arg(mode)
                          .arg(state);

        QPixmap pix;
        if (QPixmapCache::find(key, &pix))
            return pix;

        pix = QPixmap(size);
        pix.fill(Qt::transparent);

        {
            QPainter painter(&pix);
            QSvgRenderer(filePath).render(&painter, pix.rect());

            painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
            painter.fillRect(pix.rect(), color);
        }

        QPixmapCache::insert(key, pix);

        // qDebug() << "rendered" << mode << state << size << pix << filePath;
        return pix;
    }

    QIconEngine *clone() const override
    {
        auto *copy = new DkSvgIconEngine;
        copy->mFiles = mFiles;
        copy->mColor = mColor;
        return copy;
    }

    QStringList mFiles;

    QColor mColor;
};

QIcon DkImage::loadIcon(const QString &filePath, const QColor &color)
{
    return QIcon(new DkSvgIconEngine(filePath, color));
}

#ifdef WITH_OPENCV

cv::Mat DkImage::qImage2Mat(const QImage &img)
{
    return DkNativeImage::fromConstImage(img, DkNativeImage::map_bgr).constMat().clone();
}

QImage DkImage::mat2QImage(cv::Mat mat, const QImage &srcImg)
{
    return DkNativeImage::fromMat(mat, srcImg, DkNativeImage::map_bgr).img().copy();
}

void DkImage::logPolar(const cv::Mat &src,
                       cv::Mat &dst,
                       cv::Point2d center,
                       double scaleLog,
                       double angle,
                       double scale)
{
    cv::Mat mapx, mapy;

    cv::Size ssize, dsize;
    ssize = src.size();
    dsize = dst.size();

    mapx = cv::Mat(dsize.height, dsize.width, CV_32F);
    mapy = cv::Mat(dsize.height, dsize.width, CV_32F);

    double xDist = dst.cols - center.x;
    double yDist = dst.rows - center.y;

    double radius = std::sqrt(xDist * xDist + yDist * yDist);

    scale *= src.cols / std::log(radius / scaleLog + 1.0);

    int x, y;
    cv::Mat bufx, bufy, bufp, bufa;
    double ascale = ssize.height / (2 * CV_PI);
    cv::AutoBuffer<float> _buf(4 * dsize.width);
    float *buf = _buf;

    bufx = cv::Mat(1, dsize.width, CV_32F, buf);
    bufy = cv::Mat(1, dsize.width, CV_32F, buf + dsize.width);
    bufp = cv::Mat(1, dsize.width, CV_32F, buf + dsize.width * 2);
    bufa = cv::Mat(1, dsize.width, CV_32F, buf + dsize.width * 3);

    for (x = 0; x < dsize.width; x++)
        bufx.ptr<float>()[x] = (float)(x - center.x);

    for (y = 0; y < dsize.height; y++) {
        auto *mx = mapx.ptr<float>(y);
        auto *my = mapy.ptr<float>(y);

        for (x = 0; x < dsize.width; x++)
            bufy.ptr<float>()[x] = (float)(y - center.y);

        cv::cartToPolar(bufx, bufy, bufp, bufa);

        for (x = 0; x < dsize.width; x++) {
            bufp.ptr<float>()[x] /= (float)scaleLog;
            bufp.ptr<float>()[x] += 1.0f;
        }

        cv::log(bufp, bufp);

        for (x = 0; x < dsize.width; x++) {
            double rho = bufp.ptr<float>()[x] * scale;
            double phi = bufa.ptr<float>()[x] + angle;

            if (phi < 0)
                phi += 2 * CV_PI;
            else if (phi > 2 * CV_PI)
                phi -= 2 * CV_PI;

            phi *= ascale;

            // qDebug() << "phi: " << bufa.data.fl[x];

            mx[x] = (float)rho;
            my[x] = (float)phi;
        }
    }

    cv::remap(src, dst, mapx, mapy, cv::INTER_AREA, cv::BORDER_REPLICATE);
}

QImage DkImage::tinyPlanet(const QImage &img, double scaleLog, double angle, const QSize &size, bool invert)
{
    QTransform rotationMatrix;
    rotationMatrix.rotate((invert) ? (double)-90 : (double)90);
    QImage tmp = img.transformed(rotationMatrix);

    tmp = tmp.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);

    auto native = DkNativeImage::fromImage(std::move(tmp));
    auto &input = native.constMat();
    auto &output = native.mat();
    logPolar(input, output, cv::Point2d{input.cols * 0.5, input.rows * 0.5}, scaleLog, angle);
    return native.img();
}

#endif

std::optional<QImage> DkImage::gaussianBlur(QImage &&img, float sigma)
{
    if (sigma <= 0.0f) {
        return std::nullopt; // kernel would be 1x1 => no-op
    }

#ifdef WITH_OPENCV
    auto native = DkNativeImage::fromImage(std::move(img));
    cv::GaussianBlur(native.constMat(), native.mat(), cv::Size{}, sigma);
    return native.img();
#else
    Q_UNUSED(img);
    Q_UNUSED(sigma);
#endif
    return std::nullopt;
}

std::optional<QImage> DkImage::unsharpMask(QImage &&img, float sigma, float weight)
{
    if (sigma <= 0.0f) {
        return std::nullopt; // kernel would be 1x1 => no-op
    }

#ifdef WITH_OPENCV
    auto native = DkNativeImage::fromImage(std::move(img));
    cv::Mat blurred;
    cv::GaussianBlur(native.constMat(), blurred, cv::Size{}, sigma);
    cv::addWeighted(native.constMat(), weight, blurred, 1.0f - weight, 0.0, native.mat());
    return native.img();
#else
    Q_UNUSED(img);
    Q_UNUSED(sigma);
    Q_UNUSED(weight);
#endif
    return std::nullopt;
}

bool DkImage::isResizeDownsampling(const QSize &srcSize, int dstSize, ScaleConstraint constraint)
{
    switch (constraint) {
    case ScaleConstraint::longest_side:
        return qMax(srcSize.width(), srcSize.height()) >= dstSize;
    case ScaleConstraint::shortest_side:
        return qMin(srcSize.width(), srcSize.height()) >= dstSize;
    case ScaleConstraint::width:
        return srcSize.width() >= dstSize;
    case ScaleConstraint::height:
        return srcSize.height() >= dstSize;
    }
    Q_UNREACHABLE();
}

QImage DkImage::createThumb(const QImage &image, int maxSize, ScaleConstraint constraint)
{
    if (image.isNull())
        return image;

    maxSize = maxSize == -1 ? DkSettingsManager::param().resources().maxThumbSize : maxSize;
    int imgW = image.width();
    int imgH = image.height();

    if (imgW <= maxSize && imgH <= maxSize) {
        QImage thumb = image;
        thumb.convertToColorSpace(QColorSpace{QColorSpace::SRgb}); // FIXME: DkImage::defaultColorSpace
        return thumb;
    }

    int heightForMaxWidth = maxSize * imgH / imgW; // height if imgW == maxSize
    int widthForMaxHeight = maxSize * imgW / imgH; // width if imgH == maxSize

    bool wide = imgW > imgH;
    imgW = maxSize;
    imgH = maxSize;

    switch (constraint) {
    case ScaleConstraint::longest_side:
        if (wide)
            imgH = heightForMaxWidth;
        else
            imgW = widthForMaxHeight;
        break;
    case ScaleConstraint::shortest_side:
        if (wide)
            imgW = widthForMaxHeight;
        else
            imgH = heightForMaxWidth;
        break;
    case ScaleConstraint::width:
        imgH = heightForMaxWidth;
        break;
    case ScaleConstraint::height:
        imgW = widthForMaxHeight;
        break;
    default:
        Q_UNREACHABLE();
    }

    QImage thumb;

#ifdef WITH_OPENCV
    if (DkSettingsManager::param().display().highQualityThumbs) {
        try {
            const auto srcImg = DkNativeImage::fromConstImage(image);
            auto dstImg = srcImg.allocateLike(QSize{imgW, imgH});
            cv::resize(srcImg.constMat(), dstImg.mat(), cv::Size(imgW, imgH), 0, 0, cv::INTER_AREA);
            thumb = dstImg.img();
        } catch (...) {
            qWarning() << "[createThumb] exception while resizing";
        }
    }
#endif

    if (thumb.isNull()) {
        // fast downscaling
        thumb = image.scaled(QSize{imgW * 2, imgH * 2}, Qt::IgnoreAspectRatio, Qt::FastTransformation);
        thumb = thumb.scaled(QSize{imgW, imgH}, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    }

    thumb.convertToColorSpace(QColorSpace{QColorSpace::SRgb}); // FIXME: DkImage::defaultColorSpace

    return thumb;
}

template<typename ChannelType>
static void unpremultiplyKernel(const DkWorkRange &range, uchar *bits, int w, size_t bytesPerLine)
{
    for (int row = range.begin; row < range.end; ++row) {
        auto *pixel = reinterpret_cast<ChannelType *>(bits + row * bytesPerLine);
        for (int col = 0; col < w; col++, pixel += 4) {
            if constexpr (std::is_same_v<uint8_t, ChannelType>) {
                static_assert(sizeof(QRgb) == 4);
                auto *rgb = reinterpret_cast<QRgb *>(pixel);
                *rgb = qUnpremultiply(*rgb);
            } else if constexpr (std::is_same_v<uint16_t, ChannelType>) {
                static_assert(sizeof(QRgba64) == 8);
                auto *rgb = reinterpret_cast<QRgba64 *>(pixel);
                *rgb = qUnpremultiply(*rgb);
            } else if constexpr (std::is_same_v<qfloat16, ChannelType>) {
                static_assert(sizeof(qfloat16) == 2);
                float r = pixel[0], g = pixel[1], b = pixel[2], a = pixel[3];
                if (a == 1.0f) {
                    continue;
                } else if (a == 0) {
                    r = 0, g = 0, b = 0;
                } else {
                    float invAlpha = 1.0f / a;
                    r *= invAlpha, g *= invAlpha, b *= invAlpha;
                }
                pixel[0] = qfloat16(r), pixel[1] = qfloat16(g), pixel[2] = qfloat16(b);
            } else if constexpr (std::is_same_v<float, ChannelType>) {
                ChannelType r = pixel[0], g = pixel[1], b = pixel[2], a = pixel[3];
                if (a == 1.0f) {
                    continue;
                } else if (a == 0) {
                    r = 0, g = 0, b = 0;
                } else {
                    float invAlpha = 1.0f / a;
                    r *= invAlpha, g *= invAlpha, b *= invAlpha;
                }
                pixel[0] = r, pixel[1] = g, pixel[2] = b;
            } else {
                throw "unsupported type";
            }
        }
    }
}

void DkImage::unpremultiply(QImage &img)
{
    void (*kernel)(const DkWorkRange &, uchar *, int, size_t) = nullptr;

    QImage::Format newFormat;
    switch (img.format()) {
    case QImage::Format_ARGB32_Premultiplied:
        kernel = &unpremultiplyKernel<uint8_t>;
        newFormat = QImage::Format_ARGB32;
        break;
    case QImage::Format_RGBA8888_Premultiplied:
        kernel = &unpremultiplyKernel<uint8_t>;
        newFormat = QImage::Format_RGBA8888;
        break;
    case QImage::Format::Format_RGBA64_Premultiplied:
        kernel = &unpremultiplyKernel<uint16_t>;
        newFormat = QImage::Format_RGBA64;
        break;
    case QImage::Format::Format_RGBA16FPx4_Premultiplied:
        kernel = &unpremultiplyKernel<qfloat16>;
        newFormat = QImage::Format_RGBA16FPx4;
        break;
    case QImage::Format_RGBA32FPx4_Premultiplied:
        kernel = &unpremultiplyKernel<float>;
        newFormat = QImage::Format_RGBA32FPx4;
        break;
    default:
        // Rotation can produce packed premultiplied formats with no straight counterpart.
        if (img.pixelFormat().premultiplied() == QPixelFormat::Premultiplied) {
            img.convertTo(QImage::Format_ARGB32);
        }
        return;
    }

    Q_ASSERT(kernel);

    uchar *bits = img.bits();
    auto slices = DkWorkRange{0, img.height()}.partition();
    QtConcurrent::blockingMap(slices, [&](const DkWorkRange &slice) {
        kernel(slice, bits, img.width(), img.bytesPerLine());
    });

    img.reinterpretAsFormat(newFormat);
}

#ifdef WITH_OPENCV

class DkHistogramKernel : public DkKernelBase
{
    friend class DkKernelBase;

public:
    DkHistogramKernel() = delete;
    ~DkHistogramKernel() override = default;

    DkHistogramKernel(const QImage &img)
        : mImg(DkNativeImage::fromConstImage(img))
    {
    }

protected:
    const DkNativeImage mImg;
    std::any mHistogram;

    template<typename Format>
    static bool kernel(const std::any &arg, const DkWorkRange &range)
    {
        Q_UNUSED(range)
        auto &self = *(std::any_cast<DkHistogramKernel *>(arg));
        self.mHistogram = histogramThreaded<Format>(self.mImg.constMat());
        return true;
    }

    static constexpr int kCaps = cap_gray | cap_rgb_invariant | cap_serial;
    static constexpr FmtList kFmts = listForKernelCaps(kCaps);
    static constexpr DispatchTable kTable = makeTable<DkHistogramKernel>(kFmts);

public:
    bool run() override
    {
        return dispatch(kTable, kCaps, mImg.img().format(), this, {0, mImg.img().height()});
    }

    QImage result() const override
    {
        return {};
    }

    std::any histogram() const
    {
        return mHistogram;
    }

    QImage::Format nativeFormat() const // format after native image conversion
    {
        return mImg.img().format();
    }
};

class DkHistogramRender : public DkKernelBase
{
    friend class DkKernelBase;

public:
    DkHistogramRender() = delete;
    ~DkHistogramRender() override = default;

    DkHistogramRender(const DkHistogramEngine &hist, QImage &img, float zoom, bool showStats, bool logScale)
        : mHist(hist)
        , mImg(img)
        , mZoom(zoom)
        , mShowStats(showStats)
        , mLogScale(logScale)
    {
    }

protected:
    const DkHistogramEngine &mHist;
    QImage &mImg;
    const float mZoom;
    const bool mShowStats;
    const bool mLogScale;

    // use R,G,B colors that are easier on the eyes and also
    // produce better C,M,Y colors with good contrast
    static constexpr std::array<QRgb, 3> kChannelColors = {
        qRgb(255, 82, 82), // red softened for dark mode
        qRgb(102, 187, 106), // emerald/light green
        qRgb(122, 139, 255) // purple-ish blue
    };

    static constexpr std::array<int, 3> kBgrOrder{2, 1, 0};

    template<typename ChannelType>
    static bool render(DkHistogramRender &self, ImgType imgType, int imgChannels)
    {
        const Histogram<ChannelType> &h = std::any_cast<Histogram<ChannelType>>(self.mHist.mData);
        if (h.numPixels <= 0) {
            return false; // possible; all pixels could be fully transparent
        }

        const int maxCount = h.maxCount();
        Q_ASSERT(maxCount > 0); // must be true if numPixels > 0

        QImage &img = self.mImg;
        const bool showStats = self.mShowStats;
        const float zoom = self.mZoom;
        const bool logScale = self.mLogScale;

        const float dpr = img.devicePixelRatio();
        const int imgHeight = img.height();
        const int imgWidth = img.width();

        const int numChannels = qMin(3, imgChannels);
        const int numBins = h.kNumBins;
        const int numTicks = 4;

        // the left/right/bottom margin is the offset to center bargraph horizontally
        // there is no top margin so peak is easier to see
        const float margin = (imgWidth / dpr - numBins) / 2.0;

        QPainter painter(&img);

        int statsHeight = 0; // computed from text document
        if (showStats) {
            double blackPct = h.numBlack * 100.0 / h.numPixels;
            double whitePct = h.numWhite * 100.0 / h.numPixels;
            double goodPct = (h.numPixels - h.numBlack - h.numWhite) * 100.0 / h.numPixels;

            // percent of bins with zero sample count (across channels) == bands/gaps in histogram
            double levelPct = (numBins - h.numEmptyLevels()) * 100.0 / numBins;

            static constexpr QStringView styleSheet =
                uR"(table,td,tr { border-collapse: collapse; }
                    table { margin:0px; padding:0px; }
                    td { margin:1px; padding:0px; font-size: %1px; font-family:"%2"; color:"%3"; })";

            QString html = QStringLiteral(
                R"(<table width="100%">
                <tr>
                    <td>Min:</td> <td>%1</td>
                    <td>Blk:</td> <td>%3%</td>
                    <td>OK:</td>  <td>%5%</td>
                </tr>
                <tr>
                    <td>Max:</td> <td>%2</td>
                    <td>Wht:</td> <td>%4%</td>
                    <td>Lvl:</td> <td>%6%</td>
                </tr>
                </table>)");

            if constexpr (std::is_floating_point_v<ChannelType>) {
                html = html.arg(h.globalMin(), 0, 'f', 2, ' ') //
                           .arg(h.globalMax(), 0, 'f', 2, ' ');
            } else {
                html = html.arg(h.globalMin()) //
                           .arg(h.globalMax());
            }

            html = html.arg(blackPct, 0, 'f', 2, ' ')
                       .arg(whitePct, 0, 'f', 2, ' ')
                       .arg(goodPct, 0, 'f', 1, ' ')
                       .arg(levelPct, 0, 'f', 1, ' ');

            QTextDocument doc;
            doc.setTextWidth(img.width() / dpr);
            doc.setDocumentMargin(0);

            // monospace font to reduce jitter
            QString systemMono = QFontDatabase::systemFont(QFontDatabase::FixedFont).family();
            QString fontColor = DkSettingsManager::param().display().hudFgdColor.name(QColor::HexArgb);

            QString style = styleSheet.toString()
                                .arg(13) // font pixel size
                                .arg(systemMono)
                                .arg(fontColor);
            doc.setDefaultStyleSheet(style);

            doc.setHtml(html);
            statsHeight = doc.size().height() + margin;

            painter.save();
            painter.translate(margin, imgHeight / dpr - statsHeight + margin / 2);
            doc.drawContents(&painter);
            painter.restore();
        }

        const int histHeight = showStats ? imgHeight / dpr - statsHeight : imgHeight / dpr - margin;
        const float y0 = histHeight; // bottom of bars
        const float yScale = logScale ? float(histHeight) / std::log(static_cast<float>(maxCount)) * zoom
                                      : float(histHeight) / maxCount * zoom;

        QList<QLineF> tickMarks;
        tickMarks.reserve(numTicks);
        for (int i = 0; i < numTicks; ++i) {
            int count = (maxCount * (i + 1)) / (numTicks + 1);
            float y1;
            if (logScale) {
                y1 = y0 - (std::log(static_cast<float>(count)) * yScale);
            } else {
                y1 = y0 - (count * yScale);
            }
            tickMarks.append(QLineF{1.0, y1, imgWidth - 1.0, y1});
        }

        QPen tickPen(DkSettingsManager::param().display().hudFgdColor);
        tickPen.setWidthF(1.0 / dpr);
        painter.setPen(tickPen);
        painter.setOpacity(0.20);
        painter.drawLines(tickMarks);
        painter.setOpacity(1.0);

        if (imgType != ImgType::gray) {
            painter.setCompositionMode(QPainter::CompositionMode_Screen);
        }

        QList<QLineF> lines;
        lines.reserve(numBins);

        for (int i = 0; i < numChannels; ++i) {
            int channel = i;
            if (imgType == ImgType::bgr) { // swap rgb=>bgr
                channel = kBgrOrder[channel];
            }

            if (imgType == ImgType::gray) {
                painter.setPen(qRgb(240, 240, 240));
            } else {
                painter.setPen(kChannelColors[i]);
            }

            lines.clear();
            for (int bin = 0; bin < numBins; ++bin) {
                float x0 = margin + bin;
                int count = h.bins[channel][bin];
                if (count == 0) {
                    continue;
                }
                float y1;
                if (logScale) {
                    y1 = y0 - (std::log(static_cast<float>(count)) * yScale);
                } else {
                    y1 = y0 - (count * yScale);
                }
                lines.append(QLineF{x0, y0, x0, y1});
            }
            painter.drawLines(lines);
        }

        painter.end();

        return true;
    }

    template<typename Format>
    static bool kernel(const std::any &arg, const DkWorkRange &range)
    {
        Q_UNUSED(range)
        using ChannelType = typename Format::ChannelType;

        auto &self = *(std::any_cast<DkHistogramRender *>(arg));
        return render<ChannelType>(self, Format::Type, Format::Channels);
    }

    static constexpr int kCaps = cap_gray | cap_rgb | cap_bgr | cap_serial;
    static constexpr FmtList kFmts = listForKernelCaps(kCaps);
    static constexpr DispatchTable kTable = makeTable<DkHistogramRender>(kFmts);

public:
    bool run() override
    {
        return dispatch(kTable, kCaps, mHist.mFormat, this, {});
    }

    QImage result() const override
    {
        return {}; // unused
    }
};

#endif // WITH_OPENCV

bool DkHistogramEngine::compute(const QImage &image)
{
#ifdef WITH_OPENCV
    mFormat = {};
    mData.reset();

    DkHistogramKernel kernel{image};
    if (kernel.run()) {
        mFormat = kernel.nativeFormat();
        mData = kernel.histogram();
        return true;
    }
#endif
    return false;
}

void nmc::DkHistogramEngine::render(QImage &img, float zoom, bool showStats, bool logScale) const
{
#ifdef WITH_OPENCV
    Q_ASSERT(mData.has_value());

    DkHistogramRender kernel{*this, img, zoom, showStats, logScale};
    (void)kernel.run();
#endif
}

// DkImageStorage --------------------------------------------------------------------
DkImageStorage::DkImageStorage()
{
    connect(&mWorker, &QFutureWatcher<QImage>::finished, this, &DkImageStorage::workerFinished);

    connect(DkActionManager::instance().action(DkActionManager::view_anti_aliasing),
            &QAction::toggled,
            this,
            &DkImageStorage::antiAliasingChanged);
}

DkImageStorage::~DkImageStorage()
{
    // If we destruct while a worker is active, and then immediately construct a new one,
    // workers may pile up in the thread pool.
    if (mWorkerPending) {
        qWarning() << "[ImageStorage] destructing with active worker";
    }
}

bool DkImageStorage::alphaChannelUsed()
{
    if (mAlphaState == alpha_unknown) {
        mAlphaState = DkImage::alphaChannelUsed(mOriginal) ? alpha_used : alpha_unused;
    }

    return mAlphaState == alpha_used;
}

void DkImageStorage::setImage(const QImage &img)
{
    mOriginal = img;
    mScaled = {};
    mAlphaState = alpha_unknown;

    cancelWorker();
}

void DkImageStorage::antiAliasingChanged(bool antiAliasing)
{
    DkSettingsManager::param().display().antiAliasing = antiAliasing;
    if (!antiAliasing) {
        mScaled = {};
        cancelWorker();
    }

    emit infoSignal((antiAliasing) ? tr("Anti Aliasing Enabled") : tr("Anti Aliasing Disabled"));
    emit imageUpdated();
}

QImage DkImageStorage::downsampled(const QSize &size, const QWidget *target, int options) &
{
    if (size.isEmpty() //
        || mOriginal.isNull() //
        || mOriginal.size().width() <= size.width() // scale factor >= 1 always handled by QPainter
    ) {
        return mOriginal;
    }

    bool antialias = DkSettingsManager::param().display().antiAliasing;

    ScaleFilter filter = antialias ? ScaleFilter::area : ScaleFilter::nearest;
    QColorSpace colorSpace = DkImage::targetColorSpace(target);
    QImage::Format format = DkImage::targetFormat();

    if (mScaled.image.size() == size && mScaled.filter == filter && mScaled.colorSpace == colorSpace
        && mScaled.image.format() == format) {
        return mScaled.image;
    }

    if (options & process_sync) {
        cancelWorker();
        if (options & process_fallback) {
            filter = ScaleFilter::nearest;
        }
        mScaled = scaleImage(mOriginal, size, filter, colorSpace, format);
        return mScaled.image;
    }

    if (mWorkerPending) {
        return mOriginal;
    }

    mScaled = {};
    mDiscardResult = false;
    mWorkerPending = true;
    mWorker.setFuture(QtConcurrent::run(scaleImage, mOriginal, size, filter, colorSpace, format));

    if (options & process_fallback) {
        return scaleImage(mOriginal, size, ScaleFilter::nearest, colorSpace, format).image;
    }

    return mOriginal;
}

void DkImageStorage::cancelWorker()
{
    // QFuture from QtConcurrent::run() cannot be cancelled so set this flag
    if (mWorkerPending) {
        mDiscardResult = true;
    }
}

void DkImageStorage::workerFinished()
{
    Q_ASSERT(mWorkerPending);
    mWorkerPending = false;

    if (mDiscardResult) {
        return;
    }

    mScaled = mWorker.result();
    if (!mScaled.image.isNull()) {
        emit imageUpdated();
    } else {
        qWarning() << "[ImageStorage] interpolation failed";
    }
}

DkImageStorage::ScaledImage DkImageStorage::scaleImage(const QImage &src,
                                                       const QSize &size,
                                                       ScaleFilter filter,
                                                       const QColorSpace &colorSpace,
                                                       QImage::Format format)
{
    Q_ASSERT(size.width() < src.width()); // we only downsample

    auto mode = filter == ScaleFilter::area ? Qt::SmoothTransformation : Qt::FastTransformation;
    QImage scaled;
#ifdef WITH_OPENCV
    if (mode == Qt::SmoothTransformation) {
        QImage resizedImg = src;

        if (!DkSettingsManager::param().display().highQualityAntiAliasing) {
            QSize cs = src.size();

            // fast down sampling until the image is twice times full HD
            while (qMin(cs.width(), cs.height()) > 2 * 4000) {
                cs *= 0.5;
            }

            // for extreme panorama images the Qt scaling crashes (if we have a width > 30000) so we simply
            if (cs != src.size()) {
                resizedImg = resizedImg.scaled(cs, Qt::KeepAspectRatio, Qt::FastTransformation);
            }
        }

        QSize s = size;

        // FIXME: changing size breaks caching
        if (s.height() == 0)
            s.setHeight(1);
        if (s.width() == 0)
            s.setWidth(1);
        try {
            const auto input = DkNativeImage::fromConstImage(resizedImg);
            auto output = input.allocateLike(s);
            cv::resize(input.constMat(), output.mat(), cv::Size(s.width(), s.height()), 0, 0, cv::INTER_AREA);
            scaled = output.img();
        } catch (...) {
            qWarning() << "[ImageStorage]: OpenCV exception while resizing";
        }
    } else {
        scaled = src.scaled(size, Qt::IgnoreAspectRatio, mode);
    }
#else
    scaled = src.scaled(size, Qt::IgnoreAspectRatio, mode);
#endif
    Q_ASSERT(scaled.size() == size);
#if QT_VERSION < QT_VERSION_CHECK(6, 8, 0)
    if (colorSpace.isValid()) {
#else
    if (colorSpace.isValidTarget()) {
#endif
        scaled = DkImage::convertToColorSpaceInPlace(colorSpace, scaled);
        // Q_ASSERT(scaled.colorSpace() == colorSpace); // FIXME: sometimes fails due to qImage2Mat
    }
    scaled.convertTo(format);
    return {scaled, filter, colorSpace};
}
}
