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

QString rgbStr(const QColor &c) {
    return QStringLiteral("%1,%2,%3").arg(c.red()).arg(c.green()).arg(c.blue());
}

QColor blendRgb(const QColor &base, const QColor &tint, double t) {
    t = std::clamp(t, 0.0, 1.0);
    return QColor(
        std::clamp(qRound(base.red() * (1.0 - t) + tint.red() * t), 0, 255),
        std::clamp(qRound(base.green() * (1.0 - t) + tint.green() * t), 0, 255),
        std::clamp(qRound(base.blue() * (1.0 - t) + tint.blue() * t), 0, 255));
}

QColor makeReadableTone(const QColor &raw, double minL, double maxL, double minSat, double maxSat) {
    float h = 0.0f, s = 0.0f, l = 0.0f;
    raw.getHslF(&h, &s, &l);
    if (h < 0.0f || s < 0.05f) {
        const int g = std::clamp(qRound(std::clamp(static_cast<double>(l), minL, maxL) * 255.0), 0, 255);
        return QColor(g, g, std::min(255, g + 6));
    }
    const double outS = std::clamp(static_cast<double>(s) * 1.18, minSat, maxSat);
    const double outL = std::clamp(static_cast<double>(l), minL, maxL);
    return QColor::fromHslF(h, static_cast<float>(outS), static_cast<float>(outL));
}

double hueDistanceDeg(double a, double b) {
    const double d = std::abs(a - b);
    return std::min(d, 360.0 - d);
}

struct HueMode {
    QColor color;
    double hue = 0.0;
    double sat = 0.0;
    double light = 0.0;
    double areaFrac = 0.0;
    double score = 0.0;
    int count = 0;
};

struct ColorwayResult {
    QColor avgVibe{16, 18, 23};
    QColor darkAnchor{16, 18, 23};
    std::vector<HueMode> modes; // Ordered by standout salience, hue-diverse
    bool isMonochrome = true;
};

