#include "WallpaperController.h"
#include "ThemeSync.h"

#include <KWindowEffects>

#include <QCryptographicHash>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRandomGenerator>
#include <QRegion>
#include <QSaveFile>
#include <QStandardPaths>
#include <QThread>
#include <QUrl>
#include <QtConcurrent>

#include <algorithm>
#include <array>
#include <cmath>

namespace {

constexpr int kColorClassifyVersion = 2;

const QSet<QString> kVideoExts = {
    QStringLiteral("mp4"), QStringLiteral("mkv"), QStringLiteral("webm"), QStringLiteral("mov")
};
const QSet<QString> kImageExts = {
    QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg"), QStringLiteral("webp")
};

QString configDirPath() {
    const QString base = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    return (base.isEmpty() ? (QDir::homePath() + QStringLiteral("/.config")) : base) + QStringLiteral("/wallpicker");
}

QString configFilePath() {
    return configDirPath() + QStringLiteral("/config.json");
}

QString cacheDirPath() {
    const QString base = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation);
    return (base.isEmpty() ? (QDir::homePath() + QStringLiteral("/.cache")) : base) + QStringLiteral("/wallpicker");
}

bool videoPluginSupportsImages() {
    const QStringList dataDirs = QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation);
    for (const QString &dir : dataDirs) {
        QFile f(dir + QStringLiteral("/plasma/wallpapers/luisbocanegra.smart.video.wallpaper.reborn/contents/ui/VideoPlayer.qml"));
        if (f.open(QIODevice::ReadOnly)) {
            if (f.readAll().contains("isImageSource")) {
                return true;
            }
        }
    }
    return false;
}

QString thumbsDirPath() {
    return cacheDirPath() + QStringLiteral("/thumbs");
}

QString previewsDirPath() {
    return cacheDirPath() + QStringLiteral("/previews");
}

QString indexFilePath() {
    return cacheDirPath() + QStringLiteral("/index.json");
}

QString lastSelectedPathFile() {
    return cacheDirPath() + QStringLiteral("/last_selected.txt");
}

QString jsonEscape(const QString &s) {
    QString out = QString::fromUtf8(QJsonDocument(QJsonArray{s}).toJson(QJsonDocument::Compact)).mid(1).chopped(1);
    out.replace(QChar(0x2028), QStringLiteral("\\u2028"));
    out.replace(QChar(0x2029), QStringLiteral("\\u2029"));
    return out;
}

QStringList collectWallpaperFiles(const QString &rootDir) {
    QStringList files;
    QSet<QString> visitedDirs;
    QStringList stack{rootDir};

    while (!stack.isEmpty()) {
        const QString dirPath = stack.takeLast();
        const QString canon = QFileInfo(dirPath).canonicalFilePath();
        if (canon.isEmpty() || visitedDirs.contains(canon))
            continue;
        visitedDirs.insert(canon);

        const QDir dir(dirPath);
        const auto entries = dir.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
        for (const QFileInfo &fi : entries) {
            if (fi.isDir()) {
                stack.append(fi.filePath());
            } else if (fi.isFile()) {
                const QString ext = fi.suffix().toLower();
                if (kVideoExts.contains(ext) || kImageExts.contains(ext)) {
                    files.append(fi.filePath());
                }
            }
        }
    }
    std::sort(files.begin(), files.end());
    return files;
}

QString titleCase(const QString &raw) {
    QString s = raw;
    s.replace(QLatin1Char('-'), QLatin1Char(' '));
    s.replace(QLatin1Char('_'), QLatin1Char(' '));
    QStringList words = s.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    for (QString &w : words) {
        if (!w.isEmpty()) {
            w[0] = w[0].toUpper();
        }
    }
    return words.join(QLatin1Char(' '));
}

} // namespace

QVariantMap WallpaperItem::toVariantMap() const {
    return {
        {QStringLiteral("path"), path},
        {QStringLiteral("uri"), uri},
        {QStringLiteral("thumb"), thumb},
        {QStringLiteral("thumbUri"), thumbUri},
        {QStringLiteral("preview"), preview},
        {QStringLiteral("previewUri"), previewUri},
        {QStringLiteral("title"), title},
        {QStringLiteral("filename"), filename},
        {QStringLiteral("category"), category},
        {QStringLiteral("kind"), kind},
        {QStringLiteral("isVideo"), isVideo},
        {QStringLiteral("colorBucket"), colorBucket},
        {QStringLiteral("accent"), accent},
    };
}

QJsonObject WallpaperItem::toJson() const {
    return {
        {QStringLiteral("path"), path},
        {QStringLiteral("uri"), uri},
        {QStringLiteral("thumb"), thumb},
        {QStringLiteral("thumbUri"), thumbUri},
        {QStringLiteral("preview"), preview},
        {QStringLiteral("previewUri"), previewUri},
        {QStringLiteral("title"), title},
        {QStringLiteral("filename"), filename},
        {QStringLiteral("category"), category},
        {QStringLiteral("kind"), kind},
        {QStringLiteral("isVideo"), isVideo},
        {QStringLiteral("colorBucket"), colorBucket},
        {QStringLiteral("accent"), accent},
        {QStringLiteral("mtime"), mtime},
        {QStringLiteral("cv"), kColorClassifyVersion},
    };
}

WallpaperItem WallpaperItem::fromJson(const QJsonObject &obj) {
    WallpaperItem it;
    it.path = obj.value(QStringLiteral("path")).toString();
    it.uri = obj.value(QStringLiteral("uri")).toString();
    it.thumb = obj.value(QStringLiteral("thumb")).toString();
    it.thumbUri = obj.value(QStringLiteral("thumbUri")).toString();
    it.preview = obj.value(QStringLiteral("preview")).toString();
    it.previewUri = obj.value(QStringLiteral("previewUri")).toString();
    it.title = obj.value(QStringLiteral("title")).toString();
    it.filename = obj.value(QStringLiteral("filename")).toString();
    it.category = obj.value(QStringLiteral("category")).toString();
    it.kind = obj.value(QStringLiteral("kind")).toString();
    it.isVideo = obj.value(QStringLiteral("isVideo")).toBool();
    it.colorBucket = obj.value(QStringLiteral("colorBucket")).toString();
    it.accent = obj.value(QStringLiteral("accent")).toString();
    it.mtime = static_cast<qint64>(obj.value(QStringLiteral("mtime")).toDouble());
    return it;
}

