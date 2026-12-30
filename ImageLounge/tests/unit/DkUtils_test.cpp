#include "../src/DkCore/DkFileInfo.h"
#include "../src/DkCore/DkUtils.h"
#include "DkVersion.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QList>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QUrl>

#include <gtest/gtest.h>
#include <string>

TEST(LinkedVersionTest, Test)
{
    // If this test fails the test executable has loaded the wrong nomacsCore shared library
    // This can be caused by LD_LIBRARY_PATH containing another installation of nomacsCore.
    EXPECT_EQ(std::string(NOMACS_REVISION_STR), std::string(nmc::revisionString));
}

TEST(DkFileNameConverterTest, Test)
{
    nmc::DkFileNameConverter base("<c:0><d:2:0>.<old>");
    EXPECT_EQ(base.convert("test.jpg", 1).toStdString(), std::string("test001.jpg"));

    nmc::DkFileNameConverter customStringUpper("image_<c:2>_num_<d:2:0>.png");
    EXPECT_EQ(customStringUpper.convert("test.jpg", 1).toStdString(), std::string("image_TEST_num_001.png"));

    nmc::DkFileNameConverter lower("<c:1>.png");
    EXPECT_EQ(lower.convert("teSt_ImaGe.jpg", 0).toStdString(), std::string("test_image.png"));
}

TEST(DkFileNameConverterTest, OldIndex)
{
    nmc::DkFileNameConverter digits("<d:2:0>");
    EXPECT_EQ(digits.convert("test.jpg", 1).toStdString(), std::string("001"));

    EXPECT_EQ(digits.convert("test.jpg", 12).toStdString(), std::string("012"));

    EXPECT_EQ(digits.convert("test.jpg", 1000).toStdString(), std::string("1000"));

    nmc::DkFileNameConverter digitsOffset("<d:2:5>");
    EXPECT_EQ(digitsOffset.convert("test.jpg", 7).toStdString(), std::string("012"));

    nmc::DkFileNameConverter digitsOmitOffset("<d:2>");
    EXPECT_EQ(digitsOmitOffset.convert("test.jpg", 1).toStdString(), std::string("001"));

    nmc::DkFileNameConverter zeroPad("<d:0:0>");
    EXPECT_EQ(zeroPad.convert("test.jpg", 1).toStdString(), std::string("1"));
    EXPECT_EQ(zeroPad.convert("test.jpg", 11).toStdString(), std::string("11"));

    nmc::DkFileNameConverter onePad("<d:1:0>");
    EXPECT_EQ(onePad.convert("test.jpg", 1).toStdString(), std::string("01"));
    EXPECT_EQ(onePad.convert("test.jpg", 11).toStdString(), std::string("11"));

    nmc::DkFileNameConverter fourPad("<d:4:0>");
    EXPECT_EQ(fourPad.convert("test.jpg", 11).toStdString(), std::string("00011"));
}

TEST(DkUtilsTest, CleanFraction)
{
    EXPECT_EQ(nmc::DkUtils::cleanFraction("2/1000"), "1/500");
    EXPECT_EQ(nmc::DkUtils::cleanFraction("9/1"), "9");
    EXPECT_EQ(nmc::DkUtils::cleanFraction("0/1"), "0/1");
    EXPECT_EQ(nmc::DkUtils::cleanFraction("Canon"), "Canon");
}

TEST(DkUtilsTest, CleanFractionKeepsSignOnNumerator)
{
    // e.g. Exif.Photo.ExposureBiasValue is a signed rational
    EXPECT_EQ(nmc::DkUtils::cleanFraction("-1/3"), "-1/3");
    EXPECT_EQ(nmc::DkUtils::cleanFraction("-2/6"), "-1/3");
    EXPECT_EQ(nmc::DkUtils::cleanFraction("-6/2"), "-3");
    EXPECT_EQ(nmc::DkUtils::cleanFraction("2/-6"), "-1/3");
    EXPECT_EQ(nmc::DkUtils::cleanFraction("-2/-6"), "1/3");
}

