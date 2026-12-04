#pragma once

#include <QMutex>
#include <QObject>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QThreadPool>
#include <QTimer>
#include <QVariantList>
#include <QWindow>

#include <atomic>
#include <cstdint>

struct WallpickerConfig {
    QString wallpaperDir;
    bool notifications = false;
    bool syncMaterialYou = true;
    bool syncKurve = true;
    bool animatedPreview = true;
    int transitionDurationMs = 1100;
    double backdropOpacity = 0.12;
    int wallpaperBlur = 20;
    int targetScreen = 0; // 0 = primary, -1 = all screens
    QString iconFolder = QStringLiteral("folder-open");
    QString iconSearch = QStringLiteral("search");
    QString iconShuffle = QStringLiteral("media-playlist-shuffle");
    QString iconSettings = QStringLiteral("configure");
    QString iconClose = QStringLiteral("window-close");
    QString iconAllColors = QStringLiteral("view-grid");
};

struct WallpaperItem {
    QString path;
    QString uri;
    QString thumb;
    QString thumbUri;
    QString preview;
    QString previewUri;
    QString title;
    QString filename;
    QString category;
    QString kind;
    bool isVideo = false;
    QString colorBucket;
    QString accent;
    qint64 mtime = 0;

    QVariantMap toVariantMap() const;
    QJsonObject toJson() const;
    static WallpaperItem fromJson(const QJsonObject &obj);
};

class WallpaperController : public QObject {
    Q_OBJECT

    Q_PROPERTY(QVariantList wallpapers READ wallpapers NOTIFY wallpapersChanged)
    Q_PROPERTY(int wallpaperCount READ wallpaperCount NOTIFY wallpapersChanged)
    Q_PROPERTY(int modelRevision READ modelRevision NOTIFY wallpapersChanged)
    Q_PROPERTY(QStringList categories READ categories NOTIFY categoriesChanged)
    Q_PROPERTY(bool hasCategories READ hasCategories NOTIFY hasCategoriesChanged)
    Q_PROPERTY(QVariantList colorBuckets READ colorBuckets CONSTANT)
    Q_PROPERTY(QString wallpaperDir READ wallpaperDir NOTIFY wallpaperDirChanged)
    Q_PROPERTY(bool animatedPreviewEnabled READ animatedPreviewEnabled WRITE setAnimatedPreviewEnabled NOTIFY animatedPreviewChanged)
    Q_PROPERTY(bool syncMaterialYou READ syncMaterialYou WRITE setSyncMaterialYou NOTIFY syncMaterialYouChanged)
    Q_PROPERTY(bool syncKurve READ syncKurve WRITE setSyncKurve NOTIFY syncKurveChanged)
    Q_PROPERTY(bool notificationsEnabled READ notificationsEnabled WRITE setNotificationsEnabled NOTIFY notificationsChanged)
    Q_PROPERTY(int transitionDurationMs READ transitionDurationMs WRITE setTransitionDurationMs NOTIFY transitionDurationChanged)
    Q_PROPERTY(double backdropOpacity READ backdropOpacity WRITE setBackdropOpacity NOTIFY backdropOpacityChanged)
    Q_PROPERTY(int wallpaperBlur READ wallpaperBlur WRITE setWallpaperBlur NOTIFY wallpaperBlurChanged)
    Q_PROPERTY(int targetScreen READ targetScreen WRITE setTargetScreen NOTIFY targetScreenChanged)
    Q_PROPERTY(QVariantMap icons READ icons NOTIFY iconsChanged)
    Q_PROPERTY(bool pickingFolder READ pickingFolder NOTIFY pickingFolderChanged)
    Q_PROPERTY(QString selectedCategory READ selectedCategory WRITE setSelectedCategory NOTIFY selectedCategoryChanged)
    Q_PROPERTY(QString selectedColor READ selectedColor WRITE setSelectedColor NOTIFY selectedColorChanged)
    Q_PROPERTY(QString searchQuery READ searchQuery WRITE setSearchQuery NOTIFY searchQueryChanged)
    Q_PROPERTY(int currentIndex READ currentIndex WRITE setCurrentIndex NOTIFY currentIndexChanged)

public:
    explicit WallpaperController(QObject *parent = nullptr);
    ~WallpaperController() override;

