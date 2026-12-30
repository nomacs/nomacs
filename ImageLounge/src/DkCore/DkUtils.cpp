/*******************************************************************************************************
 DkUtils.cpp
 Created on:	09.03.2010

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

#include "DkUtils.h"

#include "DkMath.h"
#include "DkNoMacs.h"
#include "DkSettings.h"
#include "DkVersion.h"
#include "DkViewPort.h"

#include <QApplication>
#include <QColor>
#include <QComboBox>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDate>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMainWindow>
#include <QMessageBox>
#include <QMimeData>
#include <QMimeDatabase>
#include <QMouseEvent>
#include <QNetworkAccessManager>
#include <QPushButton>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSemaphore>
#include <QStandardPaths>
#include <QStringBuilder>
#include <QTranslator>
#include <QUrl>
#include <QtConcurrentRun>
#include <qmath.h>

#include <algorithm>
#include <cstdlib>

#include <exiv2/version.hpp>

#ifdef WITH_LIBRAW
#include <libraw/libraw.h>
#endif

#ifdef WITH_LIBTIFF
//  here we clash (typedef redefinition with different types ('long' vs 'int64_t' (aka 'long long')))
//  so we simply define our own int64 before including tiffio
#define uint64 uint64_hack_
#define int64 int64_hack_

#include <tiffio.h>

#undef uint64
#undef int64
#endif // WITH_LIBTIFF

#if defined(Q_OS_WIN) && !defined(SOCK_STREAM)
#include <winsock2.h> // needed since libraw 0.16
#endif

#ifdef Q_OS_WIN
#include "shlwapi.h"
#pragma comment(lib, "shlwapi.lib")
#endif

#if defined(Q_OS_LINUX) && !defined(Q_OS_OPENBSD)
#include <sys/sysinfo.h>
#endif

#ifdef Q_OS_MACOS
#include <mach/mach.h>
#include <mach/vm_statistics.h>
#include <sys/sysctl.h>
#include <sys/types.h>
#endif

#ifndef WITH_OPENCV
#include <cassert>
#endif

#if !defined(QT_NO_DEBUG_OUTPUT)

QDebug qDebugClean()
{
    return qDebug().noquote().nospace();
}

QDebug qInfoClean()
{
    return qInfo().noquote().nospace();
}
QDebug qWarningClean()
{
    return qWarning().noquote().nospace();
}
#endif

namespace nmc
{

// code based on:
// http://stackoverflow.com/questions/8565430/complete-these-3-methods-with-linux-and-mac-code-memory-info-platform-independe
double DkMemory::getTotalMemory()
{
    double mem = -1;

#ifdef Q_OS_WIN

    MEMORYSTATUSEX MemoryStatus;
    ZeroMemory(&MemoryStatus, sizeof(MEMORYSTATUSEX));
    MemoryStatus.dwLength = sizeof(MEMORYSTATUSEX);

    if (GlobalMemoryStatusEx(&MemoryStatus)) {
        mem = (double)MemoryStatus.ullTotalPhys;
    }

#elif defined Q_OS_LINUX and not defined(Q_OS_OPENBSD)

    struct sysinfo info;

    if (!sysinfo(&info)) {
        mem = static_cast<double>(info.totalram) * info.mem_unit;
    }

#elif defined Q_OS_MACOS
    int mib[2] = {CTL_HW, HW_MEMSIZE};
    int64_t memsize = 0;
    size_t len = sizeof(memsize);
    if (sysctl(mib, 2, &memsize, &len, nullptr, 0) == 0) {
        mem = static_cast<double>(memsize);
    }
#endif

    // convert to MB
    if (mem > 0)
        mem /= (1024 * 1024);

    return mem;
}

double DkMemory::getFreeMemory()
{
    double mem = -1;

#ifdef Q_OS_WIN

    MEMORYSTATUSEX MemoryStatus;

    ZeroMemory(&MemoryStatus, sizeof(MEMORYSTATUSEX));
    MemoryStatus.dwLength = sizeof(MEMORYSTATUSEX);

    if (GlobalMemoryStatusEx(&MemoryStatus)) {
        mem = (double)MemoryStatus.ullAvailPhys;
    }

#elif defined Q_OS_LINUX and not defined(Q_OS_OPENBSD)

    QFile meminfo(QStringLiteral("/proc/meminfo"));
    if (!meminfo.open(QIODevice::ReadOnly)) {
        return mem;
    }

    while (true) {
        const QByteArray line = meminfo.readLine();
        if (line.isEmpty()) {
            break;
        }
        if (!line.startsWith("MemAvailable:")) {
            continue;
        }

        const QList<QByteArray> parts = line.simplified().split(' ');
        Q_ASSERT(parts.size() >= 2);
        bool ok = false;
        const qulonglong kb = parts[1].toULongLong(&ok);
        Q_ASSERT(ok);
        if (ok) {
            mem = static_cast<double>(kb) * 1024.0;
        }
        break;
    }

#elif defined Q_OS_MACOS
    vm_size_t pageSize = 0;
    mach_port_t machPort = mach_host_self();
    vm_statistics64_data_t vmStats;
    mach_msg_type_number_t count = sizeof(vmStats) / sizeof(natural_t);
    if (host_page_size(machPort, &pageSize) == KERN_SUCCESS
        && host_statistics64(machPort, HOST_VM_INFO64, reinterpret_cast<host_info64_t>(&vmStats), &count)
            == KERN_SUCCESS) {
        uint64_t app = vmStats.internal_page_count > vmStats.purgeable_count
            ? uint64_t(vmStats.internal_page_count) - vmStats.purgeable_count
            : 0;
        double used = static_cast<double>((app + vmStats.wire_count + vmStats.compressor_page_count) * pageSize);
        double total = getTotalMemory() * 1024 * 1024 * 0.9; // 10% margin
        mem = total > used ? total - used : 0;
    }
#endif

    // convert to MB
    if (mem > 0)
        mem /= (1024 * 1024);

    return mem;
}

int DkMemory::maxImageAlloc()
{
    const int systemMemory = qRound(getTotalMemory());

    // many cases where double the memory needed temporarily
    int maxAlloc = systemMemory / 2;

    if (maxAlloc <= 0) {
        // getTotalMemory() unsupported, but we need something reasonable > 0
        maxAlloc = 8 * 1024;
    }

    return maxAlloc;
}

// DkUtils --------------------------------------------------------------------
#ifdef Q_OS_WIN

bool DkUtils::wCompLogic(const std::wstring &lhs, const std::wstring &rhs)
{
    return StrCmpLogicalW(lhs.c_str(), rhs.c_str()) < 0;
}

bool DkUtils::compLogicQString(const QString &lhs, const QString &rhs)
{
    return wCompLogic(qStringToStdWString(lhs), qStringToStdWString(rhs));
}

#else // !Q_OS_WIN

bool DkUtils::compLogicQString(const QString &lhs, const QString &rhs)
{
    return naturalCompare(lhs, rhs);
}

#endif //! Q_OS_WIN

bool DkUtils::naturalCompare(QStringView s1, QStringView s2)
{
    const qsizetype minLength = std::min(s1.length(), s2.length());
    qsizetype sIdx = 0;

    while (sIdx < minLength) {
        if (s1[sIdx].isDigit() && s2[sIdx].isDigit()) {
            QStringView n1 = getLongestNumber(s1, sIdx);
            QStringView n2 = getLongestNumber(s2, sIdx);
            if (n1 == n2) {
                sIdx += n1.length();
                continue;
            }

            // Ignore leading zeros without allocating or copying the digit runs.
            const auto nonZero = [](QChar c) {
                return c != QLatin1Char('0');
            };
            n1 = n1.sliced(std::find_if(n1.begin(), n1.end(), nonZero) - n1.begin());
            n2 = n2.sliced(std::find_if(n2.begin(), n2.end(), nonZero) - n2.begin());

            // Comparing lengths and digits avoids rounding or overflowing large numbers.
            if (n1.length() != n2.length()) {
                return n1.length() < n2.length();
            }
            const int comparison = n1.compare(n2);
            if (comparison != 0) {
                return comparison < 0;
            }

            // Equal numeric values retain the lexical ordering of their padding.
            break;
        }

        if (s1[sIdx] == s2[sIdx]) {
            ++sIdx;
            continue;
        }
        if (s1[sIdx].toCaseFolded() != s2[sIdx].toCaseFolded()) {
            break;
        }
        ++sIdx;
    }

    return s1.compare(s2, Qt::CaseInsensitive) < 0;
}

/// <summary>
/// Resolves symbolic links.
/// </summary>
/// <param name="filePath">The file path of the (potential) sym link.</param>
/// <returns>If the file is no link, its path is returned.</returns>
QString DkUtils::resolveSymLink(const QString &filePath)
{
    QString rFilePath = filePath;

    QFileInfo fInfo(filePath);

    if (fInfo.isSymLink()) {
        rFilePath = fInfo.symLinkTarget();
    }
    // check if files < 1 kb contain a link
    else if (fInfo.size() < 1000) {
        QFile file(filePath);

        // silently ignore not readable files here
        if (file.open(QIODevice::ReadOnly)) {
            QTextStream txt(&file);

            while (!txt.atEnd()) {
                // is there an absolute path?
                QString cl = txt.readLine();

                if (cl.isEmpty())
                    continue;

                QFileInfo fi(cl);
                if (fi.exists() && fi.isFile() && DkUtils::isLoadableSuffix(fi.suffix())) {
                    rFilePath = fi.absoluteFilePath();
                    break;
                }

                // is there a relative path?
                fi = QFileInfo(fInfo.absolutePath() + QDir::separator() + cl);
                if (fi.exists() && fi.isFile() && DkUtils::isLoadableSuffix(fi.suffix())) {
                    rFilePath = fi.absoluteFilePath();
                    break;
                }
            }
        }

        file.close();
    }

    return rFilePath;
}

QStringView DkUtils::getLongestNumber(QStringView str, qsizetype startIdx)
{
    qsizetype idx;

    for (idx = startIdx; idx < str.length(); idx++) {
        if (!str[idx].isDigit())
            break;
    }

    return str.mid(startIdx, idx - startIdx);
}

bool DkUtils::compDateCreated(const DkFileInfo &lhf, const DkFileInfo &rhf)
{
    // avoid equality because we keep our directory position/index using the sorted position
    auto left = lhf.birthTime(), right = rhf.birthTime();
    if (left != right)
        return left < right;
    else
        return compFilename(lhf, rhf);
}

bool DkUtils::compDateModified(const DkFileInfo &lhf, const DkFileInfo &rhf)
{
    auto left = lhf.lastModified(), right = rhf.lastModified();
    if (left != right)
        return left < right;
    else
        return compFilename(lhf, rhf);
}

bool DkUtils::compFilename(const DkFileInfo &lhf, const DkFileInfo &rhf)
{
    if (lhf.isFromZip() && rhf.isFromZip())
        return compLogicQString(lhf.pathInZip(), rhf.pathInZip());
    else
        return compLogicQString(lhf.fileName(), rhf.fileName());
}

bool DkUtils::compFileSize(const DkFileInfo &lhf, const DkFileInfo &rhf)
{
    auto left = lhf.size(), right = rhf.size();
    if (left != right)
        return left < right;
    else
        return compFilename(lhf, rhf);
}

bool DkUtils::compRandom(const DkFileInfo &lhf, const DkFileInfo &rhf)
{
    return QCryptographicHash::hash(lhf.path().toUtf8()
                                        + QByteArray::number(DkSettingsManager::param().global().sortSeed),
                                    QCryptographicHash::Algorithm::Md5)
        > QCryptographicHash::hash(rhf.path().toUtf8()
                                       + QByteArray::number(DkSettingsManager::param().global().sortSeed),
                                   QCryptographicHash::Algorithm::Md5);
}

void DkUtils::addLanguages(QComboBox *langCombo, QStringList &languages)
{
    QDir qmDir = qApp->applicationDirPath();

    // find all translations
    QStringList translationDirs = DkSettingsManager::param().getTranslationDirs();
    QStringList fileNames;

    for (int idx = 0; idx < translationDirs.size(); idx++) {
        fileNames += QDir(translationDirs[idx]).entryList(QStringList("nomacs_*.qm"));
    }

    langCombo->addItem("English");
    languages << "en";

    for (int i = 0; i < fileNames.size(); ++i) {
        QString locale = fileNames[i];
        locale.remove(0, locale.indexOf('_') + 1);
        locale.chop(3);

        QTranslator translator;
        DkSettingsManager::param().loadTranslation(fileNames[i], translator);

        //: this should be the name of the language in which nomacs is translated to
        QString language = translator.translate("nmc::DkGlobalSettingsWidget", "English");
        if (language.isEmpty())
            continue;

        langCombo->addItem(language);
        languages << locale;
    }

    langCombo->setCurrentIndex(languages.indexOf(DkSettingsManager::param().global().language));
    if (langCombo->currentIndex() == -1) // set index to English if language has not been found
        langCombo->setCurrentIndex(0);
}

/// <summary>
/// Saves log messages to a temporary log file.
/// Log messages are saved to DkUtils::instance().app().logPath() if
/// DkUtils::instance().app().useLogFile ist true.
/// </summary>
/// <param name="type">The message type (QtDebugMsg are not written to the log).</param>
/// <param name="context">Additional information about a log message</param>
/// <param name="msg">The message.</param>
static void qtMessageOutput(QtMsgType type, const QMessageLogContext &context, const QString &msg)
{
    // NOTE: this function must be thread-safe
    if (!DkSettingsManager::param().app().useLogFile)
        return;

    DkUtils::logToFile(type, qFormatLogMessage(type, context, msg));
}

void DkUtils::logToFile(QtMsgType type, const QString &msg)
{
    // NOTE: this function must be thread-safe
    Q_UNUSED(type)

    static QString filePath;

    if (filePath.isEmpty())
        filePath = DkUtils::getLogFilePath();

    // FIXME: keep log file open, in a thread-safe way
    QFile outFile(filePath);
    if (!outFile.open(QIODevice::WriteOnly | QIODevice::Append)) {
        printf("cannot open %s for logging\n", filePath.toStdString().c_str());
    } else {
        QTextStream ts(&outFile);
        ts << msg << Qt::endl;
    }
}

void DkUtils::initializeDebug()
{
    if (DkSettingsManager::param().app().useLogFile)
        qInstallMessageHandler(qtMessageOutput);

    // format message output
    QString
        p = "%{if-info}[INFO] %{endif}%{if-warning}[WARNING] %{endif}%{if-critical}[CRITICAL] %{endif}"
            "%{if-fatal}[ERROR] %{endif}%{if-debug}[DEBUG] %{endif}%{message}";
    qSetMessagePattern(p);
}

QString DkUtils::getLogFilePath()
{
    QString logPath = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    QString now = QDateTime::currentDateTime().toString("yyyy-MM-dd HH-mm-ss");

    static QFileInfo fileInfo(logPath, "nomacs-" + now + "-log.txt");

    return fileInfo.absoluteFilePath();
}

QString DkUtils::getAppDataPath()
{
    QString appPath;

    // this gives us a roaming profile on windows
    appPath = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);

    if (!QDir().mkpath(appPath))
        qWarning() << "I could not create" << appPath;

    return appPath;
}

QStringList DkUtils::getAppDataSearchPaths()
{
    QStringList paths;

    // we always include dir containing nomacs binary for portable version and running w/o installation
    QString appDirPath = qApp->applicationDirPath();
    paths << appDirPath;

    // standard locations do not include any path within AppImage
    if (qEnvironmentVariableIsSet("APPIMAGE")) {
        paths << QString("%1/usr/share/%2/%3") // AppImage structure is like /usr/local
                     .arg(qEnvironmentVariable("APPDIR"))
                     .arg(qApp->organizationName())
                     .arg(qApp->applicationName());
    }

    // the install path from cmake might come last (or not at all) on QStandardPaths.
    // this is a problem in cases where we take the first file/dir found (themes), it may
    // not be the correct one for *this* build of nomacs
#ifdef NOMACS_INSTALL_DATAPATH
    paths << QString("%1/%2/%3") // /usr/local/share/nomacs/Image Lounge
                 .arg(NOMACS_INSTALL_DATAPATH)
                 .arg(qApp->organizationName())
                 .arg(qApp->applicationName());
#endif

    paths << QStandardPaths::standardLocations(QStandardPaths::AppLocalDataLocation);

    return paths;
}

QString DkUtils::randomString(int length)
{
    static constexpr QStringView chars{u"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789"};

    QString result;
    result.reserve(length);

    for (int i = 0; i < length; ++i)
        result += chars[QRandomGenerator::global()->bounded(chars.size())];

    return result;
}

QString DkUtils::getTemporaryDirPath()
{
    QFileInfo tmpDir(DkSettingsManager::param().global().tmpPath);
    if (!tmpDir.exists() || !tmpDir.isWritable()) {
        QDir dir(QDir::tempPath());
        (void)dir.mkdir("nomacs");

        if (!dir.cd("nomacs")) {
            qWarning() << "Could not create temporary dir in:" << dir.absolutePath();
            return {};
        }

        tmpDir = QFileInfo(dir.absolutePath());
    }
    return tmpDir.absoluteFilePath();
}

QString DkUtils::getTemporaryFilePath(const QString &name, const QString &suffix)
{
    QString tmpDir = getTemporaryDirPath();
    if (tmpDir.isEmpty())
        return {};

    QString tmpPath = tmpDir % '/' % (name.isEmpty() ? "img" : name) % '-' % DkUtils::nowString();

    if (!suffix.isEmpty())
        tmpPath = tmpPath % '.' % suffix;

    return tmpPath;
}

QString DkUtils::getTranslationPath()
{
    QString trPath;

    if (DkSettingsManager::param().isPortable())
        trPath = QCoreApplication::applicationDirPath();
    else
        trPath = DkUtils::getAppDataPath();

    trPath += QDir::separator() + QString("translations");

    if (!QDir().mkpath(trPath))
        qWarning() << "I could not create" << trPath;

    return trPath;
}

QWidget *DkUtils::getMainWindow()
{
    QWidgetList widgets = QApplication::topLevelWidgets();

    QMainWindow *win = nullptr;

    for (int idx = 0; idx < widgets.size(); idx++) {
        if (widgets.at(idx)->inherits("QMainWindow")) {
            win = qobject_cast<QMainWindow *>(widgets.at(idx));
            break;
        }
    }

    return win;
}

QSize DkUtils::getInitialDialogSize()
{
    auto win = getMainWindow();

    if (!win)
        return QSize(1024, 768);

    double width = qMax(win->width() * 0.8, 600.0);
    double height = qMax(width * 9 / 16, 450.0);
    QSize s(qRound(width), qRound(height));

    return s;
}

QString DkUtils::getBuildInfo()
{
    QString info;

    // architecture
    QString arch = QSysInfo::buildCpuArchitecture();

    // version & build date
    info += "nomacs " + QApplication::applicationVersion() + ", " + arch + "\n";
    info += QString(nmc::revisionString) + "\n";

// omit from Linux for reproducable builds (see #139)
#ifdef Q_OS_WIN
    info += QString(__DATE__);
#endif

    if (DkSettingsManager::param().isPortable())
        info += " Portable"; // same line as __DATE__ (running out of room)

    if (qEnvironmentVariableIsSet("APPIMAGE"))
        info += " AppImage";

    info += "\n\n";

    QString memory = QString::number(int(DkMemory::getFreeMemory() / 1000)) + "/"
        + QString::number(int(DkMemory::getTotalMemory() / 1000)) + "GB";
    info += QSysInfo::prettyProductName() + ", " + memory + "\n";

    // library versions (dynamic version where possible)
    QWidget *window = qApp->activeWindow();
    info += "Qt " + QString(qVersion()) + ", " + qApp->platformName()
        + ", scale=" + (window ? QString::number(window->devicePixelRatio(), 10, 2) : "n/a") + "\n";
    info += "Exiv2 " + QString(Exiv2::version()) + "\n";

#ifdef WITH_LIBRAW
#ifdef _MSC_VER
    // FIXME: library call segfaults in appveyor build
    info += "LibRAW " + QString(LIBRAW_VERSION_STR) + "\n";
#else
    info += "LibRAW " + QString(LibRaw::version()) + "\n";
#endif
#else
    info += "No RAW Support\n";
#endif

#ifdef WITH_OPENCV
    info += "OpenCV " + QString(cv::getVersionString().c_str()) + "\n";
#else
    info += "No CV Support\n";
#endif

#if WITH_LIBTIFF
    {
        // TIFFGetVersion has other stuff in it, but it doesn't fit here
        QString version = "error";
        QRegularExpression re("(\\d+\\.\\d+\\.\\d+)");
        QRegularExpressionMatch match = re.match(TIFFGetVersion());
        if (match.hasMatch())
            version = match.captured(0);
        info += "TIFF " + version + "\n";
    }
#else
    info += "No TIFF Pages\n";
#endif

#ifdef WITH_QUAZIP
    const char *quazip = "v1";
#ifdef QUAZIP_STATIC
    const char *linkage = "(s)";
#else
    const char *linkage = "";
#endif
    info += QString("QuaZip ") + quazip + linkage + "\n";
#else
    info += "No Zip Support\n";
#endif

    return info;
}

void DkUtils::mSleep(int ms)
{
#ifdef Q_OS_WIN
    Sleep(uint(ms));
#else
    struct timespec ts = {ms / 1000, (ms % 1000) * 1000 * 1000};
    nanosleep(&ts, nullptr);
#endif
}

bool DkUtils::tryExists(const DkFileInfo &file, int waitMs)
{
    class ExistsThreadPool : public QThreadPool
    {
    public:
        ExistsThreadPool()
        {
            // we have about 20 checks (one for each recent dir). This sets the
            // number of checks that can hang before the rest error out.
            setMaxThreadCount(4);
        }
    };

    class ExistsRunnable : public QRunnable
    {
    public:
        explicit ExistsRunnable(const DkFileInfo &file)
            : mFile(file)
        {
        }

        // note: runnable is invalid after this returns
        bool waitResult(int maxWaitMillis)
        {
            // timeout without polling
            if (!mConsumer.tryAcquire(1, maxWaitMillis))
                qWarning() << "tryExists: timed out:" << mFile.path();

            // read the result, then allow runnable to be deleted
            // if we timed out, thread will be able to exit and delete as well
            bool result = mResult;
            mProducer.release();
            return result;
        }

    private:
        DkFileInfo mFile;
        bool mResult = false;
        QSemaphore mConsumer, mProducer;

        void run() override
        {
            DkTimer dt;

            if (mFile.isSymLink())
                mResult = mFile.resolveSymLink();
            else
                mResult = mFile.exists();

            mConsumer.release();
            mProducer.acquire();
            if (dt.elapsed() > 100)
                qWarning() << "tryExists: slow file:" << dt << mFile.path();
        }
    };

    // destruction of pool could hang; prevent with pointer
    static auto *pool = new ExistsThreadPool;

    // runnable is owned by pool once started
    auto *runnable = new ExistsRunnable(file);

    // if all threads are occupied, additional checks will most likely timeout
    if (!pool->tryStart(runnable)) {
        qWarning() << "tryExists: filesystem is too slow to respond";
        delete runnable;
        return false;
    }

    return runnable->waitResult(waitMs);
}

QFileInfo DkUtils::urlToLocalFile(const QUrl &url)
{
    QUrl lurl = QUrl::fromUserInput(url.toString());

    // try manual conversion first, this fixes the DSC#josef.jpg problems (url fragments)
    QString fString = lurl.toString();
    fString = fString.replace("file:///", "");

    QFileInfo file = QFileInfo(fString);
    if (!file.exists()) // try an alternative conversion
        file = QFileInfo(lurl.toLocalFile());

    return file;
}

QString DkUtils::fileNameFromUrl(const QUrl &url)
{
    QString name(url.toString());

    // get Tweety.svg from https://upload.wikimedia.org/wikipedia/en/0/02/Tweety.svg
    name = name.split("/").last();
    // get 100919-snoop-dogg-feature.jpg from
    // https://thenypost.files.wordpress.com/2019/10/100919-snoop-dogg-feature.jpg?quality=90&strip=all&w=618&h=410&crop=1
    name = name.split("?").first();

    return name;
}

QString DkUtils::nowString()
{
    return QDateTime::currentDateTime().toString("yyyy-MM-dd hh.mm.ss");
}

bool DkUtils::isLoadableByContent(const DkFileInfo &file)
{
    if (file.isFromZip()) // unsupported for performance
        return false;
    if (!file.isFile())
        return false;

    QMimeDatabase mimeDb;
    QMimeType fileMimeType = mimeDb.mimeTypeForFile(file.path(), QMimeDatabase::MatchContent);
    const QStringList suffixes = fileMimeType.suffixes();

    for (auto &suffix : suffixes) {
        if (DkUtils::isLoadableSuffix(suffix))
            return true;
    }

    return false;
}

/**
 * @brief: return if a file is supported by nomacs or not.
 * @param fileInfo the file info of the file to be validated.
 * @return bool true if the file format is supported.
 **/