TEST(DkNaturalCompareTest, NumericPrefixes)
{
    const QStringList names = {"1_a.ppm", "2_a.ppm", "11_a.ppm", "12_a.ppm", "101_a.ppm", "1999_a.ppm"};
    for (int i = 0; i < names.size(); ++i) {
        EXPECT_FALSE(nmc::DkUtils::naturalCompare(names[i], names[i]));
        for (int j = i + 1; j < names.size(); ++j) {
            SCOPED_TRACE((names[i] + " < " + names[j]).toStdString());
            EXPECT_TRUE(nmc::DkUtils::naturalCompare(names[i], names[j]));
            EXPECT_FALSE(nmc::DkUtils::naturalCompare(names[j], names[i]));
        }
    }
}

TEST(DkNaturalCompareTest, EarlierRegressions)
{
    const QList<QStringList> sequences = {
        {"90", "90a", "91"},
        {"img4.jpg", "img10.jpg", "img12.jpg", "img101.jpg"},
        {"img001.jpg", "img101.jpg"},
        {"20140808-1802-P1000002.jpg", "20140808-2128-P1000028.jpg", "20140808-2148-P1000031.jpg"},
    };
    for (const QStringList &names : sequences) {
        for (int i = 0; i < names.size(); ++i) {
            for (int j = i + 1; j < names.size(); ++j) {
                SCOPED_TRACE((names[i] + " < " + names[j]).toStdString());
                EXPECT_TRUE(nmc::DkUtils::naturalCompare(names[i], names[j]));
                EXPECT_FALSE(nmc::DkUtils::naturalCompare(names[j], names[i]));
            }
        }
    }
}

TEST(DkNaturalCompareTest, CaseInsensitivePrefixes)
{
    const QStringList names = {"A2.ppm", "a3.ppm", "a11.ppm"};
    for (int i = 0; i < names.size(); ++i) {
        for (int j = i + 1; j < names.size(); ++j) {
            SCOPED_TRACE((names[i] + " < " + names[j]).toStdString());
            EXPECT_TRUE(nmc::DkUtils::naturalCompare(names[i], names[j]));
            EXPECT_FALSE(nmc::DkUtils::naturalCompare(names[j], names[i]));
        }
    }

    const QString sameCase = QString::fromUtf8("\u00c42.ppm");
    const QString mixedCase = QString::fromUtf8("\u00e43.ppm");
    const QString longerNumber = QString::fromUtf8("\u00c411.ppm");
    EXPECT_TRUE(nmc::DkUtils::naturalCompare(sameCase, mixedCase));
    EXPECT_FALSE(nmc::DkUtils::naturalCompare(mixedCase, sameCase));
    EXPECT_TRUE(nmc::DkUtils::naturalCompare(sameCase, longerNumber));
    EXPECT_FALSE(nmc::DkUtils::naturalCompare(longerNumber, sameCase));
}

TEST(DkNaturalCompareTest, LargeNumericPrefixes)
{
    const QString prefix(320, '9');
    const QString shorter = prefix + "_a.ppm";
    const QString longer = prefix + "0_a.ppm";
    EXPECT_TRUE(nmc::DkUtils::naturalCompare(shorter, longer));
    EXPECT_FALSE(nmc::DkUtils::naturalCompare(longer, shorter));

    const QString smaller = prefix + "1.jpg";
    const QString larger = prefix + "2.jpg";
    EXPECT_TRUE(nmc::DkUtils::naturalCompare(smaller, larger));
    EXPECT_FALSE(nmc::DkUtils::naturalCompare(larger, smaller));
}

TEST(DkNaturalCompareTest, LeadingZeros)
{
    const QList<QStringList> sequences = {
        {"img0.jpg", "img00.jpg", "img000.jpg", "img001.jpg", "img01.jpg", "img1.jpg", "img002.jpg", "img2.jpg"},
        {"img00012.jpg", "img00101.jpg", "img01000.jpg"},
        {"img001_z.jpg", "img01_a.jpg", "img1_a.jpg"},
        {"img0", "img00", "img000"},
    };
    for (const QStringList &names : sequences) {
        for (int i = 0; i < names.size(); ++i) {
            EXPECT_FALSE(nmc::DkUtils::naturalCompare(names[i], names[i]));
            for (int j = i + 1; j < names.size(); ++j) {
                SCOPED_TRACE((names[i] + " < " + names[j]).toStdString());
                EXPECT_TRUE(nmc::DkUtils::naturalCompare(names[i], names[j]));
                EXPECT_FALSE(nmc::DkUtils::naturalCompare(names[j], names[i]));
            }
        }
    }

    const QString padded = "img" + QString(1000, '0') + "1.jpg";
    EXPECT_TRUE(nmc::DkUtils::naturalCompare(padded, QStringLiteral("img2.jpg")));
    EXPECT_FALSE(nmc::DkUtils::naturalCompare(QStringLiteral("img2.jpg"), padded));
}

