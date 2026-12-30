#include "DkBasicLoader.h"

#include <QImageReader>
#include <QTemporaryDir>
#include <gtest/gtest.h>

using nmc::DkBasicLoader;

TEST(DkBasicLoader, SavedIconCanBeOpened)
{
    if (!QImageReader::supportedImageFormats().contains("ico"))
        GTEST_SKIP() << "ico plugin is missing";

    const QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const QString path = dir.filePath("icon.ico");

    for (const auto format : {QImage::Format_RGB32, QImage::Format_ARGB32}) {
        for (const QSize size : {QSize(16, 16), QSize(100, 60), QSize(256, 256), QSize(1024, 512)}) {
            SCOPED_TRACE(testing::Message() << size.width() << "x" << size.height() << " format " << format);
            QImage image(size, format);
            image.fill(Qt::red);
            if (image.hasAlphaChannel())
                image.setPixelColor(0, 0, Qt::transparent);
            ASSERT_TRUE(DkBasicLoader::save(path, image, {}, -1));

            QImageReader reader(path);
            const QImage icon = reader.read();
            ASSERT_FALSE(icon.isNull()) << reader.errorString().toStdString();
            // icons are limited to 256x256
            EXPECT_EQ(icon.size(), size.boundedTo(size.scaled(256, 256, Qt::KeepAspectRatio)));
            EXPECT_EQ(icon.pixelColor(icon.width() / 2, icon.height() / 2), QColor(Qt::red));
        }
    }
}