WallpaperController::WallpaperController(QObject *parent)
    : QObject(parent) {
    m_colorBuckets = {
        QVariantMap{{QStringLiteral("id"), QStringLiteral("all")}, {QStringLiteral("label"), QStringLiteral("All")}, {QStringLiteral("hex"), QStringLiteral("#00000000")}},
        QVariantMap{{QStringLiteral("id"), QStringLiteral("neutral")}, {QStringLiteral("label"), QStringLiteral("Mono")}, {QStringLiteral("hex"), QStringLiteral("#8A929E")}},
        QVariantMap{{QStringLiteral("id"), QStringLiteral("red")}, {QStringLiteral("label"), QStringLiteral("Red")}, {QStringLiteral("hex"), QStringLiteral("#E05260")}},
        QVariantMap{{QStringLiteral("id"), QStringLiteral("orange")}, {QStringLiteral("label"), QStringLiteral("Orange")}, {QStringLiteral("hex"), QStringLiteral("#E88B44")}},
        QVariantMap{{QStringLiteral("id"), QStringLiteral("yellow")}, {QStringLiteral("label"), QStringLiteral("Yellow")}, {QStringLiteral("hex"), QStringLiteral("#E6C74C")}},
        QVariantMap{{QStringLiteral("id"), QStringLiteral("green")}, {QStringLiteral("label"), QStringLiteral("Green")}, {QStringLiteral("hex"), QStringLiteral("#4EBE7A")}},
        QVariantMap{{QStringLiteral("id"), QStringLiteral("cyan")}, {QStringLiteral("label"), QStringLiteral("Cyan")}, {QStringLiteral("hex"), QStringLiteral("#3CC5C9")}},
        QVariantMap{{QStringLiteral("id"), QStringLiteral("blue")}, {QStringLiteral("label"), QStringLiteral("Blue")}, {QStringLiteral("hex"), QStringLiteral("#3C8CE7")}},
        QVariantMap{{QStringLiteral("id"), QStringLiteral("purple")}, {QStringLiteral("label"), QStringLiteral("Purple")}, {QStringLiteral("hex"), QStringLiteral("#9B66E0")}},
        QVariantMap{{QStringLiteral("id"), QStringLiteral("pink")}, {QStringLiteral("label"), QStringLiteral("Pink")}, {QStringLiteral("hex"), QStringLiteral("#E26CA8")}},
    };

    m_previewPool.setMaxThreadCount(2);
    m_previewTimer.setSingleShot(true);
    m_previewTimer.setInterval(120);
    connect(&m_previewTimer, &QTimer::timeout, this, &WallpaperController::triggerCurrentPreview);

    m_blurTimer.setSingleShot(true);
    m_blurTimer.setInterval(60);
    connect(&m_blurTimer, &QTimer::timeout, this, [this]() {
        saveConfig();
        applyBlurToPlasma();
    });

    loadConfig();
    buildIndex();
    rebuildCategories();
    m_filteredItems = m_allItems;
    m_filteredCache.reserve(m_filteredItems.size());
    for (const auto &it : m_filteredItems) {
        m_filteredCache.append(it.toVariantMap());
    }
    m_currentIndex = m_filteredItems.isEmpty() ? 0 : static_cast<int>(m_filteredItems.size()) / 2;

    QFile lastFile(lastSelectedPathFile());
    if (lastFile.open(QIODevice::ReadOnly)) {
        const QString lastPath = QString::fromUtf8(lastFile.readAll()).trimmed();
        for (int i = 0; i < m_filteredItems.size(); ++i) {
            if (m_filteredItems[i].path == lastPath) {
                m_currentIndex = i;
                break;
            }
        }
    }
}

WallpaperController::~WallpaperController() {
    m_previewTimer.stop();
    if (m_blurTimer.isActive()) {
        m_blurTimer.stop();
        saveConfig();
    }
    m_cancelPreviews.store(true, std::memory_order_relaxed);
    m_previewPool.clear();
    m_previewPool.waitForDone();
}

void WallpaperController::loadConfig() {
    QDir().mkpath(configDirPath());
    m_cfg.wallpaperDir = QDir::homePath() + QStringLiteral("/.local/share/Wallpapers");

    QFile f(configFilePath());
    if (f.open(QIODevice::ReadOnly)) {
        const auto doc = QJsonDocument::fromJson(f.readAll());
        if (doc.isObject()) {
            const auto obj = doc.object();
            if (obj.contains(QStringLiteral("wallpaper_dir"))) {
                QString dir = obj.value(QStringLiteral("wallpaper_dir")).toString().trimmed();
                if (dir.startsWith(QStringLiteral("~/")))
                    dir = QDir::homePath() + dir.mid(1);
                if (!dir.isEmpty())
                    m_cfg.wallpaperDir = QDir::cleanPath(dir);
            }
            if (obj.contains(QStringLiteral("notifications")))
                m_cfg.notifications = obj.value(QStringLiteral("notifications")).toBool(false);
            if (obj.contains(QStringLiteral("sync_material_you")))
                m_cfg.syncMaterialYou = obj.value(QStringLiteral("sync_material_you")).toBool(true);
            if (obj.contains(QStringLiteral("sync_kurve")))
                m_cfg.syncKurve = obj.value(QStringLiteral("sync_kurve")).toBool(true);
            if (obj.contains(QStringLiteral("animated_preview")))
                m_cfg.animatedPreview = obj.value(QStringLiteral("animated_preview")).toBool(true);
            if (obj.contains(QStringLiteral("transition_duration_ms")))
                m_cfg.transitionDurationMs = std::clamp(obj.value(QStringLiteral("transition_duration_ms")).toInt(1100), 300, 2500);
            if (obj.contains(QStringLiteral("backdrop_opacity")))
                m_cfg.backdropOpacity = std::clamp(obj.value(QStringLiteral("backdrop_opacity")).toDouble(0.12), 0.0, 0.75);
            if (obj.contains(QStringLiteral("wallpaper_blur")))
                m_cfg.wallpaperBlur = std::clamp(obj.value(QStringLiteral("wallpaper_blur")).toInt(20), 0, 64);
            if (obj.contains(QStringLiteral("target_screen")))
                m_cfg.targetScreen = std::max(-1, obj.value(QStringLiteral("target_screen")).toInt(0));
            if (obj.value(QStringLiteral("icons")).isObject()) {
                const auto ic = obj.value(QStringLiteral("icons")).toObject();
                if (ic.contains(QStringLiteral("folder"))) m_cfg.iconFolder = ic.value(QStringLiteral("folder")).toString(m_cfg.iconFolder);
                if (ic.contains(QStringLiteral("search"))) m_cfg.iconSearch = ic.value(QStringLiteral("search")).toString(m_cfg.iconSearch);
                if (ic.contains(QStringLiteral("shuffle"))) m_cfg.iconShuffle = ic.value(QStringLiteral("shuffle")).toString(m_cfg.iconShuffle);
                if (ic.contains(QStringLiteral("settings"))) m_cfg.iconSettings = ic.value(QStringLiteral("settings")).toString(m_cfg.iconSettings);
                if (ic.contains(QStringLiteral("close"))) m_cfg.iconClose = ic.value(QStringLiteral("close")).toString(m_cfg.iconClose);
                if (ic.contains(QStringLiteral("all_colors"))) m_cfg.iconAllColors = ic.value(QStringLiteral("all_colors")).toString(m_cfg.iconAllColors);
            }
        }
    } else {
        if (!QDir(m_cfg.wallpaperDir).exists()) {
            const QString alt = QDir::homePath() + QStringLiteral("/Pictures/Wallpapers");
            if (QDir(alt).exists()) {
                m_cfg.wallpaperDir = alt;
            }
        }
        saveConfig();
    }
}