    const QVariantList &wallpapers() const { return m_filteredCache; }
    int wallpaperCount() const { return static_cast<int>(m_filteredItems.size()); }
    int modelRevision() const { return m_modelRevision; }
    Q_INVOKABLE QVariantMap itemAt(int index) const;
    QStringList categories() const { return m_categories; }
    bool hasCategories() const { return m_categories.size() > 1; }
    QVariantList colorBuckets() const { return m_colorBuckets; }
    QString wallpaperDir() const { return m_cfg.wallpaperDir; }
    bool animatedPreviewEnabled() const { return m_cfg.animatedPreview; }
    void setAnimatedPreviewEnabled(bool v);
    bool syncMaterialYou() const { return m_cfg.syncMaterialYou; }
    void setSyncMaterialYou(bool v);
    bool syncKurve() const { return m_cfg.syncKurve; }
    void setSyncKurve(bool v);
    bool notificationsEnabled() const { return m_cfg.notifications; }
    void setNotificationsEnabled(bool v);
    int transitionDurationMs() const { return m_cfg.transitionDurationMs; }
    void setTransitionDurationMs(int v);
    double backdropOpacity() const { return m_cfg.backdropOpacity; }
    void setBackdropOpacity(double v);
    int wallpaperBlur() const { return m_cfg.wallpaperBlur; }
    void setWallpaperBlur(int v);
    int targetScreen() const { return m_cfg.targetScreen; }
    void setTargetScreen(int v);
    QVariantMap icons() const;
    bool pickingFolder() const { return m_pickingFolder; }

    QString selectedCategory() const { return m_selectedCategory; }
    void setSelectedCategory(const QString &val);

    QString selectedColor() const { return m_selectedColor; }
    void setSelectedColor(const QString &val);

    QString searchQuery() const { return m_searchQuery; }
    void setSearchQuery(const QString &val);

    int currentIndex() const { return m_currentIndex; }
    void setCurrentIndex(int val);

    void triggerInitialPreview();

    Q_INVOKABLE void requestPreview(const QString &itemPath);
    Q_INVOKABLE void applyByIndex(int idx);
    Q_INVOKABLE void selectRandom();
    Q_INVOKABLE void toggleMaterialYou();
    Q_INVOKABLE void chooseFolder();
    Q_INVOKABLE void clearPreviewCache();
    Q_INVOKABLE void closePicker();
    Q_INVOKABLE void updateBlurRegions(QWindow *window, const QVariantList &rects);

signals:
    void wallpapersChanged();
    void categoriesChanged();
    void hasCategoriesChanged();
    void wallpaperDirChanged();
    void animatedPreviewChanged();
    void syncMaterialYouChanged();
    void syncKurveChanged();
    void notificationsChanged();
    void transitionDurationChanged();
    void backdropOpacityChanged();
    void wallpaperBlurChanged();
    void targetScreenChanged();
    void iconsChanged();
    void pickingFolderChanged();
    void selectedCategoryChanged();
    void selectedColorChanged();
    void searchQueryChanged();
    void currentIndexChanged();
    void previewReady(const QString &path, const QString &uri);
    void requestClose();

private:
    void loadConfig();
    void saveConfig() const;
    void buildIndex();
    void rebuildCategories();
    void refilter();
    void triggerCurrentPreview();
    void applyBlurToPlasma() const;

    static QString cleanCategoryName(const QString &folderName);
    static QPair<QString, QString> classifyColor(const QString &imgPath);
    static bool generateThumbnail(const QString &src, const QString &dest, bool isVideo);
    static bool generateAnimatedPreview(const QString &src, const QString &dest, const std::atomic<bool> *cancelFlag = nullptr);
    static void applyPlasmaWallpaper(const WallpaperItem &item, const WallpickerConfig &cfg);

    WallpickerConfig m_cfg;
    QList<WallpaperItem> m_allItems;
    QList<WallpaperItem> m_filteredItems;
    QVariantList m_filteredCache;
    QStringList m_categories;
    QVariantList m_colorBuckets;

    QString m_selectedCategory = QStringLiteral("All");
    QString m_selectedColor = QStringLiteral("all");
    QString m_searchQuery;
    int m_currentIndex = 0;
    int m_modelRevision = 0;
    bool m_pickingFolder = false;
    bool m_applying = false;

    QTimer m_previewTimer;
    QTimer m_blurTimer;
    std::atomic<bool> m_cancelPreviews{false};
    std::atomic<uint64_t> m_previewGeneration{0};
    QMutex m_previewMutex;
    QSet<QString> m_previewInflight;
    QThreadPool m_previewPool; // Declared last so workers join before mutex/inflight are destroyed
};