TEST(DkNaturalCompareTest, DecimalFilenames)
{
    // The old toDouble() call only received digit runs: dots separate integers,
    // so these filenames are not interpreted as floating-point values.
    const QList<QStringList> sequences = {
        {"img1.2.jpg", "img1.3.jpg", "img1.10.jpg"},
        {"img1.002.jpg", "img1.02.jpg", "img1.2.jpg"},
        {"img0.9.jpg", "img0.10.jpg", "img1.0.jpg"},
    };
    for (const QStringList &names : sequences) {
        for (int i = 0; i < names.size(); ++i) {
            for (int j = i + 1; j < names.size(); ++j) {
                SCOPED_TRACE((names[i] + " < " + names[j]).toStdString());
                EXPECT_TRUE(nmc::DkUtils::naturalCompare(names[i], names[j]));
                EXPECT_FALSE(nmc::DkUtils::naturalCompare(names[j], names[i]));
            }
        }
    }
}

TEST(DkNaturalCompareTest, EmptyAndTextFilenames)
{
    EXPECT_FALSE(nmc::DkUtils::naturalCompare(QStringView(), QStringView()));
    EXPECT_TRUE(nmc::DkUtils::naturalCompare(QStringView(), QStringLiteral("a")));
    EXPECT_FALSE(nmc::DkUtils::naturalCompare(QStringLiteral("a"), QStringView()));
    EXPECT_TRUE(nmc::DkUtils::naturalCompare(QStringLiteral("a"), QStringLiteral("ab")));
    EXPECT_FALSE(nmc::DkUtils::naturalCompare(QStringLiteral("A2.jpg"), QStringLiteral("a2.JPG")));
    EXPECT_FALSE(nmc::DkUtils::naturalCompare(QStringLiteral("a2.JPG"), QStringLiteral("A2.jpg")));
}

TEST(DkNaturalCompareTest, StrictWeakOrdering)
{
    const QStringList names = {"",
                               "a",
                               "A",
                               "a0",
                               "a00",
                               "a000.jpg",
                               "a0.jpg",
                               "a001_z.jpg",
                               "A01_a.jpg",
                               "a1_a.jpg",
                               "a2.jpg",
                               "A11.jpg",
                               "a1.2.jpg",
                               "a1.10.jpg",
                               "a01.2.jpg",
                               "a1b2.jpg",
                               "a1b10.jpg",
                               "b"};
    for (const QString &a : names) {
        EXPECT_FALSE(nmc::DkUtils::naturalCompare(a, a));
        for (const QString &b : names) {
            const bool ab = nmc::DkUtils::naturalCompare(a, b);
            const bool ba = nmc::DkUtils::naturalCompare(b, a);
            EXPECT_FALSE(ab && ba);
            for (const QString &c : names) {
                SCOPED_TRACE((a + ", " + b + ", " + c).toStdString());
                if (ab && nmc::DkUtils::naturalCompare(b, c)) {
                    EXPECT_TRUE(nmc::DkUtils::naturalCompare(a, c));
                }
                if (!ab && !ba && !nmc::DkUtils::naturalCompare(b, c) && !nmc::DkUtils::naturalCompare(c, b)) {
                    EXPECT_FALSE(nmc::DkUtils::naturalCompare(a, c));
                    EXPECT_FALSE(nmc::DkUtils::naturalCompare(c, a));
                }
            }
        }
    }
}

