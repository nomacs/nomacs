#include "DkImageStorage.h"

#include <QColorSpace>
#include <gtest/gtest.h>

using nmc::DkImage;

TEST(ThresholdImage, Grayscale16UsesAnEightBitCutoff)
{
    QImage image(3, 1, QImage::Format_Grayscale16);
    auto *row = reinterpret_cast<quint16 *>(image.scanLine(0));
    row[0] = 0x7fff;
    row[1] = 0x8081;
    row[2] = 0x8101;

    const QImage result = DkImage::thresholdImage(image, 128);
    ASSERT_EQ(result.format(), QImage::Format_Grayscale8);
    EXPECT_EQ(result.colorSpace(), QColorSpace(QColorSpace::SRgb));
    const uchar *out = result.constScanLine(0);
    EXPECT_EQ(out[0], 0);
    EXPECT_EQ(out[1], 0);
    EXPECT_EQ(out[2], 255);
    EXPECT_EQ(row[2], 0x8101);
}

TEST(ThresholdImage, Rgba64PreservesAlpha)
{
    QImage image(1, 1, QImage::Format_RGBA64);
    auto *pixel = reinterpret_cast<QRgba64 *>(image.scanLine(0));
    *pixel = QRgba64::fromRgba64(0x7fff, 0x8101, 0xffff, 0x1234);

    const QImage result = DkImage::thresholdImage(image, 128, true);
    ASSERT_EQ(result.format(), QImage::Format_ARGB32);
    EXPECT_EQ(result.pixelColor(0, 0), QColor(0, 255, 255, 18));
    EXPECT_EQ(result.colorSpace(), QColorSpace(QColorSpace::SRgb));
}

TEST(ThresholdImage, Rgbx64CanBeThresholdedAsGrayscale)
{
    QImage image(2, 1, QImage::Format_RGBX64);
    image.setPixelColor(0, 0, QColor::fromRgbF(0.25, 0.25, 0.25));
    image.setPixelColor(1, 0, QColor::fromRgbF(0.75, 0.75, 0.75));

    const QImage result = DkImage::thresholdImage(image, 128);
    ASSERT_EQ(result.format(), QImage::Format_Grayscale8);
    ASSERT_EQ(result.size(), image.size());
    EXPECT_EQ(result.pixelColor(0, 0), QColor(Qt::black));
    EXPECT_EQ(result.pixelColor(1, 0), QColor(Qt::white));
}

TEST(ThresholdImage, GrayscaleOutputDropsAlpha)
{
    QImage image(3, 1, QImage::Format_ARGB32);
    image.setDevicePixelRatio(2.0);
    image.setPixelColor(0, 0, QColor(64, 64, 64, 80));
    image.setPixelColor(1, 0, QColor(192, 192, 192, 160));
    image.setPixelColor(2, 0, QColor(192, 192, 192, 0));

    const QImage result = DkImage::thresholdImage(image, 128);
    ASSERT_EQ(result.format(), QImage::Format_Grayscale8);
    EXPECT_FALSE(result.hasAlphaChannel());
    EXPECT_EQ(result.devicePixelRatio(), 2.0);
    EXPECT_EQ(result.pixelColor(0, 0), QColor(Qt::black));
    EXPECT_EQ(result.pixelColor(1, 0), QColor(Qt::white));
    EXPECT_EQ(result.pixelColor(2, 0), QColor(Qt::white));
}

TEST(ThresholdImage, ClampsCutoffToEightBitRange)
{
    QImage image(1, 1, QImage::Format_RGB888);
    image.fill(QColor(0, 128, 255));

    EXPECT_EQ(DkImage::thresholdImage(image, -1, true).pixelColor(0, 0), QColor(0, 255, 255));
    EXPECT_EQ(DkImage::thresholdImage(image, 256, true).pixelColor(0, 0), QColor(Qt::black));

    image.fill(QColor(0, 128, 129));
    EXPECT_EQ(DkImage::thresholdImage(image, 128.5, true).pixelColor(0, 0), QColor(0, 0, 255));
}

