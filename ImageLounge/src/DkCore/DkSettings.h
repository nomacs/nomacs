/*******************************************************************************************************
 DkSettings.h
 Created on:	07.07.2011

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

#pragma once

#include <QBitArray>
#include <QColor>
#include <QDate>
#include <QSettings>
#include <QVector>

#include "nmc_config.h"

class QTextStream;
class QTranslator;

namespace nmc
{
Q_NAMESPACE
enum class SortMode {
    filename,
    file_size,
    date_created,
    date_modified,
    random,
};
Q_ENUM_NS(SortMode)

// Load an enum registered with metatype system; invalid/missing value->defaultValue
template<typename Enum>
DllCoreExport Enum settingToEnum(const QSettings &settings, const char *key, Enum defaultValue);

// Store an enum registered with metatype system; the storage type is <int> for backwards-compatibility
template<typename Enum>
DllCoreExport void enumToSetting(Enum value, QSettings &settings, const char *key);

/**
 * @brief Wrap QSettings to override format and location of settings file
 * @note The settings format must be Ini or else backup/restore and other functions are broken,
 *       see usages of DkSettings::settingsPath()
 * @details
 * Windows: read from "settings.ini", searching for it in a few spots.
 *   <nomacs.exe path>\..\settings.ini => portable settings/override settings
 *       or
 *   C:\Users\<User>\AppData\...\nomacs\ImageLounge\settings.ini
 *
 * Linux/Others: read from system default location, but force to use .ini format.
 *   the file extension might be .conf or .ini
 */
class DllCoreExport DefaultSettings : public QSettings
{
public:
    DefaultSettings();
};

class DllCoreExport DkFileFilterHandling
{
public:
    DkFileFilterHandling() = default;
    void registerNomacs(bool showDefaultApps = false);
    void registerFileType(const QString &filterString, const QString &attribute, bool add);
    void showDefaultSoftware() const;

    static void registerFileAssociations();
    static void printFormats(QTextStream &out, const QString &outFormat);

protected:
    QString registerProgID(const QString &ext, const QString &friendlyName, bool add);
    void registerExtension(const QString &ext, const QString &progKey, bool add);
    void setAsDefaultApp(const QString &ext, const QString &progKey, bool defaultApp);
    void registerDefaultApp(const QString &ext, const QString &progKey, bool defaultApp);
    QString getIconID(const QString &ext) const;

    QStringList getExtensions(const QString &filter) const;
    QStringList getExtensions(const QString &filter, QString &friendlyName) const;
};

class DllCoreExport DkSettings
{
public:
    DkSettings();

    enum modes {
        mode_fullscreen_offset = 3,
        mode_default = 0,
        mode_frameless = 1,
        mode_contrast = 2,
        mode_default_fullscreen = mode_default + mode_fullscreen_offset,
        mode_frameless_fullscreen = mode_frameless + mode_fullscreen_offset,
        mode_contrast_fullscreen = mode_contrast + mode_fullscreen_offset,
        mode_end
    };

    static bool modeIsValid(int mode)
    {
        return mode >= mode_default && mode < mode_end;
    }

    static bool modeIsFullscreen(int mode)
    {
        return mode >= mode_fullscreen_offset;
    }

    static int normalMode(int mode)
    {
        return modeIsFullscreen(mode) ? mode - mode_fullscreen_offset : mode;
    }

    static int fullscreenMode(int mode)
    {
        return modeIsFullscreen(mode) ? mode : mode + mode_fullscreen_offset;
    }

    enum rawThumb {
        raw_thumb_always,
        raw_thumb_if_large,
        raw_thumb_never,

        raw_thumb_end,
    };

    enum keepZoom {
        zoom_always_keep, // keep prev image zoom
        zoom_keep_same_size, // keep if prev image size is the same
        zoom_never_keep, // zoom to fit, disallow scale > 100%
        zoom_always_fit, // zoom to fit, allow scale > 100%
        zoom_end,
    };

    enum keepZoomKeepSameSizeFallback {
        kzkss_fallback_fit_bigger_or_reset,
        kzkss_fallback_always_fit,
        kzkss_fallback_end,
    };

    enum TransitionMode {
        trans_appear,
        trans_fade,
        trans_swipe,

        trans_end
    };

    enum LoadSaveMode {
        ls_load,
        ls_load_to_tab,
        ls_do_nothing,