void WallpaperController::saveConfig() const {
    QDir().mkpath(configDirPath());
    QJsonObject ic{
        {QStringLiteral("folder"), m_cfg.iconFolder},
        {QStringLiteral("search"), m_cfg.iconSearch},
        {QStringLiteral("shuffle"), m_cfg.iconShuffle},
        {QStringLiteral("settings"), m_cfg.iconSettings},
        {QStringLiteral("close"), m_cfg.iconClose},
        {QStringLiteral("all_colors"), m_cfg.iconAllColors},
    };
    QJsonObject obj{
        {QStringLiteral("wallpaper_dir"), m_cfg.wallpaperDir},
        {QStringLiteral("notifications"), m_cfg.notifications},
        {QStringLiteral("sync_material_you"), m_cfg.syncMaterialYou},
        {QStringLiteral("sync_kurve"), m_cfg.syncKurve},
        {QStringLiteral("animated_preview"), m_cfg.animatedPreview},
        {QStringLiteral("transition_duration_ms"), m_cfg.transitionDurationMs},
        {QStringLiteral("backdrop_opacity"), m_cfg.backdropOpacity},
        {QStringLiteral("wallpaper_blur"), m_cfg.wallpaperBlur},
        {QStringLiteral("target_screen"), m_cfg.targetScreen},
        {QStringLiteral("icons"), ic},
    };
    QSaveFile f(configFilePath());
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(obj).toJson(QJsonDocument::Indented));
        f.commit();
    }
}

QString WallpaperController::cleanCategoryName(const QString &folderName) {
    QString name = folderName;
    name.replace(QLatin1Char('_'), QLatin1Char(' '));
    name.replace(QLatin1Char('-'), QLatin1Char(' '));
    const QStringList parts = name.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (parts.size() >= 2 && parts[0].compare(QStringLiteral("anime"), Qt::CaseInsensitive) == 0) {
        return titleCase(parts[1]);
    }
    if (parts.size() >= 2) {
        const QString last = parts.last().toLower();
        if (last == QStringLiteral("city") || last == QStringLiteral("wallpapers") || last == QStringLiteral("wallpaper")) {
            return titleCase(parts[0]);
        }
    }
    return titleCase(name);
}

QPair<QString, QString> WallpaperController::classifyColor(const QString &imgPath) {
    QImage img(imgPath);
    if (img.isNull()) {
        return {QStringLiteral("neutral"), QStringLiteral("#C8D0DC")};
    }
    img = img.scaled(64, 64, Qt::IgnoreAspectRatio, Qt::FastTransformation)
              .convertToFormat(QImage::Format_RGB32);

    struct HueBin {
        double weight = 0.0;
        double r = 0.0;
        double g = 0.0;
        double b = 0.0;
        int count = 0;
    };
    std::array<HueBin, 36> bins{}; // 10 degrees per hue bin
    int visiblePixels = 0;
    int chromaticPixels = 0;

    const int xMin = img.width() / 5;
    const int xMax = (img.width() * 4) / 5;
    const int yMin = img.height() / 5;
    const int yMax = (img.height() * 4) / 5;

    for (int y = 0; y < img.height(); ++y) {
        const auto *line = reinterpret_cast<const QRgb *>(img.constScanLine(y));
        const bool inCenterY = (y >= yMin && y <= yMax);
        for (int x = 0; x < img.width(); ++x) {
            const int r = qRed(line[x]);
            const int g = qGreen(line[x]);
            const int b = qBlue(line[x]);
            QColor c(r, g, b);
            float h = 0.0f, s = 0.0f, v = 0.0f;
            c.getHsvF(&h, &s, &v);
            if (v < 0.08f)
                continue;
            visiblePixels++;
            if (h < 0.0f || s < 0.14f || v < 0.12f)
                continue;
            chromaticPixels++;
            const int binIdx = std::clamp(static_cast<int>(h * 36.0f), 0, 35);
            const double centerWeight = (inCenterY && x >= xMin && x <= xMax) ? 1.35 : 1.0;
            const double w = std::pow(static_cast<double>(s), 2.4)
                * (0.25 + 0.75 * static_cast<double>(v))
                * centerWeight;
            bins[binIdx].weight += w;
            bins[binIdx].r += r * w;
            bins[binIdx].g += g * w;
            bins[binIdx].b += b * w;
            bins[binIdx].count++;
        }
    }

    // If >88% of visible pixels are neutral/monochrome/dark-gray, keep clean monochrome silver
    if (visiblePixels == 0 || chromaticPixels < std::max(24, visiblePixels * 12 / 100)) {
        return {QStringLiteral("neutral"), QStringLiteral("#C8D0DC")};
    }

    int bestBin = 0;
    double bestWeight = -1.0;
    for (int i = 0; i < 36; ++i) {
        // Smooth over adjacent hue neighbors to avoid bin-boundary splitting
        const double smoothed = bins[i].weight + 0.35 * (bins[(i + 35) % 36].weight + bins[(i + 1) % 36].weight);
        if (smoothed > bestWeight && bins[i].weight > 0.0 && bins[i].count >= 6) {
            bestWeight = smoothed;
            bestBin = i;
        }
    }
    if (bestWeight < 0.0) {
        return {QStringLiteral("neutral"), QStringLiteral("#C8D0DC")};
    }

    const HueBin &win = bins[bestBin];
    QColor bestColor(
        std::clamp(qRound(win.r / win.weight), 0, 255),
        std::clamp(qRound(win.g / win.weight), 0, 255),
        std::clamp(qRound(win.b / win.weight), 0, 255));

    int hDeg = 0, s = 0, v = 0;
    bestColor.getHsv(&hDeg, &s, &v);
    if (s < 36 || hDeg < 0) {
        return {QStringLiteral("neutral"), QStringLiteral("#C8D0DC")};
    }

    // Lift very dark accents for legible card borders, halos, and Kurve bars
    float fh = 0.0f, fs = 0.0f, fl = 0.0f;
    bestColor.getHslF(&fh, &fs, &fl);
    const QColor displayAccent = (fh >= 0.0f)
        ? QColor::fromHslF(fh, std::clamp(fs, 0.36f, 0.88f), std::clamp(fl, 0.52f, 0.74f))
        : bestColor;
    const QString accentHex = displayAccent.name();

    QString bucket = QStringLiteral("pink");
    if (hDeg < 15 || hDeg >= 342) {
        bucket = QStringLiteral("red");
    } else if (hDeg < 40) {
        bucket = QStringLiteral("orange");
    } else if (hDeg < 70) {
        bucket = QStringLiteral("yellow");
    } else if (hDeg < 155) {
        bucket = QStringLiteral("green");
    } else if (hDeg < 195) {
        bucket = QStringLiteral("cyan");
    } else if (hDeg < 252) {
        bucket = QStringLiteral("blue");
    } else if (hDeg < 305) {
        bucket = QStringLiteral("purple");
    }
    return {bucket, accentHex};
}

