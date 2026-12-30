#include "DkBasicLoader.h"
#include "DkSettings.h"

#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QTemporaryDir>
#include <gtest/gtest.h>

using nmc::DkBasicLoader;
using nmc::DkSettingsManager;

namespace
{
QImage gradient16Bpp()
{
    QImage image(64, 64, QImage::Format_RGBX64);
    for (int y = 0; y < image.height(); y++) {
        for (int x = 0; x < image.width(); x++) {
            image.setPixelColor(x, y, QColor::fromRgba64(x * 1000, y * 1000, x * y * 16));
        }
    }
    return image;
}

QImage saveAndLoad(const QTemporaryDir &dir, const QString &fileName, const QImage &image, int compression = -1)
{
    const QString filePath = dir.filePath(fileName);
    EXPECT_TRUE(DkBasicLoader::save(filePath, image, {}, compression));
    return QImage(filePath);
}
}

TEST(DkBasicLoader, SavedIconCanBeOpened)
{
    if (!QImageReader::supportedImageFormats().contains("ico"))
        GTEST_SKIP() << "ico plugin is missing";

    const QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());

    for (const auto format : {QImage::Format_RGB32, QImage::Format_ARGB32}) {
        for (const QSize size : {QSize(16, 16), QSize(100, 60), QSize(256, 256), QSize(1024, 512)}) {
            SCOPED_TRACE(testing::Message() << size.width() << "x" << size.height() << " format " << format);
            const QString path = dir.filePath(QString("%1x%2-%3.ico").arg(size.width()).arg(size.height()).arg(format));
            ASSERT_FALSE(QFileInfo::exists(path));

            QImage image(size, format);
            image.fill(Qt::red);
            if (image.hasAlphaChannel()) {
                // clear a corner that is large enough to survive the scaling
                for (int y = 0; y < size.height() / 4; ++y)
                    for (int x = 0; x < size.width() / 4; ++x)
                        image.setPixelColor(x, y, Qt::transparent);
            }
            ASSERT_TRUE(DkBasicLoader::save(path, image, {}, -1));

            QImageReader reader(path);
            const QImage icon = reader.read();
            ASSERT_FALSE(icon.isNull()) << reader.errorString().toStdString();
            // icons are limited to 256x256
            EXPECT_EQ(icon.size(), size.boundedTo(size.scaled(256, 256, Qt::KeepAspectRatio)));
            EXPECT_EQ(icon.pixelColor(icon.width() / 2, icon.height() / 2), QColor(Qt::red));
            EXPECT_EQ(icon.pixelColor(0, 0).alpha(), image.pixelColor(0, 0).alpha());
        }
    }
}

TEST(DkBasicLoader, SaveJpegUsesDefaultQualitySetting)
{
    const QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());

    const int quality = 84; // not the default of nomacs or Qt
    const QImage image = gradient16Bpp();
    const QImage expected = saveAndLoad(dir, "expected.jpg", image, quality);
    ASSERT_FALSE(expected.isNull());

    int &setting = DkSettingsManager::param().app().defaultJpgQuality;
    const int oldSetting = setting;
    setting = quality;
    for (const char *fileName : {"a.jpg", "b.JPG", "c.jpeg", "d.JPEG"}) {
        EXPECT_EQ(saveAndLoad(dir, fileName, image), expected) << fileName;
    }
    setting = oldSetting;
}

TEST(DkBasicLoader, SavePngPreserves16Bpp)
{
    const QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());

    const QImage image = gradient16Bpp();
    EXPECT_EQ(saveAndLoad(dir, "a.png", image), image);
    EXPECT_EQ(saveAndLoad(dir, "b.PNG", image), image);
}