        ls,
        end
    };

    struct App {
        bool showToolBar;
        bool showMenuBar;
        bool showStatusBar;
        bool showMovieToolBar;
        QBitArray showFilePreview;
        QBitArray showFileInfoLabel;
        QBitArray showPlayer;
        QBitArray showMetaData;
        QBitArray showHistogram;
        QBitArray showOverview;
        QBitArray showScroller;
        QBitArray showComment;
        QBitArray showExplorer;
        QBitArray showMetaDataDock;
        QBitArray showEditDock;
        QBitArray showHistoryDock;
        QBitArray showLogDock;
        bool showRecentFiles;
        bool useLogFile;
        int appMode;
        int currentAppMode;
        bool privateMode;
        bool advancedSettings;
        bool closeOnEsc;
        bool closeOnMiddleMouse;
        bool closeOnLastTabClosed;
        bool hideAllPanels;

        int defaultJpgQuality;

        QStringList browseFilters;
        QStringList registerFilters;

        QStringList fileFilters; // just the filters
        QStringList openFilters; // for open dialog
        QStringList saveFilters; // for save dialog
        QStringList rawFilters;
        QStringList containerFilters;
        QString containerRawFilters;

        bool singleInstance; // use the same process for each open file
        bool openNewTab; // files added from file/open create new tab
    };

    struct Display {
        int keepZoom;
        int keepZoomKeepSameSizeFallback;
        bool invertZoom;
        bool tpPattern;
        bool showNavigation;
        QString themeName;
        QString stylePlugin;
        QColor highlightColor;
        QColor hudBgColor;
        QColor bgColor;
        QColor bgColorFrameless;
        QColor hudFgdColor;
        QColor iconColor;
        QColor fgColor;
        QColor hudHighlightColor;
        QColor hudHighlightLightColor;

        // theme colors, cannot be modified by user; only valid after applyTheme()
        QColor themeFgdColor;
        QColor themeBgdColor;
        QColor themeIconColor;

        // if false, the user has customized a color in prefs and we do not use the theme color
        bool defaultForegroundColor;
        bool defaultBackgroundColor;
        bool defaultIconColor;

        int thumbSize; // ribbon thumbnail size
        int iconSize;
        int thumbPreviewSize;
        bool highQualityThumbs; // grid thumbnail size

        // bool saveThumb;
        int interpolateZoomLevel;
        bool showCrop;
        bool antiAliasing;
        bool highQualityAntiAliasing;
        bool showBorder;
        bool displaySquaredThumbs;
        bool showThumbLabel;
        bool showScrollBars;

        TransitionMode transition;
        bool alwaysAnimate;
        float animationDuration;

        int histogramStyle;
        int histogramScale;
        bool animateWidgets; // animate hide/show of widgets/panels/etc

        int targetColorSpace; // -1==auto, 0==disable, 1-49==NamedColorSpace, 50-99==custom, 100-999==user icc profile
        QStringList iccProfiles; // paths to icc profiles
    };

    struct Global {
        int skipImgs;
        int numFiles;
        bool loop;
        bool scanSubFolders;

        QString lastSaveDir;
        QStringList recentFiles;
        QStringList recentFolders;
        QStringList pinnedFiles;
        bool logRecentFiles;
        bool checkOpenDuplicates;
        bool openDirShowFirstImage; // show first image when opening dir, otherwise show thumbs
        bool extendedTabs;
        bool askToSaveDeletedFiles;
        QString tmpPath;
        QString language;
        QStringList searchHistory;

        Qt::KeyboardModifier altMod;
        Qt::KeyboardModifier ctrlMod;
        bool zoomOnWheel;
        bool horZoomSkips;
        bool doubleClickForFullscreen;
        bool showLogoImage;

        QString setupPath;
        QString setupVersion;
        int numThreads;

        SortMode sortMode;
        Qt::SortOrder sortDir;
        quint32 sortSeed;
        QString pluginsDir;

        qulonglong sessionId;
        QString lastManipulatorId; // action id of last manipulator used
    };

    struct SlideShow {
        int filter;
        float time;
        bool showPlayer;
        bool silentFullscreen;
        QBitArray display;
        QColor backgroundColor;
        bool defaultBgdColor;
        QColor themeBgdColor;
        float moveSpeed;
    };
    struct Sync {
        bool checkForUpdates;
        bool updateDialogShown;
        bool disableUpdateInteraction;
        QDate lastUpdateCheck;
        bool syncAbsoluteTransform;
        bool switchModifier;
        bool syncActions;
    };
    struct MetaData {
        bool ignoreExifOrientation;
        bool saveExifOrientation;
    };