TEST(DkUtilsTest, FilterLoadableUrls)
{
    using nmc::DkUtils;

    QTemporaryFile existing(QDir::tempPath() + "/nomacs_XXXXXX.png");
    ASSERT_TRUE(existing.open());
    const QString existingPath = QFileInfo(existing.fileName()).absoluteFilePath();

    const QUrl localFile = QUrl::fromLocalFile(existingPath);
    const QUrl missingFile = QUrl::fromLocalFile(existingPath + "_missing.png");
    const QUrl httpUrl("https://example.org/image.gif");
    const QUrl blobUrl("blob:https://example.org/06d387fc-6733-4afc-8ff9-229d04c7e329");

    // loadable urls are kept in order (e.g. drag-drop from a browser downloads the original file)
    EXPECT_EQ(DkUtils::filterLoadableUrls({localFile, httpUrl}), QList<QUrl>({localFile, httpUrl}));

    // urls nomacs cannot open are removed, so the image buffer is used instead
    EXPECT_EQ(DkUtils::filterLoadableUrls({blobUrl}), QList<QUrl>());
    EXPECT_EQ(DkUtils::filterLoadableUrls({missingFile}), QList<QUrl>());
    EXPECT_EQ(DkUtils::filterLoadableUrls({QUrl()}), QList<QUrl>());
    EXPECT_EQ(DkUtils::filterLoadableUrls({blobUrl, localFile}), QList<QUrl>({localFile}));
    EXPECT_EQ(DkUtils::filterLoadableUrls({}), QList<QUrl>());

    // vscode-resource urls (drops from VSCode) become local files, in uri lists and in text
    QUrl vscodeUrl;
    vscodeUrl.setScheme("vscode-resource");
    vscodeUrl.setPath(existingPath);
    EXPECT_EQ(DkUtils::filterLoadableUrls({vscodeUrl}), QList<QUrl>({localFile}));
    EXPECT_EQ(DkUtils::findUrlsInTextNewline(vscodeUrl.toString()), QList<QUrl>({localFile}));

    QUrl missingVscodeUrl = vscodeUrl;
    missingVscodeUrl.setPath(existingPath + "_missing.png");
    EXPECT_EQ(DkUtils::filterLoadableUrls({missingVscodeUrl}), QList<QUrl>());
}

#ifdef WITH_QUAZIP
TEST(DkUtilsTest, FilterLoadableUrlsKeepsZipMembers)
{
    using nmc::DkUtils;

    QTemporaryDir tempDir;
    ASSERT_TRUE(tempDir.isValid());
    const QString archivePath = QFileInfo(tempDir.filePath("archive.zip")).absoluteFilePath();
    // 1x1 red PNG inside the member "inside#/cover.png".
    const QByteArray archive = QByteArray::fromBase64(
        "UEsDBBQAAAAAABddeF1RD9oCRQAAAEUAAAARAAAAaW5zaWRlIy9jb3Zlci5wbmeJUE5HDQoaCgAAAA1JSERSAAAAAQAAAAEIAgAAAJB3U94AAA"
        "AMSURBVHicY/jPwAAAAwEBAMn+ku8AAAAASUVORK5CYIJQSwECFAMUAAAAAAAXXXhdUQ/"
        "aAkUAAABFAAAAEQAAAAAAAAAAAAAAgAEAAAAAaW5zaWRlIy9jb3Zlci5wbmdQSwUGAAAAAAEAAQA/AAAAdAAAAAAA");
    QFile file(archivePath);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    ASSERT_EQ(file.write(archive), archive.size());
    file.close();

    // e.g. file:///(...)/archive.zip#/inside#/cover.png in a uri list
    QUrl memberUrl = QUrl::fromLocalFile(archivePath);
    memberUrl.setFragment("/inside#/cover.png");

    const QList<QUrl> urls = DkUtils::filterLoadableUrls({memberUrl});
    ASSERT_EQ(urls.size(), 1);

    // the member is kept in the local path, so loading opens it and not the archive
    const nmc::DkFileInfo info(urls.first().toLocalFile());
    EXPECT_TRUE(info.isFromZip());
    EXPECT_EQ(info.pathInZip(), "inside#/cover.png");

    // members of a missing archive cannot be loaded
    QUrl missingMemberUrl = QUrl::fromLocalFile(tempDir.filePath("missing.zip"));
    missingMemberUrl.setFragment("/inside#/cover.png");
    EXPECT_EQ(DkUtils::filterLoadableUrls({missingMemberUrl}), QList<QUrl>());
}
#endif

TEST(DkUtilsTest, MemoryInfo)
{
    const double total = nmc::DkMemory::getTotalMemory();
    const double free = nmc::DkMemory::getFreeMemory();

#if defined(Q_OS_WIN) || (defined(Q_OS_LINUX) && !defined(Q_OS_OPENBSD)) || defined(Q_OS_MACOS)
    EXPECT_GT(total, 0.0);
    EXPECT_GT(free, 0.0);
    EXPECT_LT(free, total);
#else
    EXPECT_EQ(total, -1.0);
    EXPECT_EQ(free, -1.0);
#endif
}