bool DkUtils::isLoadable(const DkFileInfo &fileInfo)
{
    auto fInfo = fileInfo;
    QString fileName = fInfo.fileName();

    if (fInfo.isSymLink() && !fInfo.resolveSymLink())
        return false;

    if (!fInfo.exists()) {
        return false;
    } else if (isLoadableSuffix(fInfo.suffix())) {
        return true;
    } else if (isLoadableByContent(fInfo)) {
        return true;
    }

    return false;
}

bool DkUtils::isSavable(const QString &fileName)
{
    QStringList cleanSaveFilters = suffixOnly(DkSettingsManager::param().app().saveFilters);

    for (const QString &cFilter : cleanSaveFilters) {
        QRegularExpression exp = QRegularExpression(QRegularExpression::wildcardToRegularExpression(cFilter),
                                                    QRegularExpression::CaseInsensitiveOption);

        qDebug() << "checking extension: " << exp;

        if (exp.match(fileName).hasMatch())
            return true;
    }

    return false;
}

bool DkUtils::isLoadableSuffix(const QString &fileSuffix)
{
    if (fileSuffix.isEmpty())
        return false;

    const QStringList &filters = DkSettingsManager::param().app().fileFilters; // [*.jpg, ...]
    QString filter = "*." + fileSuffix.toLower();

    return filters.contains(filter);
}