bool WallpaperController::generateThumbnail(const QString &src, const QString &dest, bool isVideo) {
    QDir().mkpath(QFileInfo(dest).absolutePath());
    const QString tmp = dest + QStringLiteral(".tmp.jpg");
    if (isVideo) {
        const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
        if (ffmpeg.isEmpty())
            return false;
        auto run = [&](const QString &ss) {
            QStringList args = {
                QStringLiteral("-y"), QStringLiteral("-ss"), ss,
                QStringLiteral("-i"), src,
                QStringLiteral("-vframes"), QStringLiteral("1"),
                QStringLiteral("-vf"), QStringLiteral("scale=-2:480:flags=lanczos"),
                QStringLiteral("-q:v"), QStringLiteral("3"),
                tmp, QStringLiteral("-loglevel"), QStringLiteral("error")
            };
            const int rc = QProcess::execute(ffmpeg, args);
            return rc == 0 && QFileInfo(tmp).size() > 0;
        };
        if (run(QStringLiteral("1.5")) || run(QStringLiteral("0"))) {
            QFile::remove(dest);
            return QFile::rename(tmp, dest);
        }
        QFile::remove(tmp);
        return false;
    }

    QImageReader reader(src);
    reader.setAutoTransform(true);
    // Let the decoder downscale big images while reading (libjpeg DCT scaling), instead of
    // decoding a full 4K/8K frame only to shrink it to 960x480. Decode at 2x the thumbnail
    // bound so the final smooth scale keeps its quality. scaledSize is applied before the
    // EXIF rotation, so swap axes for 90/270 degree images.
    const QSize rawSize = reader.size();
    if (rawSize.isValid()) {
        const bool rotated = reader.transformation() & QImageIOHandler::TransformationRotate90;
        const QSize shown = rotated ? rawSize.transposed() : rawSize;
        const QSize decodeBound(960 * 2, 480 * 2);
        if (shown.width() > decodeBound.width() || shown.height() > decodeBound.height()) {
            const QSize target = shown.scaled(decodeBound, Qt::KeepAspectRatio);
            if (!target.isEmpty())
                reader.setScaledSize(rotated ? target.transposed() : target);
        }
    }
    QImage img = reader.read();
    if (img.isNull())
        return false;
    if (img.width() > 960 || img.height() > 480) {
        img = img.scaled(960, 480, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    if (img.save(tmp, "JPEG", 88) && QFileInfo(tmp).size() > 0) {
        QFile::remove(dest);
        return QFile::rename(tmp, dest);
    }
    QFile::remove(tmp);
    return false;
}

bool WallpaperController::generateAnimatedPreview(const QString &src, const QString &dest, const std::atomic<bool> *cancelFlag) {
    if (cancelFlag && cancelFlag->load(std::memory_order_relaxed))
        return false;
    if (QFileInfo(dest).size() > 0)
        return true;
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (ffmpeg.isEmpty())
        return false;
    QDir().mkpath(QFileInfo(dest).absolutePath());
    const QString tmp = dest + QStringLiteral(".tmp.webp");
    auto run = [&](const QString &ss) {
        if (cancelFlag && cancelFlag->load(std::memory_order_relaxed))
            return false;
        QStringList args = {
            QStringLiteral("-y"), QStringLiteral("-ss"), ss,
            QStringLiteral("-t"), QStringLiteral("2.8"),
            QStringLiteral("-i"), src,
            QStringLiteral("-vf"), QStringLiteral("fps=15,crop=min(iw\\,ih*350/390):ih,scale=380:424:flags=lanczos"),
            QStringLiteral("-vcodec"), QStringLiteral("libwebp_anim"),
            QStringLiteral("-lossless"), QStringLiteral("0"),
            QStringLiteral("-compression_level"), QStringLiteral("3"),
            QStringLiteral("-q:v"), QStringLiteral("82"),
            QStringLiteral("-loop"), QStringLiteral("0"),
            tmp, QStringLiteral("-loglevel"), QStringLiteral("error")
        };
        QProcess proc;
        proc.start(ffmpeg, args);
        if (!proc.waitForStarted(3000))
            return false;
        while (!proc.waitForFinished(50)) {
            if (cancelFlag && cancelFlag->load(std::memory_order_relaxed)) {
                proc.kill();
                proc.waitForFinished(300);
                QFile::remove(tmp);
                return false;
            }
        }
        return proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0 && QFileInfo(tmp).size() > 0;
    };
    if (run(QStringLiteral("1.0")) || run(QStringLiteral("0.0"))) {
        if (cancelFlag && cancelFlag->load(std::memory_order_relaxed)) {
            QFile::remove(tmp);
            return false;
        }
        QFile::remove(dest);
        return QFile::rename(tmp, dest);
    }
    QFile::remove(tmp);
    return false;
}

void WallpaperController::buildIndex() {
    QDir().mkpath(cacheDirPath());
    QDir().mkpath(thumbsDirPath());
    QDir().mkpath(previewsDirPath());

    QHash<QString, WallpaperItem> existing;
    QFile idxFile(indexFilePath());
    if (idxFile.open(QIODevice::ReadOnly)) {
        const auto doc = QJsonDocument::fromJson(idxFile.readAll());
        if (doc.isArray()) {
            for (const auto &v : doc.array()) {
                const QJsonObject obj = v.toObject();
                if (obj.value(QStringLiteral("cv")).toInt(1) != kColorClassifyVersion)
                    continue;
                WallpaperItem it = WallpaperItem::fromJson(obj);
                if (!it.path.isEmpty())
                    existing.insert(it.path, it);
            }
        }
    }

    const QDir rootDir(m_cfg.wallpaperDir);
    if (!rootDir.exists()) {
        m_allItems.clear();
        return;
    }

    const QStringList candidates = collectWallpaperFiles(m_cfg.wallpaperDir);

    const QString rootPath = rootDir.absolutePath();
    QList<WallpaperItem> indexed;
    indexed.reserve(candidates.size());
    QStringList needsWork;
    bool dirty = (candidates.size() != existing.size());

    // Fast path: check cached entries sequentially (< 1ms when nothing changed)
    for (const QString &filePath : candidates) {
        const QFileInfo fi(filePath);
        const qint64 mtime = fi.lastModified().toSecsSinceEpoch();
        const QString relPath = QDir(rootPath).relativeFilePath(fi.absolutePath());
        QString category;
        if (relPath != QStringLiteral(".") && !relPath.isEmpty()) {
            category = cleanCategoryName(relPath.section(QLatin1Char('/'), 0, 0));
        }
        const auto found = existing.constFind(filePath);
        if (found != existing.cend()
            && found->mtime == mtime
            && found->category == category
            && QFileInfo(found->thumb).size() > 0) {
            WallpaperItem cached = *found;
            cached.previewUri = QFileInfo(cached.preview).size() > 0
                ? QUrl::fromLocalFile(cached.preview).toString()
                : QString();
            indexed.append(std::move(cached));
        } else {
            dirty = true;
            needsWork.append(filePath);
        }
    }

    if (!needsWork.isEmpty()) {
        auto indexOne = [&](const QString &filePath) -> std::optional<WallpaperItem> {
            const QFileInfo fi(filePath);
            const QString ext = fi.suffix().toLower();
            const bool isVideo = kVideoExts.contains(ext);
            const qint64 mtime = fi.lastModified().toSecsSinceEpoch();

            const QByteArray sha = QCryptographicHash::hash(filePath.toUtf8(), QCryptographicHash::Sha1).toHex().left(16);
            const QString thumbPath = thumbsDirPath() + QLatin1Char('/') + QString::fromLatin1(sha) + QStringLiteral(".jpg");
            const QString previewPath = previewsDirPath() + QLatin1Char('/') + QString::fromLatin1(sha) + QStringLiteral(".webp");

            const QString relPath = QDir(rootPath).relativeFilePath(fi.absolutePath());
            QString category;
            if (relPath != QStringLiteral(".") && !relPath.isEmpty()) {
                category = cleanCategoryName(relPath.section(QLatin1Char('/'), 0, 0));
            }

            const QFileInfo thumbInfo(thumbPath);
            const bool thumbStale = !thumbInfo.exists()
                || thumbInfo.size() == 0
                || thumbInfo.lastModified().toSecsSinceEpoch() < mtime;
            if (thumbStale) {
                if (!generateThumbnail(filePath, thumbPath, isVideo))
                    return std::nullopt;
            }
            const QFileInfo previewInfo(previewPath);
            if (previewInfo.exists() && previewInfo.lastModified().toSecsSinceEpoch() < mtime) {
                QFile::remove(previewPath);
            }

            const auto [bucket, accent] = classifyColor(thumbPath);
            WallpaperItem item;
            item.path = filePath;
            item.uri = QUrl::fromLocalFile(filePath).toString();
            item.thumb = thumbPath;
            item.thumbUri = QUrl::fromLocalFile(thumbPath).toString();
            item.preview = previewPath;
            item.previewUri = QFileInfo(previewPath).size() > 0 ? QUrl::fromLocalFile(previewPath).toString() : QString();
            item.title = titleCase(fi.completeBaseName());
            item.filename = fi.fileName();
            item.category = category;
            item.kind = isVideo ? ext.toUpper() : QStringLiteral("IMG");
            item.isVideo = isVideo;
            item.colorBucket = bucket;
            item.accent = accent;
            item.mtime = mtime;
            return item;
        };

        QThreadPool indexPool;
        indexPool.setMaxThreadCount(std::min(4, std::max(1, QThread::idealThreadCount())));
        const auto results = QtConcurrent::blockingMapped(&indexPool, needsWork, indexOne);
        for (const auto &opt : results) {
            if (opt.has_value()) {
                indexed.append(*opt);
            }
        }
        std::sort(indexed.begin(), indexed.end(), [](const WallpaperItem &a, const WallpaperItem &b) {
            return a.path < b.path;
        });
    }

    m_allItems = std::move(indexed);

    // Only write index.json to disk when wallpapers actually changed
    if (dirty || !QFileInfo::exists(indexFilePath())) {
        QJsonArray arr;
        for (const auto &item : m_allItems) {
            arr.append(item.toJson());
        }
        QSaveFile out(indexFilePath());
        if (out.open(QIODevice::WriteOnly)) {
            out.write(QJsonDocument(arr).toJson(QJsonDocument::Compact));
            out.commit();
        }
    }
}

void WallpaperController::rebuildCategories() {
    QStringList cats;
    QSet<QString> seen;
    for (const auto &item : m_allItems) {
        if (!item.category.isEmpty() && !seen.contains(item.category)) {
            seen.insert(item.category);
            cats.append(item.category);
        }
    }
    m_categories = cats.isEmpty() ? QStringList{} : (QStringList{QStringLiteral("All")} + cats);
}

QVariantMap WallpaperController::itemAt(int index) const {
    if (index < 0 || index >= m_filteredCache.size())
        return {};
    return m_filteredCache.at(index).toMap();
}

void WallpaperController::setSelectedCategory(const QString &val) {
    if (m_selectedCategory != val) {
        m_selectedCategory = val;
        emit selectedCategoryChanged();
        refilter();
    }
}

void WallpaperController::setSelectedColor(const QString &val) {
    if (m_selectedColor != val) {
        m_selectedColor = val;
        emit selectedColorChanged();
        refilter();
    }
}

void WallpaperController::setSearchQuery(const QString &val) {
    if (m_searchQuery != val) {
        m_searchQuery = val;
        emit searchQueryChanged();
        refilter();
    }
}

void WallpaperController::setCurrentIndex(int val) {
    if (m_filteredItems.isEmpty()) {
        val = 0;
    } else {
        const int count = static_cast<int>(m_filteredItems.size());
        val = ((val % count) + count) % count;
    }
    if (m_currentIndex != val) {
        m_currentIndex = val;
        emit currentIndexChanged();
    }
    m_previewTimer.start();
}

void WallpaperController::refilter() {
    const QString q = m_searchQuery.trimmed().toLower();
    m_filteredItems.clear();
    m_filteredCache.clear();
    for (const auto &item : m_allItems) {
        if (hasCategories() && m_selectedCategory != QStringLiteral("All") && item.category != m_selectedCategory)
            continue;
        if (m_selectedColor != QStringLiteral("all") && item.colorBucket != m_selectedColor)
            continue;
        if (!q.isEmpty() && !item.title.toLower().contains(q) && !item.filename.toLower().contains(q) && !item.category.toLower().contains(q))
            continue;
        m_filteredItems.append(item);
        m_filteredCache.append(item.toVariantMap());
    }
    m_currentIndex = m_filteredItems.isEmpty() ? 0 : static_cast<int>(m_filteredItems.size()) / 2;
    ++m_modelRevision;
    emit wallpapersChanged();
    emit currentIndexChanged();
    m_previewTimer.start();
}

void WallpaperController::triggerInitialPreview() {
    QTimer::singleShot(120, this, &WallpaperController::triggerCurrentPreview);
}

void WallpaperController::triggerCurrentPreview() {
    if (m_filteredItems.isEmpty() || !m_cfg.animatedPreview || m_applying)
        return;
    const int count = static_cast<int>(m_filteredItems.size());
    const int idx = m_currentIndex;
    if (idx >= 0 && idx < count) {
        requestPreview(m_filteredItems[idx].path);
        if (count > 1) {
            const int prevIdx = (idx - 1 + count) % count;
            const int nextIdx = (idx + 1) % count;
            requestPreview(m_filteredItems[prevIdx].path);
            if (nextIdx != prevIdx) {
                requestPreview(m_filteredItems[nextIdx].path);
            }
        }
    }
}

void WallpaperController::requestPreview(const QString &itemPath) {
    if (!m_cfg.animatedPreview || m_applying || m_cancelPreviews.load(std::memory_order_relaxed))
        return;

    QString previewPath;
    bool isVideo = false;
    for (const auto &it : m_allItems) {
        if (it.path == itemPath) {
            previewPath = it.preview;
            isVideo = it.isVideo;
            break;
        }
    }
    if (!isVideo || previewPath.isEmpty())
        return;

    if (QFileInfo(previewPath).size() > 0) {
        emit previewReady(itemPath, QUrl::fromLocalFile(previewPath).toString());
        return;
    }

    {
        QMutexLocker lock(&m_previewMutex);
        if (m_previewInflight.contains(itemPath))
            return;
        m_previewInflight.insert(itemPath);
    }

    const uint64_t gen = m_previewGeneration.load(std::memory_order_relaxed);
    m_previewPool.start([this, itemPath, previewPath, gen]() {
        const bool ok = generateAnimatedPreview(itemPath, previewPath, &m_cancelPreviews);
        {
            QMutexLocker lock(&m_previewMutex);
            m_previewInflight.remove(itemPath);
        }
        if (ok && !m_cancelPreviews.load(std::memory_order_relaxed)
            && m_previewGeneration.load(std::memory_order_relaxed) == gen) {
            const QString uri = QUrl::fromLocalFile(previewPath).toString();
            QMetaObject::invokeMethod(
                this,
                [this, itemPath, uri, gen]() {
                    if (m_previewGeneration.load(std::memory_order_relaxed) != gen)
                        return;
                    for (auto &it : m_allItems) {
                        if (it.path == itemPath) {
                            it.previewUri = uri;
                            break;
                        }
                    }
                    for (int i = 0; i < m_filteredItems.size(); ++i) {
                        if (m_filteredItems[i].path == itemPath) {
                            m_filteredItems[i].previewUri = uri;
                            QVariantMap m = m_filteredCache[i].toMap();
                            m.insert(QStringLiteral("previewUri"), uri);
                            m_filteredCache[i] = m;
                            break;
                        }
                    }
                    emit previewReady(itemPath, uri);
                },
                Qt::QueuedConnection);
        }
    });
}

void WallpaperController::applyPlasmaWallpaper(const WallpaperItem &item, const WallpickerConfig &cfg) {
    const bool useVideoPlugin = item.isVideo || videoPluginSupportsImages();
    QString wpJs;

    if (useVideoPlugin) {
        QJsonArray arr{
            QJsonObject{
                {QStringLiteral("filename"), item.uri},
                {QStringLiteral("enabled"), true},
                {QStringLiteral("duration"), 0},
                {QStringLiteral("customDuration"), 0},
                {QStringLiteral("playbackRate"), 0},
                {QStringLiteral("alternativePlaybackRate"), 0},
                {QStringLiteral("loop"), false},
            }
        };
        const QString videoJson = QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact));
        const int blurMode = (cfg.wallpaperBlur > 0) ? 4 : 5;
        wpJs = QStringLiteral(
                   "if (d[i].wallpaperPlugin !== \"luisbocanegra.smart.video.wallpaper.reborn\") {"
                   "  d[i].wallpaperPlugin = \"luisbocanegra.smart.video.wallpaper.reborn\";"
                   "}"
                   "d[i].currentConfigGroup = [\"Wallpaper\", \"luisbocanegra.smart.video.wallpaper.reborn\", \"General\"];"
                   "d[i].writeConfig(\"BlurMode\", %1);"
                   "d[i].writeConfig(\"BlurRadius\", %2);"
                   "d[i].writeConfig(\"CrossfadeEnabled\", true);"
                   "d[i].writeConfig(\"CrossfadeDuration\", %3);"
                   "d[i].writeConfig(\"LastVideoPosition\", 0);"
                   "d[i].writeConfig(\"LastVideo\", %4);"
                   "d[i].writeConfig(\"VideoUrls\", %5);")
                   .arg(QString::number(blurMode),
                        QString::number(cfg.wallpaperBlur),
                        QString::number(cfg.transitionDurationMs),
                        jsonEscape(item.uri),
                        jsonEscape(videoJson));
    } else {
        wpJs = QStringLiteral(
                   "if (d[i].wallpaperPlugin !== \"org.kde.image\") {"
                   "  d[i].wallpaperPlugin = \"org.kde.image\";"
                   "}"
                   "d[i].currentConfigGroup = [\"Wallpaper\", \"org.kde.image\", \"General\"];"
                   "d[i].writeConfig(\"Image\", %1);")
                   .arg(jsonEscape(item.uri));
    }

    QString kurveJs;
    if (cfg.syncKurve) {
        kurveJs = QStringLiteral(
                      "var ws = d[i].widgets();"
                      "for (var j = 0; j < ws.length; j++) {"
                      "  if (ws[j].type === \"luisbocanegra.audio.visualizer\") {"
                      "    ws[j].currentConfigGroup = [\"General\"];"
                      "    try {"
                      "      var bar = JSON.parse(ws[j].readConfig(\"barColors\") || \"{}\");"
                      "      bar.sourceType = 0; bar.custom = %1;"
                      "      ws[j].writeConfig(\"barColors\", JSON.stringify(bar));"
                      "    } catch (e) {}"
                      "    try {"
                      "      var wave = JSON.parse(ws[j].readConfig(\"waveFillColors\") || \"{}\");"
                      "      wave.sourceType = 0; wave.custom = %1;"
                      "      ws[j].writeConfig(\"waveFillColors\", JSON.stringify(wave));"
                      "    } catch (e) {}"
                      "  }"
                      "}")
                      .arg(jsonEscape(item.accent));
    }

    const QString screenCond = (cfg.targetScreen < 0)
        ? QStringLiteral("true")
        : QStringLiteral("d[i].screen === %1").arg(cfg.targetScreen);

    const QString script = QStringLiteral(
                               "var d = desktops();"
                               "for (var i = 0; i < d.length; i++) {"
                               "  if (%1) { %2 %3 }"
                               "}")
                               .arg(screenCond, wpJs, kurveJs);

    auto bus = QDBusConnection::sessionBus();
    if (bus.isConnected()) {
        QDBusMessage msg = QDBusMessage::createMethodCall(
            QStringLiteral("org.kde.plasmashell"),
            QStringLiteral("/PlasmaShell"),
            QStringLiteral("org.kde.PlasmaShell"),
            QStringLiteral("evaluateScript"));
        msg << script;
        bus.call(msg);
    }
}