TEST(ThresholdImage, RgbaFloatUsesEightBitCutoffAndPreservesAlpha)
{
    QImage image(2, 1, QImage::Format_RGBA32FPx4);
    auto *sample = reinterpret_cast<float *>(image.scanLine(0));
    sample[0] = 0.25f;
    sample[1] = 0.75f;
    sample[2] = 0.5f;
    sample[3] = 0.375f;
    sample[4] = sample[5] = sample[6] = 0.75f;
    sample[7] = 0.0f;

    const QImage result = DkImage::thresholdImage(image, 128, true);
    ASSERT_EQ(result.format(), QImage::Format_ARGB32);
    EXPECT_EQ(result.pixelColor(0, 0), QColor(0, 255, 0, 96));
    EXPECT_EQ(result.pixelColor(1, 0).alpha(), 0);

    const QImage gray = DkImage::thresholdImage(image, 128);
    ASSERT_EQ(gray.format(), QImage::Format_Grayscale8);
    EXPECT_EQ(gray.pixelColor(1, 0), QColor(Qt::white));
}

TEST(ThresholdImage, PreservesEightBitRgbFormats)
{
    for (const auto format : {QImage::Format_RGB888, QImage::Format_RGB32, QImage::Format_RGBX8888}) {
        SCOPED_TRACE(format);
        QImage image(1, 2, format);
        image.fill(QColor(127, 128, 129));

        const QImage result = DkImage::thresholdImage(image, 128, true);
        ASSERT_EQ(result.format(), format);
        EXPECT_EQ(result.pixelColor(0, 0), QColor(0, 0, 255));
        EXPECT_EQ(result.pixelColor(0, 1), QColor(0, 0, 255));
    }
}

TEST(ThresholdImage, PreservesEightBitRgbaFormatsAndAlpha)
{
    for (const auto format : {QImage::Format_ARGB32, QImage::Format_RGBA8888}) {
        SCOPED_TRACE(format);
        QImage image(1, 1, format);
        image.fill(QColor(64, 192, 255, 128));

        const QImage result = DkImage::thresholdImage(image, 128, true);
        ASSERT_EQ(result.format(), format);
        EXPECT_EQ(result.pixelColor(0, 0), QColor(0, 255, 255, 128));
    }
}

TEST(ThresholdImage, PaddedExternalRowsSurviveDetaching)
{
    constexpr qsizetype stride = 16;
    alignas(quint32) uchar data[2 * stride] = {};
    data[0] = 129;
    data[stride + 1] = 129;
    const QImage image(data, 1, 2, stride, QImage::Format_BGR888);

    const QImage result = DkImage::thresholdImage(image, 128, true);
    ASSERT_EQ(result.format(), QImage::Format_BGR888);
    EXPECT_EQ(result.pixelColor(0, 0), QColor(0, 0, 255));
    EXPECT_EQ(result.pixelColor(0, 1), QColor(0, 255, 0));
    EXPECT_EQ(data[0], 129);
    EXPECT_EQ(data[stride + 1], 129);
}

TEST(ThresholdImage, HalfFloatInputIsConvertedWithoutLosingAlpha)
{
    QImage image(1, 1, QImage::Format_RGBA16FPx4);
    image.setPixelColor(0, 0, QColor::fromRgbF(0.25, 0.75, 0.5, 0.375));

    const QImage result = DkImage::thresholdImage(image, 128, true);
    ASSERT_EQ(result.format(), QImage::Format_ARGB32);
    EXPECT_EQ(result.pixelColor(0, 0), QColor(0, 255, 0, 96));
}