QStringList DkUtils::suffixOnly(const QStringList &fileFilters)
{
    // converts a user readable file filter (e.g. WebP (*.webp)) to a suffix only filter
    QStringList cleanedFilters;

    for (QString cFilter : fileFilters) {
        cFilter = cFilter.section(QRegularExpression("(\\(|\\))"), 1);
        cFilter = cFilter.replace(")", "");
        cleanedFilters += cFilter.split(" ");
    }

    return cleanedFilters;
}

int DkUtils::findFilter(const QStringView suffix, const QStringList &fileFilters)
{
    if (suffix.isEmpty()) {
        return -1;
    }

    for (int idx = 0; idx < fileFilters.size(); ++idx) {
        QStringView sv{fileFilters[idx]};
        int lParen = sv.indexOf(QChar{u'('});
        int rParen = sv.indexOf(QChar{u')'});
        if (lParen < 0 || rParen <= lParen) {
            qCritical() << "invalid filter string: " << sv;
            continue;
        }
        sv = sv.sliced(lParen + 1, rParen - lParen - 1); // "JPEG Files (*.jpg *.jpeg)" -> "*.jpg *.jpeg"
        for (auto glob : sv.tokenize(QChar{u' '}, Qt::SkipEmptyParts)) {
            auto ext = glob.mid(2); // "*.jpg" -> "jpg"
            if (ext.compare(suffix, Qt::CaseInsensitive) == 0) {
                return idx;
            }
        }
    }
    return -1;
}

