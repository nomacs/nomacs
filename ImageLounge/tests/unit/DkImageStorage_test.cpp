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

static QImage filledImage(int width, int height, const QColor &color, QImage::Format format = QImage::Format_RGB32)
{
    QImage image(width, height, format);
    image.fill(color);
    return image;
}

TEST(AttachImage, PlacesImageOnEachSide)
{
    const QImage base = filledImage(4, 6, Qt::red);
    const QImage tall = filledImage(2, 6, Qt::blue); // same height as base
    const QImage wide = filledImage(4, 3, Qt::blue); // same width as base

    struct {
        Qt::Edge edge;
        QImage addition;
        QSize size;
        QRect added; // expected location of the addition
    } const cases[]{
        {Qt::LeftEdge, tall, {6, 6}, {0, 0, 2, 6}},
        {Qt::TopEdge, wide, {4, 9}, {0, 0, 4, 3}},
        {Qt::RightEdge, tall, {6, 6}, {4, 0, 2, 6}},
        {Qt::BottomEdge, wide, {4, 9}, {0, 6, 4, 3}},
    };

    for (const auto &c : cases) {
        for (const bool fitSize : {false, true}) {
            SCOPED_TRACE(testing::Message() << "edge " << c.edge << " fit " << fitSize);
            const QImage result = DkImage::attachImage(base, c.addition, c.edge, fitSize);
            ASSERT_EQ(result.size(), c.size);
            EXPECT_EQ(result.format(), base.format());
            for (int y = 0; y < result.height(); ++y) {
                for (int x = 0; x < result.width(); ++x) {
                    const QColor expected = c.added.contains(x, y) ? Qt::blue : Qt::red;
                    ASSERT_EQ(result.pixelColor(x, y), expected) << x << "," << y;
                }
            }
        }
    }
}

TEST(AttachImage, FitSizeKeepsAspectRatio)
{
    const QImage base = filledImage(40, 60, Qt::red);
    const QImage small = filledImage(20, 10, Qt::blue);
    const QImage large = filledImage(400, 200, Qt::blue);

    for (const QImage &addition : {small, large}) {
        // sides take the height of the base image: 2:1 -> 120x60
        for (const auto edge : {Qt::LeftEdge, Qt::RightEdge}) {
            const QImage result = DkImage::attachImage(base, addition, edge, true);
            EXPECT_EQ(result.size(), QSize(40 + 120, 60));
            EXPECT_FALSE(result.hasAlphaChannel());
        }
        // top and bottom take the width of the base image: 2:1 -> 40x20
        for (const auto edge : {Qt::TopEdge, Qt::BottomEdge}) {
            const QImage result = DkImage::attachImage(base, addition, edge, true);
            EXPECT_EQ(result.size(), QSize(40, 60 + 20));
            EXPECT_FALSE(result.hasAlphaChannel());
        }
    }

    // never collapse to an empty image
    const QImage flat = filledImage(1000, 1, Qt::blue);
    EXPECT_EQ(DkImage::attachImage(base, flat, Qt::BottomEdge, true).size(), QSize(40, 61));
}

TEST(AttachImage, UncoveredAreaIsTransparent)
{
    const QImage base = filledImage(4, 6, Qt::red);
    const QImage small = filledImage(2, 3, Qt::blue);

    const QImage result = DkImage::attachImage(base, small, Qt::RightEdge, false);
    ASSERT_EQ(result.size(), QSize(6, 6));
    EXPECT_EQ(result.pixelColor(3, 5), QColor(Qt::red));
    EXPECT_EQ(result.pixelColor(4, 2), QColor(Qt::blue));
    EXPECT_EQ(result.pixelColor(4, 3).alpha(), 0);

    // the pasted image may also be the larger one
    const QImage swapped = DkImage::attachImage(small, base, Qt::TopEdge, false);
    ASSERT_EQ(swapped.size(), QSize(4, 9));
    EXPECT_EQ(swapped.pixelColor(3, 5), QColor(Qt::red));
    EXPECT_EQ(swapped.pixelColor(1, 6), QColor(Qt::blue));
    EXPECT_EQ(swapped.pixelColor(2, 6).alpha(), 0);
}

