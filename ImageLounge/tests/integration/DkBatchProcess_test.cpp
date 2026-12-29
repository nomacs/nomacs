#include "DkProcess.h"
#include "DkSettings.h"
#include "DkTestFixture.h"

#include <QImage>

class BatchProcessTest : public AppTest
{
protected:
    void SetUp() override
    {
        AppTest::SetUp();
        ASSERT_TRUE(QDir().mkpath(qEnvironmentVariable("TMPDIR")));
        nmc::DkSettingsManager::instance().init();
        a = QDir::temp().filePath("a.png");
        b = QDir::temp().filePath("a_small.png");
        QImage img(2, 1, QImage::Format_RGB32);
        img.fill(Qt::red);
        ASSERT_TRUE(img.save(a) && img.save(b));
    }

    bool run(const QString &pattern,
             nmc::DkSaveInfo::OverwriteMode mode = nmc::DkSaveInfo::mode_overwrite,
             const QString &dir = QDir::tempPath())
    {
        nmc::DkSaveInfo save;
        save.setMode(mode);
        save.setDeleteOriginal(!(mode & nmc::DkSaveInfo::mode_do_not_save_output));
        nmc::DkBatchConfig config({a, b}, dir, pattern);
        config.setSaveInfo(save);
        nmc::DkBatchProcessing batch(config);
        const QString error = batch.init();
        if (error.isEmpty()) {
            batch.compute();
            batch.waitForFinished();
        }
        EXPECT_EQ(batch.getNumProcessed(), error.isEmpty() ? 2 : 0);
        return error.isEmpty();
    }

    QString a, b;
};

TEST_F(BatchProcessTest, SharedOutput)
{
    EXPECT_FALSE(run("out.jpg", nmc::DkSaveInfo::mode_skip_existing));
    EXPECT_FALSE(run("out.jpg"));
    EXPECT_TRUE(QFile::exists(a) && QFile::exists(b));
    EXPECT_FALSE(QDir::temp().exists("out.jpg"));
}

TEST_F(BatchProcessTest, OverwritesAnotherInput)
{
    EXPECT_FALSE(run("<c:0>_small.png"));
}

TEST_F(BatchProcessTest, OverwritesItself)
{
    a = QDir::tempPath() + "/./a.png";
    EXPECT_FALSE(run("<c:0>.png"));
}

TEST_F(BatchProcessTest, OutputDirectoryLink)
{
    const QString link = QDir::temp().filePath("link");
    ASSERT_TRUE(QFile::link(QDir::tempPath(), link));
    EXPECT_FALSE(run("<c:0>.png", nmc::DkSaveInfo::mode_overwrite, link));
    EXPECT_FALSE(QImage(a).isNull() || QImage(b).isNull());
}

TEST_F(BatchProcessTest, OutputFileLink)
{
    ASSERT_TRUE(QFile::link(a, QDir::temp().filePath("a_copy.png")));
    EXPECT_FALSE(run("<c:0>_copy.png"));
    EXPECT_FALSE(QImage(a).isNull() || QImage(b).isNull());
}

TEST_F(BatchProcessTest, OutputNameCase)
{
    b = QDir::temp().filePath("A.jpg");
    ASSERT_TRUE(QImage(a).save(b));
    const bool ignoresCase = QDir::temp().exists("A.png");
    EXPECT_EQ(run("<c:0>.bmp"), !ignoresCase);
    EXPECT_EQ(QDir::temp().exists("a.bmp"), !ignoresCase);
    EXPECT_EQ(QDir::temp().exists("A.bmp"), !ignoresCase);
}

TEST_F(BatchProcessTest, ExistingOutput)
{
    ASSERT_TRUE(QFile::copy(a, QDir::temp().filePath("a_small.jpg")));
    EXPECT_FALSE(run("<c:0>.jpg", nmc::DkSaveInfo::mode_skip_existing));
    EXPECT_FALSE(QDir::temp().exists("a.jpg"));
    EXPECT_FALSE(run("<c:0>.png", nmc::DkSaveInfo::mode_skip_existing));
    EXPECT_TRUE(QFile::exists(a) && QFile::exists(b));
}

TEST_F(BatchProcessTest, NoOutput)
{
    EXPECT_TRUE(run("out.jpg", nmc::DkSaveInfo::mode_do_not_save_output));
    EXPECT_FALSE(QDir::temp().exists("out.jpg"));
}

TEST_F(BatchProcessTest, MissingInput)
{
    ASSERT_TRUE(QFile::remove(a));
    EXPECT_TRUE(run("out.jpg"));
    EXPECT_EQ(QImage(QDir::temp().filePath("out.jpg")).width(), 2);
}