QDateTime DkUtils::getConvertableDate(const QString &date)
{
    QDateTime dateCreated;
    QStringList dateSplit = date.split(QRegularExpression("[/: \t]"));

    if (date.count(":") != 4 /*|| date.count(QRegExp("\t")) != 1*/)
        return dateCreated;

    if (dateSplit.size() >= 3) {
        int y = dateSplit[0].toInt();
        int m = dateSplit[1].toInt();
        int d = dateSplit[2].toInt();

        if (y == 0 || m == 0 || d == 0)
            return dateCreated;

        QDate dateV = QDate(y, m, d);
        QTime time;

        if (dateSplit.size() >= 6)
            time = QTime(dateSplit[3].toInt(), dateSplit[4].toInt(), dateSplit[5].toInt());

        dateCreated = QDateTime(dateV, time);
    }

    return dateCreated;
}

QDateTime DkUtils::convertDate(const QString &date, const QFileInfo &file)
{
    // convert date
    QDateTime dateCreated;
    QStringList dateSplit = date.split(QRegularExpression("[/: \t]"));

    if (dateSplit.size() >= 3) {
        QDate dateV = QDate(dateSplit[0].toInt(), dateSplit[1].toInt(), dateSplit[2].toInt());
        QTime time;

        if (dateSplit.size() >= 6)
            time = QTime(dateSplit[3].toInt(), dateSplit[4].toInt(), dateSplit[5].toInt());

        dateCreated = QDateTime(dateV, time);
    } else if (file.exists())
        dateCreated = file.birthTime();

    return dateCreated;
}