void WallpaperController::applyByIndex(int idx) {
    if (m_applying || idx < 0 || idx >= m_filteredItems.size())
        return;

    m_applying = true;
    m_previewTimer.stop();
    if (m_blurTimer.isActive()) {
        m_blurTimer.stop();
        saveConfig();
    }
    m_cancelPreviews.store(true, std::memory_order_relaxed);
    m_previewPool.clear();

    const WallpaperItem item = m_filteredItems[idx];
    emit requestClose();

    QSaveFile lastOut(lastSelectedPathFile());
    if (lastOut.open(QIODevice::WriteOnly)) {
        lastOut.write(item.path.toUtf8());
        lastOut.commit();
    }

    applyPlasmaWallpaper(item, m_cfg);

    if (m_cfg.notifications) {
        const QString ns = QStandardPaths::findExecutable(QStringLiteral("notify-send"));
        if (!ns.isEmpty()) {
            QProcess::startDetached(ns, {QStringLiteral("-a"), QStringLiteral("Wallpicker"), QStringLiteral("-i"), item.thumb, QStringLiteral("Wallpaper Changed"), item.title});
        }
    }

    if (m_cfg.syncMaterialYou) {
        // Defer native C++ K-Means colorway sync until radial reveal + old player retire complete
        const QString thumbPath = item.thumb;
        QTimer::singleShot(m_cfg.transitionDurationMs + 250, this, [thumbPath]() {
            ThemeSync::applyFromImage(thumbPath, true);
            QGuiApplication::quit();
        });
        return;
    }

    QGuiApplication::quit();
}