TEST(AttachImage, KeepsColorsOfBothImages)
{
    // formats that cannot store the colors of the other image
    for (const auto format : {QImage::Format_Mono,
                              QImage::Format_Indexed8,
                              QImage::Format_Grayscale8,
                              QImage::Format_Grayscale16,
                              QImage::Format_RGB888,
                              QImage::Format_BGR888,
                              QImage::Format_ARGB32_Premultiplied,
                              QImage::Format_RGBX64}) {
        SCOPED_TRACE(format);
        const QImage gray = filledImage(4, 4, Qt::white).convertToFormat(format);
        const QImage color = filledImage(4, 4, Qt::blue);

        QImage result = DkImage::attachImage(gray, color, Qt::RightEdge, false);
        ASSERT_EQ(result.size(), QSize(8, 4));
        EXPECT_EQ(result.pixelColor(0, 0).rgba(), QColor(Qt::white).rgba());
        EXPECT_EQ(result.pixelColor(7, 3).rgba(), QColor(Qt::blue).rgba());

        result = DkImage::attachImage(color, gray, Qt::RightEdge, false);
        ASSERT_EQ(result.size(), QSize(8, 4));
        EXPECT_EQ(result.format(), color.format());
        EXPECT_EQ(result.pixelColor(0, 0).rgba(), QColor(Qt::blue).rgba());
        EXPECT_EQ(result.pixelColor(7, 3).rgba(), QColor(Qt::white).rgba());
    }

    const QImage gray = filledImage(4, 4, Qt::white, QImage::Format_Grayscale8);
    EXPECT_EQ(DkImage::attachImage(gray, gray, Qt::RightEdge, false).format(), QImage::Format_Grayscale8);
}

TEST(AttachImage, KeepsTransparencyOfAddition)
{
    const QImage base = filledImage(4, 4, Qt::red);
    const QImage addition = filledImage(4, 4, QColor(0, 0, 255, 128), QImage::Format_ARGB32);

    const QImage result = DkImage::attachImage(base, addition, Qt::LeftEdge, false);
    ASSERT_TRUE(result.hasAlphaChannel());
    EXPECT_EQ(result.pixelColor(0, 0), QColor(0, 0, 255, 128));
    EXPECT_EQ(result.pixelColor(4, 0), QColor(Qt::red));
}

TEST(AttachImage, ConvertsToColorSpaceOfBase)
{
    QImage base = filledImage(4, 4, Qt::red);
    base.setColorSpace(QColorSpace::DisplayP3);
    QImage addition = filledImage(4, 4, Qt::red);
    addition.setColorSpace(QColorSpace::SRgb);

    const QImage result = DkImage::attachImage(base, addition, Qt::RightEdge, false);
    EXPECT_EQ(result.colorSpace(), QColorSpace(QColorSpace::DisplayP3));
    EXPECT_EQ(result.pixelColor(0, 0), QColor(Qt::red)); // base is unmodified

    const QImage expected = addition.convertedToColorSpace(QColorSpace::DisplayP3);
    EXPECT_NE(expected.pixelColor(0, 0), QColor(Qt::red));
    EXPECT_EQ(result.pixelColor(4, 0), expected.pixelColor(0, 0));
}

TEST(AttachImage, IgnoresDevicePixelRatioOfAddition)
{
    // clipboard images may have a ratio set on high-dpi displays
    const QImage base = filledImage(4, 4, Qt::red);
    QImage addition = filledImage(4, 4, Qt::blue);
    addition.setDevicePixelRatio(2.0);

    const QImage result = DkImage::attachImage(base, addition, Qt::RightEdge, false);
    ASSERT_EQ(result.size(), QSize(8, 4));
    EXPECT_EQ(result.devicePixelRatio(), 1.0);
    EXPECT_EQ(result.pixelColor(7, 3), QColor(Qt::blue));
}

TEST(AttachImage, RejectsInvalidInput)
{
    const QImage image = filledImage(4, 4, Qt::red);
    EXPECT_TRUE(DkImage::attachImage({}, image, Qt::LeftEdge, true).isNull());
    EXPECT_TRUE(DkImage::attachImage(image, {}, Qt::LeftEdge, true).isNull());

    // result would exceed the maximum image size
    const QImage tall = filledImage(1, 50000, Qt::red);
    const QImage flat = filledImage(50000, 1, Qt::blue);
    EXPECT_TRUE(DkImage::attachImage(tall, flat, Qt::RightEdge, true).isNull());
}