QString DkUtils::convertDateString(const QString &date, const QFileInfo &file)
{
    // convert date
    QString dateConverted;
    QStringList dateSplit = date.split(QRegularExpression("[/: \t]"));

    if (dateSplit.size() >= 3) {
        QDate dateV = QDate(dateSplit[0].toInt(), dateSplit[1].toInt(), dateSplit[2].toInt());
        dateConverted = dateV.toString();

        if (dateSplit.size() >= 6) {
            QTime time = QTime(dateSplit[3].toInt(), dateSplit[4].toInt(), dateSplit[5].toInt());
            dateConverted += " " + time.toString();
        }
    } else if (file.exists()) {
        QDateTime dateCreated = file.birthTime();
        dateConverted += dateCreated.toString();
    } else
        dateConverted = "unknown date";

    return dateConverted;
}

QString DkUtils::formatToString(int format)
{
    QString msg;

    switch ((QImage::Format)format) {
    case QImage::Format_Invalid:
    case QImage::NImageFormats:
        break;
    case QImage::Format_Mono:
    case QImage::Format_MonoLSB:
        msg = QObject::tr("Binary");
        break;
    case QImage::Format_Indexed8:
        msg = QObject::tr("Indexed 8-bit");
        break;
    case QImage::Format_RGBX8888:
    case QImage::Format_RGBA8888_Premultiplied:
    case QImage::Format_RGB30:
    case QImage::Format_RGB32:
        msg = QObject::tr("RGB 32-bit");
        break;
    case QImage::Format_ARGB32_Premultiplied:
    case QImage::Format_RGBA8888:
    case QImage::Format_A2RGB30_Premultiplied:
    case QImage::Format_ARGB32:
        msg = QObject::tr("ARGB 32-bit");
        break;
    case QImage::Format_RGB555:
    case QImage::Format_RGB444:
    case QImage::Format_RGB16:
        msg = QObject::tr("RGB 16-bit");
        break;
    case QImage::Format_ARGB6666_Premultiplied:
    case QImage::Format_ARGB8555_Premultiplied:
    case QImage::Format_ARGB8565_Premultiplied:
        msg = QObject::tr("ARGB 24-bit");
        break;
    case QImage::Format_RGB888:
    case QImage::Format_RGB666:
        msg = QObject::tr("RGB 24-bit");
        break;
    case QImage::Format_BGR888:
        msg = QObject::tr("BGR 24-bit");
        break;
    case QImage::Format_ARGB4444_Premultiplied:
        msg = QObject::tr("ARGB 16-bit");
        break;
    case QImage::Format_BGR30:
        msg = QObject::tr("BGR 32-bit");
        break;
    case QImage::Format_A2BGR30_Premultiplied:
        msg = QObject::tr("ABGR 32-bit");
        break;
    case QImage::Format_Grayscale8:
        msg = QObject::tr("Grayscale 8-bit");
        break;
    case QImage::Format_Grayscale16:
        msg = QObject::tr("Grayscale 16-bit");
        break;
    case QImage::Format_Alpha8:
        msg = QObject::tr("Alpha 8-bit");
        break;
    case QImage::Format_RGBX64: // all 64-bit int formats have 4 channels
    case QImage::Format_RGBA64:
    case QImage::Format_RGBA64_Premultiplied:
        msg = QObject::tr("RGBA 64-bit");
        break;
#if QT_VERSION >= QT_VERSION_CHECK(6, 2, 0)
    case QImage::Format_RGBX16FPx4: // all formats have 4 channels
    case QImage::Format_RGBA16FPx4:
    case QImage::Format_RGBA16FPx4_Premultiplied:
        msg = QObject::tr("RGBA FP16");
        break;
    case QImage::Format_RGBX32FPx4: // all formats have 4 channels
    case QImage::Format_RGBA32FPx4:
    case QImage::Format_RGBA32FPx4_Premultiplied:
        msg = QObject::tr("RGBA FP32");
        break;
#endif
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    case QImage::Format_CMYK8888:
        msg = QObject::tr("CMYK 32-Bit");
        break;
#endif
    }

    return msg;
}