void WallpaperController::toggleMaterialYou() {
    setSyncMaterialYou(!m_cfg.syncMaterialYou);
}

void WallpaperController::setAnimatedPreviewEnabled(bool v) {
    if (m_cfg.animatedPreview != v) {
        m_cfg.animatedPreview = v;
        saveConfig();
        emit animatedPreviewChanged();
        if (v)
            m_previewTimer.start();
    }
}

void WallpaperController::setSyncMaterialYou(bool v) {
    if (m_cfg.syncMaterialYou != v) {
        m_cfg.syncMaterialYou = v;
        saveConfig();
        emit syncMaterialYouChanged();
    }
}

void WallpaperController::setSyncKurve(bool v) {
    if (m_cfg.syncKurve != v) {
        m_cfg.syncKurve = v;
        saveConfig();
        emit syncKurveChanged();
    }
}

void WallpaperController::setNotificationsEnabled(bool v) {
    if (m_cfg.notifications != v) {
        m_cfg.notifications = v;
        saveConfig();
        emit notificationsChanged();
    }
}

void WallpaperController::setTransitionDurationMs(int v) {
    v = std::clamp(v, 300, 2500);
    if (m_cfg.transitionDurationMs != v) {
        m_cfg.transitionDurationMs = v;
        saveConfig();
        emit transitionDurationChanged();
    }
}

