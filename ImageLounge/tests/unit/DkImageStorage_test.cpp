#include "DkImageStorage.h"

#include <QColorSpace>
#include <gtest/gtest.h>

using nmc::DkImage;

// Other formats go through QImage::convertTo(), so only the 8-bit paths are tested here.

TEST(ThresholdImage, ColorKeepsEightBitFormats)
{
    for (const auto format : {QImage::Format_RGB888,
                              QImage::Format_BGR888,
                              QImage::Format_RGB32,
                              QImage::Format_ARGB32,
                              QImage::Format_RGBX8888,
                              QImage::Format_RGBA8888}) {
        SCOPED_TRACE(format);
        QImage image(1, 2, format);
        const int alpha = image.hasAlphaChannel() ? 128 : 255;
        image.fill(QColor(127, 128, 129, alpha));

        const QImage result = DkImage::thresholdImage(image, 128, true);
        ASSERT_EQ(result.format(), format);
        EXPECT_EQ(result.colorSpace(), QColorSpace(QColorSpace::SRgb));
        EXPECT_EQ(result.pixelColor(0, 0), QColor(0, 0, 255, alpha));
        EXPECT_EQ(result.pixelColor(0, 1), QColor(0, 0, 255, alpha));
    }
}

TEST(ThresholdImage, GrayscaleOutputsGrayscale8)
{
    for (const auto format : {QImage::Format_Grayscale8,
                              QImage::Format_RGB888,
                              QImage::Format_BGR888,
                              QImage::Format_RGB32,
                              QImage::Format_ARGB32,
                              QImage::Format_RGBX8888,
                              QImage::Format_RGBA8888}) {
        SCOPED_TRACE(format);
        QImage image(2, 1, format);
        image.setPixelColor(0, 0, QColor(64, 64, 64));
        image.setPixelColor(1, 0, QColor(192, 192, 192));

        const QImage result = DkImage::thresholdImage(image, 128);
        ASSERT_EQ(result.format(), QImage::Format_Grayscale8);
        EXPECT_EQ(result.pixelColor(0, 0), QColor(Qt::black));
        EXPECT_EQ(result.pixelColor(1, 0), QColor(Qt::white));
    }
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