QString DkUtils::colorToCssHex(const QColor &color, bool alpha)
{
    // CSS Color Module 4 hex color
    // https://www.w3.org/TR/css-color-4/#hex-notation

    // NOTE: css hex colors are 8-bpc sRgb
    //       QColor::rgba() converts to ARGB-8888 for wider formats
    if (color.spec() != QColor::Rgb)
        return "";

    QString hex = color.name(); // also uses color.rgba()
    if (alpha)
        hex += QString::number(qAlpha(color.rgba()) | 0x100, 16).right(2);
    return hex.toUpper();
}

QString DkUtils::colorToString(const QColor &col)
{
    return "rgba(" + QString::number(col.red()) + "," + QString::number(col.green()) + "," + QString::number(col.blue())
        + "," + QString::number((float)col.alpha() / 255.0f * 100.0f) + "%)";
}

bool DkUtils::moveToTrash(const QStringList &files)
{
    bool yesToAll = false;
    for (auto &filePath : files) {
        bool ok = false;
        QFileInfo fileInfo(filePath);

        // resolve the path, works around qt bug. See nomacs#1627
        QFile file(fileInfo.canonicalFilePath());

        // delete links first; exists() will fail on a broken symlink
        if (fileInfo.isSymLink()) {
            qInfo() << "[moveToTrash] deleting symlink" << filePath;
            ok = file.remove();
        } else if (!fileInfo.exists()) {
            qWarning() << "[moveToTrash] cannot delete a non-existing file:" << filePath;
            continue;
        } else if (yesToAll) {
            qWarning() << "[moveToTrash] deleting without confirmation:" << filePath;
            ok = true;
        } else {
            qInfo() << "[moveToTrash] moving:" << filePath;
            ok = file.moveToTrash();
            if (ok) {
                qInfo() << "[moveToTrash] moved to:" << file.fileName();
            }
        }

        if (!ok) {
            // clang-format off
            qWarning().nospace() << "[moveToTrash] error:" << file.errorString()
                            << "\n\terror:" << file.error()
                            << "\n\tisFile:" << fileInfo.isFile()
                            << "\n\tfile permissions:" << file.permissions()
                            << "\n\tdir permissions:" << QFileInfo(fileInfo.absolutePath()).permissions()
                            << "\n\towner:" << fileInfo.owner()
                            << "\n\tgroup:" << fileInfo.group();
            // clang-format on
        }

        if (!ok || yesToAll) {
            int result = 0;
            if (yesToAll) {
                result = QMessageBox::YesToAll;
            } else {
                // This is mostly going to show up on Windows, format dialog similar to Explorer.
                // Warning is standard HIG practice for destructive actions
                QMessageBox msgBox( //
                    QMessageBox::Warning,
                    QObject::tr("Delete File Permanently?"),
                    QObject::tr("I could not move this file to the trash.\n"
                                "Would you like to permanently delete this file?\n\n"
                                "%1\n"
                                "Size: %2\n"
                                "Date modified: %3\n\n"
                                "This action cannot be undone.\n")
                        .arg(fileInfo.fileName())
                        .arg(DkUtils::readableByte(fileInfo.size()))
                        .arg(fileInfo.lastModified().toString()),
                    QMessageBox::NoButton,
                    DkUtils::getMainWindow());

                // Don't use the plain "Yes" or "Yes to All" since this is destructive
                QPushButton *deleteButton = msgBox.addButton(QObject::tr("&Delete"), QMessageBox::DestructiveRole);
                QPushButton *deleteAllButton = nullptr;
                if (files.count() > 1)
                    deleteAllButton = msgBox.addButton(QObject::tr("Delete &All"), QMessageBox::DestructiveRole);

                msgBox.addButton(QMessageBox::Cancel);
                msgBox.setDefaultButton(QMessageBox::Cancel);

                result = msgBox.exec();
                QAbstractButton *clicked = msgBox.clickedButton();
                if (clicked) {
                    if (clicked == deleteButton)
                        result = QMessageBox::Yes;
                    if (clicked == deleteAllButton)
                        result = QMessageBox::YesToAll;
                }
            }

            switch (result) {
            case QMessageBox::YesToAll:
                yesToAll = true;
                [[fallthrough]];
            case QMessageBox::Yes:
                ok = file.remove();
                if (!ok) {
                    qWarning() << "[moveToTrash] delete error:" << file.errorString();
                    return false;
                }
                qInfo() << "[moveToTrash] deleted " << file.fileName();
                break;
            default:
                return false;
            }
        }
    }

    return true;
}

QString DkUtils::readableByte(float bytes)
{
    if (bytes >= 1024 * 1024 * 1024) {
        return QString::number(bytes / (1024.0f * 1024.0f * 1024.0f), 'f', 2) + " GB";
    } else if (bytes >= 1024 * 1024) {
        return QString::number(bytes / (1024.0f * 1024.0f), 'f', 2) + " MB";
    } else if (bytes >= 1024) {
        return QString::number(bytes / 1024.0f, 'f', 2) + " KB";
    } else {
        return QString::number(bytes, 'f', 2) + " B";
    }
}