void WallpaperController::setBackdropOpacity(double v) {
    v = std::clamp(v, 0.0, 0.75);
    if (std::abs(m_cfg.backdropOpacity - v) > 0.001) {
        m_cfg.backdropOpacity = v;
        saveConfig();
        emit backdropOpacityChanged();
    }
}

void WallpaperController::applyBlurToPlasma() const {
    const int v = m_cfg.wallpaperBlur;
    const int blurMode = (v > 0) ? 4 : 5;
    const QString screenCond = (m_cfg.targetScreen < 0)
        ? QStringLiteral("true")
        : QStringLiteral("d[i].screen === %1").arg(m_cfg.targetScreen);
    const QString js = QStringLiteral(
        "var d = desktops();"
        "for (var i = 0; i < d.length; i++) {"
        "  if (%1 && d[i].wallpaperPlugin === \"luisbocanegra.smart.video.wallpaper.reborn\") {"
        "    d[i].currentConfigGroup = [\"Wallpaper\", \"luisbocanegra.smart.video.wallpaper.reborn\", \"General\"];"
        "    d[i].writeConfig(\"BlurMode\", %2);"
        "    d[i].writeConfig(\"BlurRadius\", %3);"
        "  }"
        "}")
        .arg(screenCond, QString::number(blurMode), QString::number(v));

    auto bus = QDBusConnection::sessionBus();
    if (bus.isConnected()) {
        QDBusMessage msg = QDBusMessage::createMethodCall(
            QStringLiteral("org.kde.plasmashell"),
            QStringLiteral("/PlasmaShell"),
            QStringLiteral("org.kde.PlasmaShell"),
            QStringLiteral("evaluateScript"));
        msg << js;
        bus.send(msg);
    }
}

void WallpaperController::setWallpaperBlur(int v) {
    v = std::clamp(v, 0, 64);
    if (m_cfg.wallpaperBlur != v) {
        m_cfg.wallpaperBlur = v;
        emit wallpaperBlurChanged();
        m_blurTimer.start();
    }
}