    struct Resources {
        float cacheMemory;
        float historyMemory;
        bool nativeDialog;
        int maxImagesCached;
        bool waitForLastImg;
        bool filterRawImages;
        bool filterDuplicats;
        int loadRawThumb;
        QString preferredExtension;
        bool gammaCorrection;
        int loadSavedImage;

        int maxThumbSize; // max thumbnail size to load (scaled above this size is blurring)
        int thumbThreads; // number of thumbnail loading threads
        int thumbCacheMemory; // MiB, 0=disable, thumb memory cache (not including QPixmap cache)
        int thumbDiskSpace; // MiB, max cache on disk after trimming
        bool preloadThumbs; // preload thumbs before they need to be painted
        bool sharedThumbs; // if true, thumbs are shared with the system thumbnailer
        bool thumbDiskCache; // if true, thumbs are saved to disk cache
        bool cleanupThumbCache; // if true, cleanup disk cache at startup

        int maxImageAlloc; // MiB, max memory used for a single image
    };

    enum DisplayItems {
        display_file_name,
        display_creation_date,
        display_file_rating,

        display_end
    };

    QStringList translatedCamData() const;
    QStringList translatedDescriptionData() const;

    void initFileFilters();
    void loadTranslation(const QString &fileName, QTranslator &translator);
    QStringList getTranslationDirs();

    void load();
    void load(QSettings &settings, bool defaults = false);
    void loadHistory();
    void save(bool force = false);
    void save(QSettings &settings, bool force = false);
    void saveHistory();
    void setToDefaultSettings();
    void setNumThreads(int numThreads);

    bool isPortable() const;
    QString settingsPath() const;

    double dpiScaleFactor(QWidget *w = nullptr) const;
    int effectiveIconSize(QWidget *w = nullptr) const;
    int effectiveThumbSize(QWidget *w = nullptr) const;

    App &app();
    Global &global();
    Display &display();
    SlideShow &slideShow();
    Sync &sync();
    MetaData &metaData();
    Resources &resources();

    const Display &defaultDisplay() const
    {
        return display_default;
    }

protected:
    QStringList scamDataDesc;
    QStringList sdescriptionDesc;

    // current settings
    App app_p;
    Global global_p;
    Display display_p;
    SlideShow slideShow_p;
    Sync sync_p;
    MetaData meta_p;
    Resources resources_p;

    // saved settings
    App app_d;
    Global global_d;
    Display display_d;
    SlideShow slideShow_d;
    Sync sync_d;
    MetaData meta_d;
    Resources resources_d;

    // app defaults
    Display display_default;

    void init();

    void applyDefaultsFromFile();
    void copySettings(const QSettings &src, QSettings &dst) const;
    QString getDefaultSettingsFile() const;

    QString mSettingsPath;
};

class DllCoreExport DkSettingsManager
{
public:
    static DkSettingsManager &instance();
    ~DkSettingsManager();

    // singleton
    DkSettingsManager(DkSettingsManager const &) = delete;
    void operator=(DkSettingsManager const &) = delete;

    static DkSettings &param(); // convenience
    // QSettings& qSettings();
    DkSettings &settings(); // rename
    void init();

    static void importSettings(const QString &settingsPath);

private:
    DkSettingsManager();

    // QSettings* mSettings = 0;
    DkSettings *mParams = nullptr;
};

class DkZoomConfig
{
public:
    static DkZoomConfig &instance();
    ~DkZoomConfig();

    // singleton
    DkZoomConfig(DkZoomConfig const &) = delete;
    void operator=(DkZoomConfig const &) = delete;

    double nextFactor(double currentFactor, double delta) const;
    QVector<double> defaultLevels() const;

    bool useLevels() const;
    void setUseLevels(bool useLevels);

    bool setLevels(const QString &levelStr);
    QString levelsToString() const;

    void setLevelsToDefault();

    static bool checkLevels(const QVector<double> &levels);

private:
    QVector<double> mLevels;
    bool mUseLevels = false;

    DkZoomConfig();
    void loadSettings(QSettings &settings);
    void saveSettings(QSettings &settings) const;
};

}