QString DkUtils::cleanFraction(const QString &frac)
{
    QStringList sList = frac.split('/');
    QString cleanFrac = frac;

    if (sList.size() == 2) {
        int nom = sList[0].toInt(); // nominator
        int denom = sList[1].toInt(); // denominator

        // if exposure time is less than a second -> compute the gcd for nice values (1/500 instead of 2/1000)
        if (nom != 0 && denom != 0) {
            // DkMath::gcd() can be negative; keep the sign on the numerator (-1/3 instead of 1/-3)
            int gcd = std::abs(DkMath::gcd(denom, nom));
            if (denom < 0) {
                gcd = -gcd;
            }
            cleanFrac = QString::number(nom / gcd);

            // do not show fractions like 9/1 -> it is more natural to write 9 in these cases
            if (denom / gcd != 1)
                cleanFrac += QString("/") + QString::number(denom / gcd);

            qDebug() << frac << " >> " << cleanFrac;
        }
    }

    return cleanFrac;
}

QString DkUtils::resolveFraction(const QString &frac)
{
    QString result = frac;
    QStringList sList = frac.split('/');

    if (sList.size() == 2) {
        bool nok = false;
        bool dok = false;
        int nom = sList[0].toInt(&nok);
        int denom = sList[1].toInt(&dok);

        if (nok && dok && denom)
            result = QString::number((double)nom / denom);
    }

    return result;
}

QList<QUrl> DkUtils::findUrlsInMimeData(const QMimeData *mimeData)
{
    if (!mimeData) {
        return {};
    }
    if (mimeData->hasUrls()) {
        return filterLoadableUrls(mimeData->urls());
    }
    if (mimeData->hasText()) {
        return findUrlsInTextNewline(mimeData->text());
    }
    return {};
}

QUrl DkUtils::toLoadableUrl(const QUrl &url)
{
    static const QStringList supportedSchemes = QNetworkAccessManager{}.supportedSchemes();

    if (!url.isValid()) {
        qWarning() << "[findUrls] invalid url:" << url;
        return {};
    }

    QString path;
    if (url.isLocalFile()) {
        path = url.toLocalFile();
    } else if (url.scheme() == "vscode-resource") {
        // allow drops from VSCode (i.e. images in README files)
        path = url.path();
    } else if (supportedSchemes.contains(url.scheme())) {
        return url; // remote url, downloaded when loading
    } else {
        // e.g. blob: urls browsers add next to a copied image
        qWarning() << "[findUrls] unsupported scheme:" << url;
        return {};
    }

    DkFileInfo fileInfo{path};
    if (!fileInfo.exists()) {
        // when random text is pasted we assume each line is a file,
        // prevent opening a zillion tabs in this case
        qWarning() << "[findUrls] path does not exist:" << path;
        return {};
    }
    path = fileInfo.path(); // allow fileinfo to clean up the path
    if (url.hasFragment()) {
        // toLocalFile() drops fragment, but it to points to zip member
        path += u'#' + url.fragment();
    }
    return QUrl::fromLocalFile(path);
}

QList<QUrl> DkUtils::filterLoadableUrls(const QList<QUrl> &urls)
{
    QList<QUrl> loadable;
    for (const QUrl &url : urls) {
        const QUrl loadableUrl = toLoadableUrl(url);
        if (loadableUrl.isValid()) {
            loadable.append(loadableUrl);
        }
    }
    return loadable;
}

QList<QUrl> DkUtils::findUrlsInTextNewline(QString text)
{
    QList<QUrl> urls;
    const QStringList lines = text.split(QRegularExpression("\n|\r\n|\r"));
    for (QString line : lines) {
        line = line.trimmed();

        // support quoted paths, e.g. Explorer "Copy As Path", terminal programs
        // assume any internal quote is escaped, but nothing else
        if (line.size() > 2) {
            QChar first = line.front();
            QChar last = line.back();
            for (const QChar quote : {u'"', u'\''}) {
                if (first == quote && last == quote) {
                    line.remove(line.size() - 1, 1);
                    line.remove(0, 1);
                    QChar find[] = {u'\\', quote};
                    QChar replace[] = {quote};
                    line.replace(find, 2, replace, 1);
                    break;
                }
            }
        }

        if (line.isEmpty()) {
            continue;
        }

        // convert backslash to forward; backslash is not compatible with URLs
        // and creates some broken corner cases otherwise
        line.replace(u'\\', u'/');

        // use AssumeLocalFile to support odd file names
        // this will not deduce a non-file scheme from url-like text
        QUrl url = QUrl::fromUserInput(line, QDir::currentPath(), QUrl::AssumeLocalFile);
        url = toLoadableUrl(url);
        if (!url.isValid()) {
            continue;
        }

        urls.append(url);
    }
    return urls;
}

// code from: http://stackoverflow.com/questions/5625884/conversion-of-stdwstring-to-qstring-throws-linker-error
std::wstring DkUtils::qStringToStdWString(const QString &str)
{
#ifdef _MSC_VER
    return std::wstring((const wchar_t *)str.utf16());
#else
    return str.toStdWString();
#endif
}

// code from: http://stackoverflow.com/questions/5625884/conversion-of-stdwstring-to-qstring-throws-linker-error
QString DkUtils::stdWStringToQString(const std::wstring &str)
{
#ifdef _MSC_VER
    return QString::fromUtf16((const char16_t *)str.c_str());
#else
    return QString::fromStdWString(str);
#endif
}

// DkConvertFileName --------------------------------------------------------------------
DkFileNameConverter::DkFileNameConverter(const QString &p)
    : mFrags{}
{
    const QStringView pattern(p);
    qsizetype start = 0;
    Token type = Token::Text;
    std::vector<uint> numbers{};
    FragType fragType = FragType::Text;

    for (qsizetype i = 0; i < pattern.size(); i++) {
        const QChar ch = pattern.at(i);

        if (ch != '<' && ch != '>' && ch != ':') {
            continue;
        }

        QStringView token = pattern.sliced(start, i - start);
        start = i + 1;

        if (ch == '<') {
            if (type != Token::Text) {
                qWarning() << "DkFileNameConverter parse pattern failed: " << pattern
                           << ", expecting token text at index " << i;
                return;
            }
            if (token.size() != 0) {
                mFrags.push_back(Frag{FragType::Text, 0, 0, token.toString(), 0});
            }
            numbers.resize(0);
            type = Token::TagName;

        } else if (ch == '>' || ch == ':') {
            switch (type) {
            case Token::TagName:
                if (token.compare(QString("c")) == 0) {
                    fragType = FragType::FileName;
                } else if (token.compare(QString("d")) == 0) {
                    fragType = FragType::Index;
                } else if (token.compare(QString("old")) == 0) {
                    mFrags.push_back(Frag{FragType::Ext, 0, 0, "", 0});
                    fragType = FragType::Ext;
                } else {
                    qWarning() << "DkFileNameConverter parse pattern failed: " << pattern << ", invalid tag " << token;
                    return;
                }
                break;

            case Token::Number:
                numbers.push_back(token.toUInt());
                break;

            default:
                qWarning() << "DkFileNameConverter parse pattern failed: " << pattern
                           << ", expecting token tag name or number at index " << i;
                return;
            }

            if (ch == '>') {
                switch (fragType) {
                case FragType::FileName:
                    mFrags.push_back(Frag{
                        FragType::FileName,
                        0,
                        0,
                        "",
                        numbers.size() > 0 ? numbers.at(0) : 0,
                    });
                    break;
                case FragType::Index:
                    mFrags.push_back(Frag{
                        FragType::Index,
                        numbers.size() > 0 ? numbers.at(0) + 1 : 0,
                        numbers.size() > 1 ? numbers.at(1) : 0, // Plus 1 because pad n + index 0 counts 1 char
                        "",
                        0,
                    });
                    break;
                default:
                    break;
                }

                type = Token::Text;
            } else {
                type = Token::Number;
            }
        }
    }

    if (pattern.size() > start) {
        if (type != Token::Text) {
            qWarning() << "DkFileNameConverter parse pattern failed: " << pattern << ", expecting token text at index "
                       << pattern.size();
            return;
        }
        QStringView token = pattern.sliced(start, pattern.size() - start);
        mFrags.push_back(Frag{FragType::Text, 0, 0, token.toString(), 0});
    }
}