void WallpaperController::setTargetScreen(int v) {
    v = std::max(-1, v);
    if (m_cfg.targetScreen != v) {
        m_cfg.targetScreen = v;
        saveConfig();
        emit targetScreenChanged();
    }
}

QVariantMap WallpaperController::icons() const {
    return {
        {QStringLiteral("folder"), m_cfg.iconFolder},
        {QStringLiteral("search"), m_cfg.iconSearch},
        {QStringLiteral("shuffle"), m_cfg.iconShuffle},
        {QStringLiteral("settings"), m_cfg.iconSettings},
        {QStringLiteral("close"), m_cfg.iconClose},
        {QStringLiteral("allColors"), m_cfg.iconAllColors},
    };
}

void WallpaperController::clearPreviewCache() {
    m_previewTimer.stop();
    m_previewGeneration.fetch_add(1, std::memory_order_relaxed);
    m_cancelPreviews.store(true, std::memory_order_relaxed);
    m_previewPool.clear();
    m_previewPool.waitForDone();
    {
        QMutexLocker lock(&m_previewMutex);
        m_previewInflight.clear();
    }
    m_cancelPreviews.store(false, std::memory_order_relaxed);

    QDir prevDir(previewsDirPath());
    for (const QString &f : prevDir.entryList(QDir::Files)) {
        prevDir.remove(f);
    }
    for (auto &it : m_allItems) {
        it.previewUri.clear();
    }
    buildIndex();
    rebuildCategories();
    emit categoriesChanged();
    emit hasCategoriesChanged();
    refilter();
}

void WallpaperController::selectRandom() {
    const int count = static_cast<int>(m_filteredItems.size());
    if (count == 0)
        return;
    int idx = 0;
    if (count > 1) {
        idx = QRandomGenerator::global()->bounded(count - 1);
        if (idx >= m_currentIndex)
            ++idx;
    }
    setCurrentIndex(idx);
    applyByIndex(idx);
}

void WallpaperController::chooseFolder() {
    if (m_pickingFolder || m_applying)
        return;

    QString bin = QStandardPaths::findExecutable(QStringLiteral("kdialog"));
    QStringList args;
    if (!bin.isEmpty()) {
        args = {QStringLiteral("--title"), QStringLiteral("Select Wallpaper Folder"), QStringLiteral("--getexistingdirectory"), m_cfg.wallpaperDir};
    } else {
        bin = QStandardPaths::findExecutable(QStringLiteral("zenity"));
        if (bin.isEmpty())
            return;
        QString startDir = m_cfg.wallpaperDir;
        if (!startDir.endsWith(QLatin1Char('/')))
            startDir += QLatin1Char('/');
        args = {QStringLiteral("--file-selection"), QStringLiteral("--directory"), QStringLiteral("--title=Select Wallpaper Folder"), QStringLiteral("--filename=") + startDir};
    }

    m_pickingFolder = true;
    emit pickingFolderChanged();

    auto *proc = new QProcess(this);
    connect(proc, &QProcess::finished, this, [this, proc](int exitCode, QProcess::ExitStatus exitStatus) {
        const QString chosen = (exitStatus == QProcess::NormalExit && exitCode == 0)
            ? QDir::cleanPath(QString::fromUtf8(proc->readAllStandardOutput()).trimmed())
            : QString();
        proc->deleteLater();

        if (!chosen.isEmpty() && QDir(chosen).exists()) {
            m_previewTimer.stop();
            m_previewGeneration.fetch_add(1, std::memory_order_relaxed);
            m_cancelPreviews.store(true, std::memory_order_relaxed);
            m_previewPool.clear();
            m_previewPool.waitForDone();
            {
                QMutexLocker lock(&m_previewMutex);
                m_previewInflight.clear();
            }
            m_cancelPreviews.store(false, std::memory_order_relaxed);

            m_cfg.wallpaperDir = chosen;
            saveConfig();
            emit wallpaperDirChanged();
            buildIndex();
            m_selectedCategory = QStringLiteral("All");
            m_selectedColor = QStringLiteral("all");
            m_searchQuery.clear();
            rebuildCategories();
            emit categoriesChanged();
            emit hasCategoriesChanged();
            emit selectedCategoryChanged();
            emit selectedColorChanged();
            emit searchQueryChanged();
            refilter();
        }

        m_pickingFolder = false;
        emit pickingFolderChanged();
    });

    connect(proc, &QProcess::errorOccurred, this, [this, proc](QProcess::ProcessError err) {
        if (err != QProcess::FailedToStart)
            return;
        proc->deleteLater();
        m_pickingFolder = false;
        emit pickingFolderChanged();
    });

    // Give the LayerOverlay 60ms to hide before kdialog maps its window
    QTimer::singleShot(60, this, [proc, bin, args]() {
        proc->start(bin, args);
    });
}

void WallpaperController::closePicker() {
    QGuiApplication::quit();
}

void WallpaperController::updateBlurRegions(QWindow *window, const QVariantList &rects) {
    if (!window)
        return;

    QRegion combined;
    constexpr int kSegments = 14;
    constexpr double kPi = 3.14159265358979323846;

    for (const QVariant &v : rects) {
        const QVariantMap m = v.toMap();
        const double x = m.value(QStringLiteral("x")).toDouble() + 1.5;
        const double y = m.value(QStringLiteral("y")).toDouble() + 1.5;
        const double w = m.value(QStringLiteral("w")).toDouble() - 3.0;
        const double h = m.value(QStringLiteral("h")).toDouble() - 3.0;
        const double r = std::min({m.value(QStringLiteral("r")).toDouble() - 1.0, w / 2.0, h / 2.0});
        if (w <= 0 || h <= 0)
            continue;

        if (r <= 1.0) {
            combined += QRect(qRound(x), qRound(y), qRound(w), qRound(h));
            continue;
        }

        QPolygon poly;
        auto addArc = [&](double cx, double cy, double startAng, double endAng) {
            for (int i = 0; i <= kSegments; ++i) {
                const double t = static_cast<double>(i) / kSegments;
                const double a = startAng + (endAng - startAng) * t;
                poly << QPoint(qRound(cx + std::cos(a) * r), qRound(cy + std::sin(a) * r));
            }
        };
        addArc(x + w - r, y + r, -kPi / 2.0, 0.0);
        addArc(x + w - r, y + h - r, 0.0, kPi / 2.0);
        addArc(x + r, y + h - r, kPi / 2.0, kPi);
        addArc(x + r, y + r, kPi, 3.0 * kPi / 2.0);
        combined += QRegion(poly);
    }

    KWindowEffects::enableBlurBehind(window, !combined.isEmpty(), combined);
}