TEST(ThresholdImage, FloatWorksInColorAndGrayscale)
{
    QImage image(2, 1, QImage::Format_RGBA32FPx4);
    auto *samples = reinterpret_cast<float *>(image.scanLine(0));
    const float alpha = 0.375f;
    samples[0] = samples[1] = samples[2] = 0.75f;
    samples[3] = alpha;
    samples[4] = samples[5] = samples[6] = 0.25f;
    samples[7] = alpha;

    for (const bool color : {false, true}) {
        const QImage result = DkImage::thresholdImage(image, 128, color);
        ASSERT_EQ(result.format(), color ? QImage::Format_ARGB32 : QImage::Format_Grayscale8);
        const int outputAlpha = color ? 96 : 255;
        EXPECT_EQ(result.pixelColor(0, 0), QColor(255, 255, 255, outputAlpha));
        EXPECT_EQ(result.pixelColor(1, 0), QColor(0, 0, 0, outputAlpha));
    }
}

TEST(ThresholdImage, IndexedGrayPaletteKeepsItsTransparency)
{
    QImage image(2, 1, QImage::Format_Indexed8);
    image.setColorTable({qRgba(64, 64, 64, 80), qRgba(192, 192, 192, 160)});
    image.setPixel(0, 0, 0);
    image.setPixel(1, 0, 1);

    const QImage result = DkImage::thresholdImage(image, 128, true);
    EXPECT_EQ(result.pixelColor(0, 0), QColor(0, 0, 0, 80));
    EXPECT_EQ(result.pixelColor(1, 0), QColor(255, 255, 255, 160));
}

TEST(ThresholdImage, MonochromeBitmapKeepsItsPaletteColors)
{
    QImage image(2, 1, QImage::Format_Mono);
    image.setColorTable({qRgba(240, 10, 10, 128), qRgba(10, 10, 240, 255)});
    image.setPixel(0, 0, 0);
    image.setPixel(1, 0, 1);

    const QImage result = DkImage::thresholdImage(image, 128, true);
    EXPECT_EQ(result.pixelColor(0, 0), QColor(255, 0, 0, 128));
    EXPECT_EQ(result.pixelColor(1, 0), QColor(Qt::blue));
}

TEST(ThresholdImage, PackedTenBitChannelsUseTheSameEightBitCutoff)
{
    QImage image(3, 1, QImage::Format_RGB30);
    const float below = 513.0f / 1023.0f;
    const float above = 514.0f / 1023.0f;
    image.setPixelColor(0, 0, QColor::fromRgbF(below, below, below));
    image.setPixelColor(1, 0, QColor::fromRgbF(above, above, above));
    image.setPixelColor(2, 0, QColor::fromRgbF(517.0f / 1023.0f, 0, 0));

    const QImage result = DkImage::thresholdImage(image, 128, true);
    ASSERT_EQ(result.format(), QImage::Format_RGB32);
    EXPECT_EQ(result.pixelColor(0, 0), QColor(Qt::black));
    EXPECT_EQ(result.pixelColor(1, 0), QColor(Qt::black));
    EXPECT_EQ(result.pixelColor(2, 0), QColor(Qt::red));
}

TEST(ThresholdImage, RotatedPackedImagesHaveStraightAlpha)
{
    for (const auto format : {QImage::Format_RGB16, QImage::Format_RGB30, QImage::Format_BGR30}) {
        SCOPED_TRACE(format);
        QImage image(16, 16, format);
        image.fill(QColor(64, 192, 255));

        const QImage rotated = DkImage::rotateImage(image, 19);
        ASSERT_FALSE(rotated.isNull());
        ASSERT_EQ(rotated.pixelFormat().premultiplied(), QPixelFormat::NotPremultiplied);
        const QImage result = DkImage::thresholdImage(rotated, 128, true);
        EXPECT_EQ(result.pixelColor(result.width() / 2, result.height() / 2), QColor(0, 255, 255));
        EXPECT_EQ(result.pixelColor(0, 0).alpha(), 0);
    }
}