/**
 * Converts file names with a given pattern (used for e.g. batch rename)
 * The pattern is:
 * <d:3> is replaced with the cIdx value (:3 -> zero padding up to 3 digits)
 * <c:0> int (0 = no change, 1 = to lower, 2 = to upper)
 *
 * if it ends with .jpg we assume a fixed extension.
 * .<old> is replaced with the fileName extension.
 *
 * So a filename could look like this:
 * some-fixed-name-<c:1><d:3>.<old>
 * @return QString
 **/
QString DkFileNameConverter::convert(const QString &file, int index) const
{
    QStringList list{};

    for (const auto &frag : mFrags) {
        switch (frag.type) {
        case FragType::Text:
            list.append(frag.text);
            break;
        case FragType::FileName: {
            const qsizetype sep = file.lastIndexOf('.');

            const QString fileName = sep >= 0 ? file.first(sep) : file;
            if (frag.caseConv == 1) {
                list.append(fileName.toLower());
            } else if (frag.caseConv == 2) {
                list.append(fileName.toUpper());
            } else {
                list.append(fileName);
            }
            break;
        }
        case FragType::Ext:
            list.append(QFileInfo(file).suffix());
            break;
        case FragType::Index:
            list.append(QStringLiteral("%1").arg(index + frag.indexStart, frag.indexDigits, 10, QLatin1Char('0')));
            break;
        }
    }
    return list.join("");
}

// TreeItem --------------------------------------------------------------------
TreeItem::TreeItem(const QVector<QVariant> &data, TreeItem *parent)
{
    parentItem = parent;
    itemData = data;
}

TreeItem::~TreeItem()
{
    clear();
}

void TreeItem::clear()
{
    qDeleteAll(childItems);
    childItems.clear();
}

void TreeItem::remove(int rowIdx)
{
    if (rowIdx < childCount()) {
        delete childItems[rowIdx];
        childItems.remove(rowIdx);
    }
}

void TreeItem::appendChild(TreeItem *item)
{
    childItems.append(item);
}

bool TreeItem::contains(const QRegularExpression &regExp, int column, bool recursive) const
{
    bool found = false;

    if (column == -1) {
        for (int idx = 0; idx < columnCount(); idx++)
            if (contains(regExp, idx))
                return true;

        return false;
    }

    found = data(column).toString().contains(regExp);

    // if the parent contains the key, I am valid too
    TreeItem *p = parent();
    if (!found && p)
        found = p->contains(regExp, column, false); // the parent must not check its kid's again

    // if a child contains the key, I am valid too
    if (!found && recursive) {
        for (int idx = 0; idx < childCount(); idx++) {
            assert(child(idx));
            found = child(idx)->contains(regExp, column, recursive);

            if (found)
                break;
        }
    }

    return found;
}

TreeItem *TreeItem::child(int row) const
{
    if (row < 0 || row >= childItems.size())
        return nullptr;

    return childItems[row];
}

int TreeItem::childCount() const
{
    return childItems.size();
}

int TreeItem::row() const
{
    if (parentItem)
        return parentItem->childItems.indexOf(const_cast<TreeItem *>(this));

    return 0;
}

int TreeItem::columnCount() const
{
    int columns = itemData.size();

    for (int idx = 0; idx < childItems.size(); idx++)
        columns = qMax(columns, childItems[idx]->columnCount());

    return columns;
}

QVariant TreeItem::data(int column) const
{
    if (column >= itemData.size())
        return QVariant();

    return itemData.value(column);
}

void TreeItem::setData(const QVariant &value, int column)
{
    if (column < 0 || column >= itemData.size())
        return;

    // qDebug() << "replacing: " << itemData[0] << " with: " << value;
    itemData.replace(column, value);
}

TreeItem *TreeItem::find(const QVariant &value, int column)
{
    if (column < 0)
        return nullptr;

    if (column < itemData.size() && itemData[column] == value)
        return this;

    for (int idx = 0; idx < childItems.size(); idx++)
        if (TreeItem *child = childItems[idx]->find(value, column))
            return child;

    return nullptr;
}

QStringList TreeItem::parentList() const
{
    QStringList pl;
    parentList(pl);

    return pl;
}

void TreeItem::parentList(QStringList &parentKeys) const
{
    if (parent()) {
        parent()->parentList(parentKeys);
        parentKeys << parent()->data(0).toString();
    }
}

TreeItem *TreeItem::parent() const
{
    return parentItem;
}

void TreeItem::setParent(TreeItem *parent)
{
    parentItem = parent;
}

bool TabMiddleMouseCloser::eventFilter(QObject *obj, QEvent *event)
{
    if (event->type() == QEvent::MouseButtonRelease) {
        const auto *mouseEvent = static_cast<QMouseEvent *>(event);
        if (mouseEvent->button() == Qt::MiddleButton) {
            auto tabbar = static_cast<QTabBar *>(obj);
            for (int i = 0; i < tabbar->count(); i++) {
                QRect tabrect = tabbar->tabRect(i);
                if (tabrect.contains(mouseEvent->pos()))
                    mCallback(i);
            }
            return true;
        }
    }

    return QObject::eventFilter(obj, event);
}
}