// Hue-stratified standout colorway extractor (~1.5ms on 64x64):
// Preserves minority focal accents (e.g. cherry blossoms, red umbrella, foliage)
// even when 80%+ of the wallpaper is misty blue/grey or monochrome.
ColorwayResult extractColorway(const QImage &srcImg) {
    ColorwayResult res;
    if (srcImg.isNull())
        return res;

    const QImage img = srcImg.scaled(64, 64, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                             .convertToFormat(QImage::Format_RGB32);

    struct HueBin {
        double weight = 0.0;
        double sumR = 0.0;
        double sumG = 0.0;
        double sumB = 0.0;
        int count = 0;
    };
    std::array<HueBin, 36> bins{};
    double avgR = 0.0, avgG = 0.0, avgB = 0.0;
    double darkSumR = 0.0, darkSumG = 0.0, darkSumB = 0.0, darkWeight = 0.0;
    int totalPx = 0;
    int chromaticPx = 0;

    for (int y = 0; y < img.height(); ++y) {
        const auto *line = reinterpret_cast<const QRgb *>(img.constScanLine(y));
        for (int x = 0; x < img.width(); ++x) {
            const double r = qRed(line[x]);
            const double g = qGreen(line[x]);
            const double b = qBlue(line[x]);
            avgR += r;
            avgG += g;
            avgB += b;
            totalPx++;

            QColor c(static_cast<int>(r), static_cast<int>(g), static_cast<int>(b));
            float h = 0.0f, s = 0.0f, v = 0.0f;
            c.getHsvF(&h, &s, &v);

            // Track dark atmospheric anchor
            if (v <= 0.45f) {
                const double dw = 0.35 + static_cast<double>(s);
                darkSumR += r * dw;
                darkSumG += g * dw;
                darkSumB += b * dw;
                darkWeight += dw;
            }

            if (h < 0.0f || s < 0.14f || v < 0.10f)
                continue;

            chromaticPx++;
            const int binIdx = std::clamp(static_cast<int>(h * 36.0f), 0, 35);
            const double w = std::pow(static_cast<double>(s), 1.6) * (0.35 + 0.65 * static_cast<double>(v));
            bins[binIdx].weight += w;
            bins[binIdx].sumR += r * w;
            bins[binIdx].sumG += g * w;
            bins[binIdx].sumB += b * w;
            bins[binIdx].count++;
        }
    }
    if (totalPx == 0)
        return res;

    const double invN = 1.0 / static_cast<double>(totalPx);
    res.avgVibe = QColor(qRound(avgR * invN), qRound(avgG * invN), qRound(avgB * invN));
    res.darkAnchor = (darkWeight > 0.0)
        ? QColor(qRound(darkSumR / darkWeight), qRound(darkSumG / darkWeight), qRound(darkSumB / darkWeight))
        : res.avgVibe;

    // Determine dominant background hue so contrasting focal elements get a salience boost
    float bgH = 0.0f, bgS = 0.0f, bgV = 0.0f;
    res.avgVibe.getHsvF(&bgH, &bgS, &bgV);
    const double bgHueDeg = (bgH < 0.0f) ? -1.0 : static_cast<double>(bgH) * 360.0;

    // Monochrome if fewer than 1.5% of pixels have meaningful chroma
    res.isMonochrome = (chromaticPx < std::max(40, totalPx * 15 / 1000));
    if (res.isMonochrome)
        return res;

    std::vector<HueMode> candidates;
    for (int i = 0; i < 36; ++i) {
        if (bins[i].count < 8 || bins[i].weight <= 0.0)
            continue;
        // Merge immediate neighbor contribution to stabilize bin centers
        double wTotal = bins[i].weight;
        double rTotal = bins[i].sumR;
        double gTotal = bins[i].sumG;
        double bTotal = bins[i].sumB;
        int cTotal = bins[i].count;
        for (int off : {-1, 1}) {
            const int nb = (i + off + 36) % 36;
            if (bins[nb].count > 0) {
                wTotal += 0.35 * bins[nb].weight;
                rTotal += 0.35 * bins[nb].sumR;
                gTotal += 0.35 * bins[nb].sumG;
                bTotal += 0.35 * bins[nb].sumB;
                cTotal += static_cast<int>(0.35 * bins[nb].count);
            }
        }
        const QColor col(
            std::clamp(qRound(rTotal / wTotal), 0, 255),
            std::clamp(qRound(gTotal / wTotal), 0, 255),
            std::clamp(qRound(bTotal / wTotal), 0, 255));
        float ch = 0.0f, cs = 0.0f, cl = 0.0f;
        col.getHslF(&ch, &cs, &cl);
        if (ch < 0.0f || cs < 0.12f)
            continue;

        HueMode m;
        m.color = col;
        m.hue = static_cast<double>(ch) * 360.0;
        m.sat = static_cast<double>(cs);
        m.light = static_cast<double>(cl);
        m.count = cTotal;
        m.areaFrac = static_cast<double>(cTotal) * invN;

        const double lumFactor = (m.light < 0.08 || m.light > 0.92) ? 0.35 : 1.0;
        // Sublinear area exponent lets 2-5% focal elements compete against 75% mist/sky
        const double areaScore = std::pow(std::min(m.areaFrac, 0.45), 0.30);
        const double satScore = std::pow(m.sat, 1.35);
        double contrastBonus = 1.0;
        if (bgHueDeg >= 0.0 && bgS >= 0.08f) {
            const double hd = hueDistanceDeg(m.hue, bgHueDeg);
            contrastBonus = 1.0 + 1.15 * (hd / 180.0);
        }
        m.score = areaScore * satScore * lumFactor * contrastBonus;
        candidates.push_back(m);
    }

    std::sort(candidates.begin(), candidates.end(), [](const HueMode &a, const HueMode &b) {
        return a.score > b.score;
    });

    // Greedy NMS: pick hue-diverse modes (>= 36 deg apart) first
    for (const auto &cand : candidates) {
        bool tooClose = false;
        for (const auto &picked : res.modes) {
            if (hueDistanceDeg(cand.hue, picked.hue) < 36.0) {
                tooClose = true;
                break;
            }
        }
        if (!tooClose) {
            res.modes.push_back(cand);
            if (res.modes.size() >= 6)
                break;
        }
    }
    if (res.modes.empty())
        res.isMonochrome = true;
    return res;
}

QColor shiftTone(const QColor &raw, double hueDeltaDeg, double minL, double maxL, double satScale, double minSat, double maxSat) {
    float h = 0.0f, s = 0.0f, l = 0.0f;
    raw.getHslF(&h, &s, &l);
    if (h < 0.0f) {
        const int g = std::clamp(qRound(std::clamp(static_cast<double>(l), minL, maxL) * 255.0), 0, 255);
        return QColor(g, g, g);
    }
    double deg = static_cast<double>(h) * 360.0 + hueDeltaDeg;
    deg = std::fmod(deg, 360.0);
    if (deg < 0.0)
        deg += 360.0;
    if (deg >= 360.0)
        deg = 0.0;
    const double outS = std::clamp(static_cast<double>(s) * satScale, minSat, maxSat);
    const double outL = std::clamp(static_cast<double>(l), minL, maxL);
    return QColor::fromHslF(static_cast<float>(deg / 360.0), static_cast<float>(outS), static_cast<float>(outL));
}

// Build a 6-color Konsole palette (Color1..Color6) strictly faithful to the wallpaper's actual colors:
// - Never injects unrelated rainbow hues (e.g. no random green/pink on a blue+gold wallpaper).
// - Spreads real standout focal colors (e.g. sakura pink, foliage green, gold, peach) across
//   the most visible terminal roles (Color4=Hardware, Color2=Desktop, Color5=System, Color6=Frame/ASCII).
// - For monochrome/B&W wallpapers, pairs crisp lunar silver/slate tones with tasteful moonlight accents.
std::array<QColor, 6> buildWallpaperPalette(const ColorwayResult &cw) {
    // 1. Monochrome / Black & White fallback: sleek silver/pearl + tasteful moonlight (or warm champagne) accents
    if (cw.isMonochrome || cw.modes.empty()) {
        const bool warmBw = (cw.avgVibe.red() > cw.avgVibe.blue() + 6);
        if (warmBw) {
            return {
                QColor(224, 184, 120), // Color1: soft champagne gold accent
                QColor(228, 221, 210), // Color2: warm ivory
                QColor(201, 184, 158), // Color3: warm sand
                QColor(212, 155, 106), // Color4: muted amber accent
                QColor(184, 168, 148), // Color5: warm stone
                QColor(204, 194, 178), // Color6: soft parchment
            };
        }
        return {
            QColor(137, 180, 250), // Color1: moonlight ice-blue accent
            QColor(214, 222, 235), // Color2: crisp lunar silver
            QColor(184, 199, 222), // Color3: cool pearl
            QColor(116, 199, 236), // Color4: glacial cyan accent
            QColor(154, 174, 209), // Color5: soft steel-blue
            QColor(178, 192, 214), // Color6: mist silver-blue
        };
    }

    // Helper: pick readable vivid & light variations of a real extracted mode
    auto vivid = [](const QColor &c) { return makeReadableTone(c, 0.58, 0.72, 0.42, 0.84); };
    auto bright = [](const QColor &c) { return shiftTone(c, 0.0, 0.72, 0.82, 0.95, 0.34, 0.76); };
    auto deep = [](const QColor &c) { return shiftTone(c, 0.0, 0.54, 0.64, 1.15, 0.42, 0.84); };

    const size_t n = cw.modes.size();

    // 2. Single-hue (monochromatic color) wallpaper -> tonal steps + gentle analogous (+/-18 deg) + pearl tint
    if (n == 1) {
        const QColor m0 = cw.modes[0].color;
        return {
            vivid(m0),                                             // Color1: vivid primary
            shiftTone(m0, +18.0, 0.68, 0.78, 1.05, 0.38, 0.80),    // Color2: lighter analogous +
            shiftTone(m0, 0.0, 0.80, 0.86, 0.55, 0.24, 0.48),      // Color3: bright tinted pearl
            deep(m0),                                              // Color4: rich primary
            shiftTone(m0, -18.0, 0.66, 0.76, 1.08, 0.40, 0.82),    // Color5: analogous -
            bright(m0),                                            // Color6: bright primary highlight
        };
    }

    // 3. Two real hue families (e.g. Blue + Gold, Blue + Peach, Red + Blue)
    if (n == 2) {
        const QColor m0 = cw.modes[0].color;
        const QColor m1 = cw.modes[1].color;
        return {
            vivid(m1),                                             // Color1: standout focal accent
            bright(m1),                                            // Color2 (Desktop): bright focal accent
            shiftTone(m1, +8.0, 0.76, 0.84, 0.80, 0.30, 0.68),     // Color3: soft highlight of focal accent
            vivid(m0),                                             // Color4 (Hardware): primary wallpaper color
            shiftTone(m0, +14.0, 0.68, 0.78, 1.00, 0.36, 0.78),    // Color5 (System): lighter primary variant
            bright(m0),                                            // Color6 (Frame/ASCII): bright primary
        };
    }

    // 4. Three or more real hue families (e.g. Sakura Pink + Foliage Green + Misty Blue)
    // Place each real mode into the ANSI slot closest to its natural hue, then fill any unassigned slots
    // strictly with tonal variants of the wallpaper's OWN extracted modes (never foreign rainbow hues!).
    constexpr std::array<double, 6> kAnsiHues = {355.0, 142.0, 44.0, 214.0, 308.0, 182.0};
    constexpr std::array<double, 6> kMaxMatch = {42.0, 50.0, 38.0, 45.0, 48.0, 38.0};

    std::array<QColor, 6> out;
    std::array<bool, 6> slotAssigned{};
    std::vector<bool> modeUsed(n, false);

    struct Match {
        size_t slot = 0;
        size_t modeIdx = 0;
        double dist = 999.0;
    };
    std::vector<Match> matches;
    for (size_t s = 0; s < 6; ++s) {
        for (size_t m = 0; m < n; ++m) {
            const double d = hueDistanceDeg(cw.modes[m].hue, kAnsiHues[s]);
            if (d <= kMaxMatch[s]) {
                matches.push_back({s, m, d});
            }
        }
    }
    std::sort(matches.begin(), matches.end(), [](const Match &a, const Match &b) {
        return a.dist < b.dist;
    });

    for (const auto &mt : matches) {
        if (slotAssigned[mt.slot] || modeUsed[mt.modeIdx])
            continue;
        slotAssigned[mt.slot] = true;
        modeUsed[mt.modeIdx] = true;
        out[mt.slot] = vivid(cw.modes[mt.modeIdx].color);
    }

    // Place any remaining unused real wallpaper modes into open visible slots first (prefer Color5, Color2, Color4, Color1, Color3, Color6)
    constexpr std::array<size_t, 6> kFillOrder = {4, 1, 3, 0, 2, 5};
    for (size_t m = 0; m < n; ++m) {
        if (modeUsed[m])
            continue;
        for (size_t slot : kFillOrder) {
            if (!slotAssigned[slot]) {
                slotAssigned[slot] = true;
                modeUsed[m] = true;
                out[slot] = vivid(cw.modes[m].color);
                break;
            }
        }
    }

    // Fill any still-unassigned slots strictly with lighter/brighter tonal variations of the wallpaper's OWN modes
    size_t variantIdx = 0;
    for (size_t slot : kFillOrder) {
        if (!slotAssigned[slot]) {
            const QColor base = cw.modes[variantIdx % n].color;
            out[slot] = (variantIdx % 2 == 0)
                ? bright(base)
                : shiftTone(base, 12.0, 0.70, 0.80, 0.88, 0.34, 0.74);
            variantIdx++;
        }
    }
    return out;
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
    const QImage img(imagePath);
    if (img.isNull())
        return false;

    const ColorwayResult cw = extractColorway(img);

    // Subtle 14% atmospheric tint into deep dark charcoal -> keeps menus & Dolphin 100% readable while carrying the wallpaper's vibe
    const QColor bgWindow = blendRgb(QColor(15, 16, 20), cw.darkAnchor, 0.14);
    const QColor bgView = blendRgb(QColor(20, 22, 27), cw.darkAnchor, 0.13);
    const QColor bgAlt = blendRgb(QColor(26, 29, 36), cw.darkAnchor, 0.14);
    const QColor bgButton = blendRgb(QColor(28, 31, 39), cw.darkAnchor, 0.15);
    const QColor bgHeader = blendRgb(QColor(18, 20, 25), cw.darkAnchor, 0.14);
    const QColor bgKonsole = blendRgb(QColor(12, 14, 18), cw.darkAnchor, 0.15);

    // Wallpaper-faithful 6-color palette for Konsole (never injects unrelated rainbow colors)
    const std::array<QColor, 6> palette6 = buildWallpaperPalette(cw);

    // Primary & secondary accents for KDE UI
    QColor primaryAccent;
    QColor secondaryAccent;
    QColor tertiaryAccent;
    if (cw.isMonochrome || cw.modes.empty()) {
        const bool warmBw = (cw.avgVibe.red() > cw.avgVibe.blue() + 6);
        if (warmBw) {
            primaryAccent = QColor(224, 184, 120);
            secondaryAccent = QColor(212, 155, 106);
            tertiaryAccent = QColor(228, 221, 210);
        } else {
            primaryAccent = QColor(137, 180, 250);
            secondaryAccent = QColor(116, 199, 236);
            tertiaryAccent = QColor(214, 222, 235);
        }
    } else {
        primaryAccent = makeReadableTone(cw.modes[0].color, 0.56, 0.76, 0.38, 0.84);
        secondaryAccent = cw.modes.size() > 1
            ? makeReadableTone(cw.modes[1].color, 0.58, 0.78, 0.38, 0.84)
            : shiftTone(cw.modes[0].color, +18.0, 0.66, 0.78, 1.0, 0.36, 0.80);
        tertiaryAccent = cw.modes.size() > 2
            ? makeReadableTone(cw.modes[2].color, 0.58, 0.78, 0.36, 0.82)
            : secondaryAccent;
    }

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
