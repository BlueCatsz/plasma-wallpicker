#include "ThemeSync.h"

#include <KConfig>
#include <KConfigGroup>

#include <QCryptographicHash>
#include <QColor>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusReply>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTextStream>
#include <QXmlStreamReader>

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace {

struct RgbF {
    double r = 0.0;
    double g = 0.0;
    double b = 0.0;
};

struct Cluster {
    RgbF center;
    int count = 0;
    QColor color;
    double hue = 0.0;
    double sat = 0.0;
    double light = 0.0;
    double score = 0.0;
};

QString rgbStr(const QColor &c) {
    return QStringLiteral("%1,%2,%3").arg(c.red()).arg(c.green()).arg(c.blue());
}

double distSq(const RgbF &a, const RgbF &b) {
    // Perceptually weighted RGB distance (redmean approximation)
    const double rMean = 0.5 * (a.r + b.r);
    const double dr = a.r - b.r;
    const double dg = a.g - b.g;
    const double db = a.b - b.b;
    return (2.0 + rMean / 256.0) * dr * dr + 4.0 * dg * dg + (2.0 + (255.0 - rMean) / 256.0) * db * db;
}

QColor blendRgb(const QColor &base, const QColor &tint, double t) {
    t = std::clamp(t, 0.0, 1.0);
    return QColor(
        std::clamp(qRound(base.red() * (1.0 - t) + tint.red() * t), 0, 255),
        std::clamp(qRound(base.green() * (1.0 - t) + tint.green() * t), 0, 255),
        std::clamp(qRound(base.blue() * (1.0 - t) + tint.blue() * t), 0, 255));
}

QColor makeReadableTone(const QColor &raw, double minL, double maxL, double maxSat) {
    float h = 0.0f, s = 0.0f, l = 0.0f;
    raw.getHslF(&h, &s, &l);
    if (h < 0.0f || s < 0.05f) {
        const int g = std::clamp(qRound(std::clamp(static_cast<double>(l), minL, maxL) * 255.0), 0, 255);
        return QColor(g, g, std::min(255, g + 6));
    }
    // Preserve the wallpaper's natural saturation feel (never force muted sage into neon!)
    const double outS = std::clamp(static_cast<double>(s) * 1.08, 0.05, maxSat);
    const double outL = std::clamp(static_cast<double>(l), minL, maxL);
    return QColor::fromHslF(h, static_cast<float>(outS), static_cast<float>(outL));
}

// Deterministic K-Means++ (K=6) on a 64x64 image -> extracts the wallpaper's real multi-color colorway in ~1.5ms
std::vector<Cluster> extractColorway(const QString &imagePath, QColor &outDarkVibe) {
    outDarkVibe = QColor(16, 18, 23);

    QImage img(imagePath);
    if (img.isNull())
        return {};

    img = img.scaled(64, 64, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
              .convertToFormat(QImage::Format_RGB32);

    std::vector<RgbF> pixels;
    pixels.reserve(64 * 64);

    double avgR = 0.0, avgG = 0.0, avgB = 0.0;
    for (int y = 0; y < img.height(); ++y) {
        const auto *line = reinterpret_cast<const QRgb *>(img.constScanLine(y));
        for (int x = 0; x < img.width(); ++x) {
            const double r = qRed(line[x]);
            const double g = qGreen(line[x]);
            const double b = qBlue(line[x]);
            pixels.push_back({r, g, b});
            avgR += r;
            avgG += g;
            avgB += b;
        }
    }
    if (pixels.empty())
        return {};

    const double invN = 1.0 / static_cast<double>(pixels.size());
    outDarkVibe = QColor(qRound(avgR * invN), qRound(avgG * invN), qRound(avgB * invN));

    constexpr int K = 6;
    std::array<RgbF, K> centers{};
    // Deterministic farthest-point seeding (K-Means++ deterministic variant)
    // Seed from the true center pixel (w/2, h/2) rather than the left-edge midpoint.
    const size_t centerIdx = static_cast<size_t>(img.height() / 2) * static_cast<size_t>(img.width())
        + static_cast<size_t>(img.width() / 2);
    centers[0] = pixels[std::min(centerIdx, pixels.size() - 1)];
    std::vector<double> minDist(pixels.size(), 1e18);

    for (int c = 1; c < K; ++c) {
        double bestD = -1.0;
        size_t bestIdx = 0;
        for (size_t i = 0; i < pixels.size(); ++i) {
            const double d = distSq(pixels[i], centers[c - 1]);
            if (d < minDist[i])
                minDist[i] = d;
            if (minDist[i] > bestD) {
                bestD = minDist[i];
                bestIdx = i;
            }
        }
        centers[c] = pixels[bestIdx];
    }

    std::vector<int> assign(pixels.size(), 0);
    for (int iter = 0; iter < 8; ++iter) {
        std::array<RgbF, K> sums{};
        std::array<int, K> counts{};
        for (size_t i = 0; i < pixels.size(); ++i) {
            int bestC = 0;
            double bestD = distSq(pixels[i], centers[0]);
            for (int c = 1; c < K; ++c) {
                const double d = distSq(pixels[i], centers[c]);
                if (d < bestD) {
                    bestD = d;
                    bestC = c;
                }
            }
            assign[i] = bestC;
            sums[bestC].r += pixels[i].r;
            sums[bestC].g += pixels[i].g;
            sums[bestC].b += pixels[i].b;
            counts[bestC]++;
        }
        for (int c = 0; c < K; ++c) {
            if (counts[c] > 0) {
                centers[c] = {
                    sums[c].r / counts[c],
                    sums[c].g / counts[c],
                    sums[c].b / counts[c],
                };
            }
        }
    }

    std::array<int, K> finalCounts{};
    for (int a : assign)
        finalCounts[a]++;

    std::vector<Cluster> clusters;
    clusters.reserve(K);
    for (int c = 0; c < K; ++c) {
        if (finalCounts[c] == 0)
            continue;
        Cluster cl;
        cl.center = centers[c];
        cl.count = finalCounts[c];
        cl.color = QColor(
            std::clamp(qRound(centers[c].r), 0, 255),
            std::clamp(qRound(centers[c].g), 0, 255),
            std::clamp(qRound(centers[c].b), 0, 255));
        float h = 0.0f, s = 0.0f, l = 0.0f;
        cl.color.getHslF(&h, &s, &l);
        cl.hue = (h < 0.0f) ? 0.0 : static_cast<double>(h) * 360.0;
        cl.sat = static_cast<double>(s);
        cl.light = static_cast<double>(l);
        // Balance area prominence + natural visual presence without exaggerating tiny noise
        const double areaFrac = static_cast<double>(cl.count) / static_cast<double>(pixels.size());
        const double lumFactor = (cl.light < 0.08 || cl.light > 0.94) ? 0.25 : 1.0;
        cl.score = std::pow(areaFrac, 0.55) * (0.25 + cl.sat * 1.45) * lumFactor;
        clusters.push_back(cl);
    }

    std::sort(clusters.begin(), clusters.end(), [](const Cluster &a, const Cluster &b) {
        return a.score > b.score;
    });
    return clusters;
}

void writeColorGroup(KConfigGroup &grp, const QMap<QString, QColor> &entries) {
    for (auto it = entries.cbegin(); it != entries.cend(); ++it) {
        grp.writeEntry(it.key(), rgbStr(it.value()));
    }
}

void writeColorGroup(KConfig &cfg, const QString &group, const QMap<QString, QColor> &entries) {
    KConfigGroup grp(&cfg, group);
    writeColorGroup(grp, entries);
}

QStringList queryKonsoleSessionPaths(const QDBusConnection &bus, const QString &service) {
    QDBusMessage introMsg = QDBusMessage::createMethodCall(
        service,
        QStringLiteral("/Sessions"),
        QStringLiteral("org.freedesktop.DBus.Introspectable"),
        QStringLiteral("Introspect"));
    const QDBusReply<QString> reply = bus.call(introMsg, QDBus::Block, 200);
    QStringList paths;
    if (reply.isValid()) {
        QXmlStreamReader xml(reply.value());
        while (!xml.atEnd()) {
            if (xml.readNext() == QXmlStreamReader::StartElement && xml.name() == QStringLiteral("node")) {
                const QString name = xml.attributes().value(QStringLiteral("name")).toString();
                bool ok = false;
                const int id = name.toInt(&ok);
                if (ok && id > 0) {
                    paths.append(QStringLiteral("/Sessions/%1").arg(id));
                }
            }
        }
    }
    return paths;
}

void syncKonsolePalette(const QColor &bgBase, const QColor &fgBase, const std::array<QColor, 6> &palette6) {
    const QString konsoleDir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/konsole");
    QDir().mkpath(konsoleDir);

    const QColor c0 = bgBase.lighter(155);
    const QColor c0i = blendRgb(bgBase.lighter(310), fgBase, 0.25);
    const QColor c7 = blendRgb(fgBase, palette6[0], 0.12);

    auto writeSchemeFile = [&](const QString &name) {
        QSaveFile f(konsoleDir + QLatin1Char('/') + name + QStringLiteral(".colorscheme"));
        if (!f.open(QIODevice::WriteOnly | QIODevice::Text))
            return;
        QTextStream out(&f);
        auto writeEntry = [&](const QString &sec, const QColor &c) {
            out << "[" << sec << "]\nColor=" << rgbStr(c) << "\n\n";
        };
        writeEntry(QStringLiteral("Background"), bgBase);
        writeEntry(QStringLiteral("BackgroundIntense"), bgBase.lighter(120));
        writeEntry(QStringLiteral("BackgroundFaint"), bgBase.darker(110));
        writeEntry(QStringLiteral("Foreground"), fgBase);
        writeEntry(QStringLiteral("ForegroundIntense"), QColor(246, 248, 252));
        writeEntry(QStringLiteral("ForegroundFaint"), blendRgb(bgBase, fgBase, 0.55));

        const std::array<QColor, 8> base = {
            c0, palette6[0], palette6[1], palette6[2], palette6[3], palette6[4], palette6[5], c7
        };
        for (int i = 0; i < 8; ++i) {
            writeEntry(QStringLiteral("Color%1").arg(i), base[i]);
            writeEntry(QStringLiteral("Color%1Intense").arg(i), i == 0 ? c0i : base[i].lighter(112));
            writeEntry(QStringLiteral("Color%1Faint").arg(i), base[i].darker(122));
        }

        out << "[General]\n"
            << "Blur=true\n"
            << "ColorRandomization=false\n"
            << "Description=" << name << "\n"
            << "Opacity=0.85\n"
            << "Wallpaper=\n";
        out.flush();
        f.commit();
    };

    KConfig konsoleRc(QStringLiteral("konsolerc"));
    const QString defaultProfile = konsoleRc.group(QStringLiteral("Desktop Entry")).readEntry(QStringLiteral("DefaultProfile"), QString());
    if (defaultProfile.isEmpty())
        return;

    const QString profilePath = konsoleDir + QLatin1Char('/') + defaultProfile;
    KConfig profileCfg(profilePath, KConfig::SimpleConfig);
    KConfigGroup appGrp(&profileCfg, QStringLiteral("Appearance"));
    const QString currentScheme = appGrp.readEntry(QStringLiteral("ColorScheme"), QString());
    const QString nextScheme = (currentScheme == QStringLiteral("MaterialYou"))
        ? QStringLiteral("MaterialYouAlt")
        : QStringLiteral("MaterialYou");

    writeSchemeFile(nextScheme);
    appGrp.writeEntry(QStringLiteral("ColorScheme"), nextScheme);
    profileCfg.sync();

    const QString profileName = profileCfg.group(QStringLiteral("General")).readEntry(QStringLiteral("Name"), QFileInfo(defaultProfile).completeBaseName());
    auto bus = QDBusConnection::sessionBus();
    auto *iface = bus.interface();
    if (!bus.isConnected() || !iface)
        return;
    const auto services = iface->registeredServiceNames().value();
    for (const QString &svc : services) {
        if (!svc.startsWith(QStringLiteral("org.kde.konsole")))
            continue;
        QStringList sessionPaths = queryKonsoleSessionPaths(bus, svc);
        if (sessionPaths.isEmpty()) {
            for (int s = 1; s <= 8; ++s) {
                sessionPaths.append(QStringLiteral("/Sessions/%1").arg(s));
            }
        }
        for (const QString &path : sessionPaths) {
            QDBusMessage call = QDBusMessage::createMethodCall(
                svc,
                path,
                QStringLiteral("org.kde.konsole.Session"),
                QStringLiteral("setProfile"));
            call << profileName;
            bus.send(call);
        }
    }
}

} // namespace

namespace ThemeSync {

bool applyFromImage(const QString &imagePath, bool syncKonsole) {
    QColor avgVibe;
    auto clusters = extractColorway(imagePath, avgVibe);
    if (clusters.empty())
        return false;

    // Pick a dark background anchored to the wallpaper's actual color atmosphere (deep & readable!)
    QColor darkAnchor = avgVibe;
    double bestDarkScore = -1.0;
    for (const auto &cl : clusters) {
        if (cl.light <= 0.42 && cl.count > 0) {
            const double sc = cl.count * (0.4 + cl.sat);
            if (sc > bestDarkScore) {
                bestDarkScore = sc;
                darkAnchor = cl.color;
            }
        }
    }

    // Subtle 14% atmospheric tint into deep dark charcoal -> keeps menus & Dolphin 100% readable while carrying the wallpaper's vibe
    const QColor bgWindow = blendRgb(QColor(15, 16, 20), darkAnchor, 0.14);
    const QColor bgView = blendRgb(QColor(20, 22, 27), darkAnchor, 0.13);
    const QColor bgAlt = blendRgb(QColor(26, 29, 36), darkAnchor, 0.14);
    const QColor bgButton = blendRgb(QColor(28, 31, 39), darkAnchor, 0.15);
    const QColor bgHeader = blendRgb(QColor(18, 20, 25), darkAnchor, 0.14);
    const QColor bgKonsole = blendRgb(QColor(12, 14, 18), darkAnchor, 0.15);

    // Build 6 distinct, faithful colorway tones from the wallpaper's K-Means clusters
    std::vector<QColor> rawPalette;
    rawPalette.reserve(6);
    for (const auto &cl : clusters) {
        rawPalette.push_back(makeReadableTone(cl.color, 0.56, 0.78, 0.84));
    }
    const size_t origCount = rawPalette.size();
    while (rawPalette.size() < 6) {
        const size_t padIdx = rawPalette.size() - origCount;
        const QColor seed = rawPalette[rawPalette.size() % origCount];
        const double t = std::clamp(0.22 + 0.14 * static_cast<double>(padIdx), 0.22, 0.68);
        rawPalette.push_back(blendRgb(seed, QColor(210, 216, 226), t));
    }

    // Score-ranked 6-tone wallpaper colorway for Konsole Color1..Color6
    std::array<QColor, 6> palette6 = {
        rawPalette[0], rawPalette[1], rawPalette[2], rawPalette[3], rawPalette[4], rawPalette[5]
    };

    // Primary & secondary accents for KDE UI
    const QColor primaryAccent = rawPalette[0];
    const QColor secondaryAccent = rawPalette.size() > 1 ? rawPalette[1] : primaryAccent.lighter(112);
    const QColor tertiaryAccent = rawPalette.size() > 2 ? rawPalette[2] : secondaryAccent;

    const QColor accentHover = primaryAccent.lighter(112);
    const QColor selectionBg = blendRgb(bgWindow, primaryAccent, 0.42);
    const QColor selectionAlt = blendRgb(bgWindow, primaryAccent, 0.32);

    const QColor fgNormal = blendRgb(QColor(232, 236, 244), primaryAccent, 0.08);
    const QColor fgInactive = blendRgb(QColor(148, 156, 170), primaryAccent, 0.08);
    const QColor fgWhite(255, 255, 255);

    auto makeGroup = [&](const QColor &bg, const QColor &altBg, const QColor &fg) -> QMap<QString, QColor> {
        return {
            {QStringLiteral("BackgroundNormal"), bg},
            {QStringLiteral("BackgroundAlternate"), altBg},
            {QStringLiteral("ForegroundNormal"), fg},
            {QStringLiteral("ForegroundInactive"), fgInactive},
            {QStringLiteral("ForegroundActive"), primaryAccent},
            {QStringLiteral("ForegroundLink"), secondaryAccent},
            {QStringLiteral("ForegroundVisited"), tertiaryAccent},
            {QStringLiteral("ForegroundNegative"), QColor(224, 92, 104)},
            {QStringLiteral("ForegroundNeutral"), QColor(232, 174, 86)},
            {QStringLiteral("ForegroundPositive"), QColor(94, 194, 134)},
            {QStringLiteral("DecorationFocus"), primaryAccent},
            {QStringLiteral("DecorationHover"), accentHover},
        };
    };

    KConfig kdeglobals(QStringLiteral("kdeglobals"));
    KConfigGroup genGrp(&kdeglobals, QStringLiteral("General"));
    const QString curName = genGrp.readEntry(QStringLiteral("ColorScheme"), QString());
    const QString schemeName = (curName == QStringLiteral("WallpickerDark"))
        ? QStringLiteral("WallpickerDark2")
        : QStringLiteral("WallpickerDark");

    const QString schemesDir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/color-schemes");
    QDir().mkpath(schemesDir);
    const QString schemePath = schemesDir + QLatin1Char('/') + schemeName + QStringLiteral(".colors");

    auto writeAll = [&](KConfig &target, bool isSchemeFile) {
        writeColorGroup(target, QStringLiteral("Colors:Window"), makeGroup(bgWindow, bgAlt, fgNormal));
        writeColorGroup(target, QStringLiteral("Colors:View"), makeGroup(bgView, bgAlt, fgNormal));
        writeColorGroup(target, QStringLiteral("Colors:Button"), makeGroup(bgButton, bgAlt, fgNormal));
        writeColorGroup(target, QStringLiteral("Colors:Selection"), makeGroup(selectionBg, selectionAlt, fgWhite));
        writeColorGroup(target, QStringLiteral("Colors:Tooltip"), makeGroup(bgHeader, bgAlt, fgNormal));
        writeColorGroup(target, QStringLiteral("Colors:Complementary"), makeGroup(bgWindow, bgAlt, fgNormal));
        writeColorGroup(target, QStringLiteral("Colors:Header"), makeGroup(bgHeader, bgAlt, fgNormal));
        {
            KConfigGroup headerGrp(&target, QStringLiteral("Colors:Header"));
            KConfigGroup inactiveHeaderGrp(&headerGrp, QStringLiteral("Inactive"));
            writeColorGroup(inactiveHeaderGrp, makeGroup(bgWindow, bgAlt, fgInactive));
        }
        // Clean up any legacy flat group written with escaped brackets
        target.deleteGroup(QStringLiteral("Colors:Header][Inactive"));

        KConfigGroup wm(&target, QStringLiteral("WM"));
        wm.writeEntry(QStringLiteral("activeBackground"), rgbStr(bgHeader));
        wm.writeEntry(QStringLiteral("activeBlend"), rgbStr(primaryAccent));
        wm.writeEntry(QStringLiteral("activeForeground"), rgbStr(fgNormal));
        wm.writeEntry(QStringLiteral("inactiveBackground"), rgbStr(bgWindow));
        wm.writeEntry(QStringLiteral("inactiveBlend"), rgbStr(bgAlt));
        wm.writeEntry(QStringLiteral("inactiveForeground"), rgbStr(fgInactive));

        KConfigGroup g(&target, QStringLiteral("General"));
        g.writeEntry(QStringLiteral("ColorScheme"), schemeName);
        if (isSchemeFile) {
            g.writeEntry(QStringLiteral("Name"), schemeName);
            g.writeEntry(QStringLiteral("shadeSortColumn"), true);
        } else {
            g.writeEntry(QStringLiteral("AccentColor"), rgbStr(primaryAccent));
        }
    };

    KConfig schemeCfg(schemePath, KConfig::SimpleConfig);
    writeAll(schemeCfg, true);
    schemeCfg.sync();

    writeAll(kdeglobals, false);
    QFile sf(schemePath);
    if (sf.open(QIODevice::ReadOnly)) {
        const QString hash = QString::fromLatin1(QCryptographicHash::hash(sf.readAll(), QCryptographicHash::Sha1).toHex());
        genGrp.writeEntry(QStringLiteral("ColorSchemeHash"), hash);
    }
    kdeglobals.sync();

    auto bus = QDBusConnection::sessionBus();
    if (bus.isConnected()) {
        QDBusMessage msg = QDBusMessage::createSignal(
            QStringLiteral("/KGlobalSettings"),
            QStringLiteral("org.kde.KGlobalSettings"),
            QStringLiteral("notifyChange"));
        msg << 0 << 0;
        bus.send(msg);
    }

    if (syncKonsole) {
        syncKonsolePalette(bgKonsole, fgNormal, palette6);
    }
    return true;
}

} // namespace ThemeSync
