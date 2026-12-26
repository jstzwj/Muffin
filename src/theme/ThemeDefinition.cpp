#include "theme/ThemeDefinition.h"
#include "diagnostics/ScopedPerfProbe.h"
#include "render/LayoutResources.h"
#include "theme/ThemeFontDecoder.h"
#include "theme/FontRendering.h"
#include <QCryptographicHash>
#include <QGuiApplication>

#include "theme/CssThemeMapper.h"
#include "theme/CssThemeParser.h"

#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <QUrl>
#include <QStringList>
#include <QtGlobal>
#include <algorithm>

namespace muffin {

namespace {
Q_LOGGING_CATEGORY(themeLoadPerf, "muffin.perf.detail", QtWarningMsg)

QColor parseColor(const QJsonObject& colors, const char* key) {
  const QJsonValue v = colors.value(QLatin1String(key));
  if (!v.isString()) {
    return QColor();
  }
  QColor c = cssColor(v.toString());
  return c.isValid() ? c : QColor();
}

Qt::Alignment alignmentFromString(const QString& value) {
  const QString v = value.trimmed().toLower();
  if (v == QStringLiteral("left")) {
    return Qt::AlignLeft;
  }
  if (v == QStringLiteral("right")) {
    return Qt::AlignRight;
  }
  if (v == QStringLiteral("center")) {
    return Qt::AlignHCenter;
  }
  if (v == QStringLiteral("justify")) {
    return Qt::AlignJustify;
  }
  return Qt::Alignment();
}

QString alignmentToString(Qt::Alignment alignment) {
  if (alignment & Qt::AlignJustify) {
    return QStringLiteral("justify");
  }
  if (alignment & Qt::AlignHCenter) {
    return QStringLiteral("center");
  }
  if (alignment & Qt::AlignRight) {
    return QStringLiteral("right");
  }
  if (alignment & Qt::AlignLeft) {
    return QStringLiteral("left");
  }
  return QString();
}

// Legacy lookup API. Rendering uses each theme snapshot's aliases instead, so
// selecting a different theme cannot replace an existing document's fonts.
QHash<QString, QString>& fontFaceAliases() {
  static QHash<QString, QString> map;
  return map;
}

// Register each selected face as a private family. Identity includes every
// selected face's contents and descriptors. CSS chooses the face explicitly,
// rather than relying on platform matchers to preserve arbitrary CSS weights;
// registerPrivateFont reuses process registrations by content. Must run on the
// GUI thread, before layout uses the new snapshot's family aliases.
QHash<QString, QString> registerThemeFonts(const CssThemeSheet& sheet) {
  diag::ScopedPerfProbe perf("theme.registerFonts", themeLoadPerf());
  QHash<QString, QString> aliases;
  if (!qobject_cast<QGuiApplication*>(QCoreApplication::instance()))
    return aliases;
  LayoutResources::instance(); // Observe font database changes before registering a face.
  struct Face {
    QString family;
    PreparedThemeFont source;
    int weight;
    bool italic;
    QString localFamily;
  };
  QHash<QString, QHash<QString, Face>> families;
  for (const CssFontFace& ff : sheet.fontFaces()) {
    bool valid = false;
    const auto weightText = ff.weight.trimmed().toLower();
    const int weight = weightText == "normal" ? 400 : weightText == "bold" ? 700 : weightText.toInt(&valid);
    if (weight < 1 || weight > 1000 || (!valid && weightText != "normal" && weightText != "bold"))
      continue;
    const auto style = ff.style.trimmed().toLower();
    if (style != "normal" && style != "italic" && style != "oblique")
      continue;
    const auto family = ff.family.toLower(), faceKey = QString::number(weight) + '/' + (style != "normal" ? '1' : '0');
    const auto sources = ff.sources.isEmpty() ? QStringList{ff.srcPath} : ff.sources;
    for (const auto& target : sources) {
      if (target.startsWith("local:")) {
        const auto wanted = target.mid(6);
        const auto available = QFontDatabase::families();
        const auto found = std::find_if(available.begin(), available.end(), [&](const auto& name) {
          return name.compare(wanted, Qt::CaseInsensitive) == 0;
        });
        // A local() source intentionally refers to the installed family.
        if (found != available.end()) {
          families[family].insert(faceKey, {ff.family, {}, weight, style != "normal", *found});
          break;
        }
        continue;
      }
      QByteArray source;
      if (target.startsWith("data:", Qt::CaseInsensitive)) {
        const auto comma = target.indexOf(',');
        if (comma < 0 || target.size() - comma > 64 * 1024 * 1024 * 4 / 3)
          continue;
        const auto data = target.mid(comma + 1).toUtf8();
        source = target.left(comma).contains(";base64", Qt::CaseInsensitive)
                     ? QByteArray::fromBase64(data, QByteArray::AbortOnBase64DecodingErrors)
                     : QByteArray::fromPercentEncoding(data);
      } else {
        QFile file(target);
        if (!file.open(QIODevice::ReadOnly) || file.size() > 64 * 1024 * 1024)
          continue;
        source = file.readAll();
      }
      auto prepared = prepareThemeFont(source, weight, style != "normal");
      // Corrupt candidates must not suppress later usable src fallbacks.
      if (prepared.native.isEmpty())
        continue;
      families[family].insert(faceKey, {ff.family, std::move(prepared), weight, style != "normal", {}});
      break;
    }
  }
  for (auto it = families.cbegin(); it != families.cend(); ++it) {
    auto keys = it->keys();
    keys.sort();
    diag::ScopedPerfProbe digestPerf("font.familyIdentity", themeLoadPerf());
    QCryptographicHash digest(QCryptographicHash::Sha256);
    digest.addData(it.key().toUtf8());
    for (const auto& key : keys) {
      digest.addData(key.toUtf8());
      digest.addData(it->value(key).source.digest);
      digest.addData(it->value(key).localFamily.toUtf8());
    }
    const auto privateFamily = "MuffinTheme-" + QString::fromLatin1(digest.result().toHex().left(24));
    for (const auto& key : keys) {
      const auto& face = it->value(key);
      const auto registered =
          face.localFamily.isEmpty()
              ? registerPrivateFont(face.source, privateFamily + '-' + QString(key).replace('/', '-'), face.weight,
                                    face.italic)
              : face.localFamily;
      if (!registered.isEmpty()) {
        aliases.insert(font_rendering::fontFaceAliasKey(it.key(), face.weight, face.italic), registered);
        if (!aliases.contains(it.key()) || (face.weight == 400 && !face.italic))
          aliases.insert(it.key(), registered);
      }
    }
  }
  for (auto it = aliases.cbegin(); it != aliases.cend(); ++it)
    fontFaceAliases().insert(it.key(), it.value());
  return aliases;
}

} // namespace

bool ThemeDefinition::valid() const {
  // Text is the one essential token: a theme with no readable text colour is
  // unusable. A missing background is legitimate (a CSS theme may leave the
  // viewport to a browser-like default) and is synthesised by the CSS loader /
  // derived for chrome, so it is not a validity gate. Chrome fields all fall
  // back to document colours, so they need not be present either.
  return colors.text.isValid();
}

ThemeDefinition ThemeDefinition::fromJson(const QJsonObject& json, const QString& idHint) {
  ThemeDefinition d;
  d.isBuiltIn = false;
  d.id = (idHint.isEmpty() ? json.value(QStringLiteral("name")).toString() : idHint).toLower();
  d.label = json.value(QStringLiteral("label")).toString(d.id);
  const QJsonObject c = json.value(QStringLiteral("colors")).toObject();

  ThemeColors& k = d.colors;
  k.background = parseColor(c, "background");
  k.text = parseColor(c, "text");
  k.muted = parseColor(c, "muted");
  k.link = parseColor(c, "link");
  k.codeBackground = parseColor(c, "codeBackground");
  k.codeBorder = parseColor(c, "codeBorder");
  k.quoteBorder = parseColor(c, "quoteBorder");
  k.tableBorder = parseColor(c, "tableBorder");
  k.tableHeaderBackground = parseColor(c, "tableHeaderBackground");
  k.tableAlternateBackground = parseColor(c, "tableAlternateBackground");
  k.highlight = parseColor(c, "highlight");
  k.selection = parseColor(c, "selection");
  k.codeBlockBackground = parseColor(c, "codeBlockBackground");
  k.headingAccentColor = parseColor(c, "headingAccentColor");
  k.blockquoteBackground = parseColor(c, "blockquoteBackground");
  k.chromeBackground = parseColor(c, "chromeBackground");
  k.chromeText = parseColor(c, "chromeText");
  k.chromeMuted = parseColor(c, "chromeMuted");
  k.chromeDisabled = parseColor(c, "chromeDisabled");
  k.surface = parseColor(c, "surface");
  k.canvas = parseColor(c, "canvas");
  k.border = parseColor(c, "border");
  k.hover = parseColor(c, "hover");
  k.selected = parseColor(c, "selected");
  k.accent = parseColor(c, "accent");
  k.serifBody = c.value(QStringLiteral("serifBody")).toBool(false);

  // Optional typography block (Muffin-native JSON themes; CSS themes go
  // through fromCss instead). Absent → all fields stay default/empty.
  const QJsonObject t = json.value(QStringLiteral("typography")).toObject();
  if (!t.isEmpty()) {
    ThemeTypography& ty = d.typography;
    ty.bodyFont = t.value(QStringLiteral("bodyFont")).toString();
    ty.headingFont = t.value(QStringLiteral("headingFont")).toString();
    ty.codeFont = t.value(QStringLiteral("codeFont")).toString();
    ty.mathFont = t.value(QStringLiteral("mathFont")).toString();
    ty.bodySizePt = t.value(QStringLiteral("bodySizePt")).toDouble(0.0);
    ty.mathSizePt = t.value(QStringLiteral("mathSizePt")).toDouble(0.0);
    ty.lineHeight = t.value(QStringLiteral("lineHeight")).toDouble(0.0);
    const QJsonArray sizes = t.value(QStringLiteral("headingSizePt")).toArray();
    for (int i = 0; i < 6 && i < sizes.size(); ++i) {
      ty.headingSizePt[i] = sizes.at(i).toDouble(0.0);
    }
    const QJsonArray hcols = t.value(QStringLiteral("headingColor")).toArray();
    for (int i = 0; i < 6 && i < hcols.size(); ++i) {
      QColor hc(hcols.at(i).toString());
      if (hc.isValid()) {
        ty.headingColor[i] = hc;
      }
    }
    ty.bodyAlignment = alignmentFromString(t.value(QStringLiteral("bodyAlignment")).toString());
    const QJsonArray aligns = t.value(QStringLiteral("headingAlignment")).toArray();
    for (int i = 0; i < 6 && i < aligns.size(); ++i) {
      ty.headingAlignment[i] = alignmentFromString(aligns.at(i).toString());
    }
    const QJsonArray weights = t.value(QStringLiteral("headingFontWeight")).toArray();
    for (int i = 0; i < 6 && i < weights.size(); ++i) {
      if (weights.at(i).isDouble()) {
        ty.headingFontWeight[i] = weights.at(i).toInt();
        ty.headingFontWeightSet[i] = true;
      }
    }
    const QJsonArray italics = t.value(QStringLiteral("headingItalic")).toArray();
    for (int i = 0; i < 6 && i < italics.size(); ++i) {
      if (italics.at(i).isBool()) {
        ty.headingItalic[i] = italics.at(i).toBool();
        ty.headingItalicSet[i] = true;
      }
    }
  }

  // Derive chrome defaults from the document palette when a theme file omits
  // them, so a minimal (document-colours-only) JSON still renders sanely.
  deriveChromeDefaults(k);
  k.isDark = c.value(QStringLiteral("isDark")).toBool(k.background.lightness() < 128);
  return d;
}

QJsonObject ThemeDefinition::toJson() const {
  QJsonObject c;
  auto put = [&c](const char* key, const QColor& col) {
    if (col.isValid()) {
      c.insert(QLatin1String(key), col.name(QColor::HexArgb));
    }
  };
  put("background", colors.background);
  put("text", colors.text);
  put("muted", colors.muted);
  put("link", colors.link);
  put("codeBackground", colors.codeBackground);
  put("codeBorder", colors.codeBorder);
  put("quoteBorder", colors.quoteBorder);
  put("tableBorder", colors.tableBorder);
  put("tableHeaderBackground", colors.tableHeaderBackground);
  put("tableAlternateBackground", colors.tableAlternateBackground);
  put("highlight", colors.highlight);
  put("selection", colors.selection);
  put("codeBlockBackground", colors.codeBlockBackground);
  put("headingAccentColor", colors.headingAccentColor);
  put("blockquoteBackground", colors.blockquoteBackground);
  put("chromeBackground", colors.chromeBackground);
  put("chromeText", colors.chromeText);
  put("chromeMuted", colors.chromeMuted);
  put("chromeDisabled", colors.chromeDisabled);
  put("surface", colors.surface);
  put("canvas", colors.canvas);
  put("border", colors.border);
  put("hover", colors.hover);
  put("selected", colors.selected);
  put("accent", colors.accent);
  if (colors.serifBody) {
    c.insert(QStringLiteral("serifBody"), true);
  }
  c.insert(QStringLiteral("isDark"), colors.isDark);

  QJsonObject root;
  root.insert(QStringLiteral("name"), id);
  root.insert(QStringLiteral("label"), label);
  root.insert(QStringLiteral("colors"), c);

  // Only emit typography when the theme actually sets any of it, so legacy
  // themes round-trip unchanged.
  const ThemeTypography& ty = typography;
  bool anyHeadingTypography = false;
  for (int i = 0; i < 6; ++i) {
    anyHeadingTypography = anyHeadingTypography || ty.headingAlignment[i] != Qt::Alignment() ||
                           ty.headingFontWeightSet[i] || ty.headingItalicSet[i];
  }
  const bool hasTypo = !(ty.bodyFont.isEmpty() && ty.headingFont.isEmpty() && ty.codeFont.isEmpty() &&
                         ty.mathFont.isEmpty() && ty.bodySizePt == 0.0 && ty.mathSizePt == 0.0 &&
                         ty.lineHeight == 0.0 && ty.bodyAlignment == Qt::Alignment() && !anyHeadingTypography);
  if (hasTypo) {
    QJsonObject t;
    if (!ty.bodyFont.isEmpty())
      t.insert(QStringLiteral("bodyFont"), ty.bodyFont);
    if (!ty.headingFont.isEmpty())
      t.insert(QStringLiteral("headingFont"), ty.headingFont);
    if (!ty.codeFont.isEmpty())
      t.insert(QStringLiteral("codeFont"), ty.codeFont);
    if (!ty.mathFont.isEmpty())
      t.insert(QStringLiteral("mathFont"), ty.mathFont);
    if (ty.bodySizePt != 0.0)
      t.insert(QStringLiteral("bodySizePt"), ty.bodySizePt);
    if (ty.mathSizePt != 0.0)
      t.insert(QStringLiteral("mathSizePt"), ty.mathSizePt);
    if (ty.lineHeight != 0.0)
      t.insert(QStringLiteral("lineHeight"), ty.lineHeight);
    QJsonArray sizes;
    bool anySize = false;
    for (int i = 0; i < 6; ++i) {
      sizes.append(ty.headingSizePt[i]);
      if (ty.headingSizePt[i] != 0.0)
        anySize = true;
    }
    if (anySize)
      t.insert(QStringLiteral("headingSizePt"), sizes);
    QJsonArray hcols;
    bool anyHcol = false;
    for (int i = 0; i < 6; ++i) {
      if (ty.headingColor[i].isValid()) {
        hcols.append(ty.headingColor[i].name(QColor::HexArgb));
        anyHcol = true;
      } else {
        hcols.append(QJsonValue::Null);
      }
    }
    if (anyHcol)
      t.insert(QStringLiteral("headingColor"), hcols);
    const QString bodyAlignment = alignmentToString(ty.bodyAlignment);
    if (!bodyAlignment.isEmpty()) {
      t.insert(QStringLiteral("bodyAlignment"), bodyAlignment);
    }
    QJsonArray aligns;
    bool anyAlign = false;
    for (int i = 0; i < 6; ++i) {
      const QString a = alignmentToString(ty.headingAlignment[i]);
      if (!a.isEmpty()) {
        aligns.append(a);
        anyAlign = true;
      } else {
        aligns.append(QJsonValue::Null);
      }
    }
    if (anyAlign) {
      t.insert(QStringLiteral("headingAlignment"), aligns);
    }
    QJsonArray weights;
    bool anyWeight = false;
    for (int i = 0; i < 6; ++i) {
      if (ty.headingFontWeightSet[i]) {
        weights.append(ty.headingFontWeight[i]);
        anyWeight = true;
      } else {
        weights.append(QJsonValue::Null);
      }
    }
    if (anyWeight) {
      t.insert(QStringLiteral("headingFontWeight"), weights);
    }
    QJsonArray italics;
    bool anyItalic = false;
    for (int i = 0; i < 6; ++i) {
      if (ty.headingItalicSet[i]) {
        italics.append(ty.headingItalic[i]);
        anyItalic = true;
      } else {
        italics.append(QJsonValue::Null);
      }
    }
    if (anyItalic) {
      t.insert(QStringLiteral("headingItalic"), italics);
    }
    root.insert(QStringLiteral("typography"), t);
  }
  return root;
}

void ThemeDefinition::deriveChromeDefaults(ThemeColors& k) {
  // Derive chrome defaults from the document palette when a theme omits them, so
  // a minimal (document-colours-only) theme still renders sane chrome. Shared by
  // fromJson and the CSS mapper. isDark is intentionally NOT set here.
  if (!k.chromeBackground.isValid())
    k.chromeBackground = k.background;
  if (!k.chromeText.isValid())
    k.chromeText = k.text;
  if (!k.chromeMuted.isValid())
    k.chromeMuted = k.muted;
  // Disabled/ghosted text + controls (menu items, dialog buttons/inputs/…).
  // Distinct from chromeMuted, which is ACTIVE secondary text (toolbar/sidebar/
  // scrollbar): muted needs only a gentle de-emphasis, disabled must read as
  // clearly unavailable. Reusing chromeMuted for both (the old design) left
  // disabled only ~1 step above the ink on light themes (e.g. GitHub #333 ink
  // → #515 "disabled") — indistinguishable from enabled. Fade the body ink
  // halfway toward the page background instead: a strong ghosting cue that
  // needs no isDark branch (blending toward the bg fades correctly on light
  // AND dark pages, so this is safe to derive before isDark is set).
  if (!k.chromeDisabled.isValid()) {
    const QColor ink = k.text.isValid() ? k.text : QColor(0x33, 0x33, 0x33);
    const QColor bg = k.background.isValid() ? k.background : QColor(0xff, 0xff, 0xff);
    k.chromeDisabled =
        QColor(int(ink.red() + (bg.red() - ink.red()) * 0.5), int(ink.green() + (bg.green() - ink.green()) * 0.5),
               int(ink.blue() + (bg.blue() - ink.blue()) * 0.5));
  }
  if (!k.surface.isValid())
    k.surface = k.background;
  // canvas = the tone behind cards. A minimal theme usually omits it, so derive
  // a subtle step off the base tones for depth (lighter themes get a faint gray
  // canvas; darker themes get a marginally darker one) rather than going flat.
  if (!k.canvas.isValid()) {
    const QColor base = k.chromeBackground.isValid() ? k.chromeBackground : k.background;
    k.canvas = base.lightness() < 128 ? base.darker(112) : k.surface.darker(104);
  }
  if (!k.border.isValid()) {
    // Chrome hairline (splitter, menu/status-bar separators, control outlines).
    // This is a UI-delimiter job: it needs ENOUGH contrast against the chrome
    // background to read. codeBorder is a DIFFERENT job — theme authors tune it
    // deliberately faint (e.g. github #e7eaed) so `code` blends into prose.
    // Reusing codeBorder here made every control/menu/splitter edge inherit a
    // prose-blend tone, washing borders out on light themes (the "preferences
    // inputs look too pale under github" report). Derive the hairline
    // independently with a stronger step so it reads on every theme; codeBorder
    // (and thus code-fence outlines) stays exactly as the theme declared it.
    const QColor base = k.chromeBackground.isValid() ? k.chromeBackground : k.background;
    k.border = base.lightness() < 128 ? base.lighter(140) : base.darker(125);
  }
  // Code background — the FILL of inline code spans / code fences / math+HTML
  // block bodies. A theme that declares no `background` on `code` / `.md-fences`
  // (pixyll: `code { color:#7a7a7a }` only; variable-only themes) leaves this
  // invalid. InlineLayout::paintTextLayoutCodeSpans sets a QBrush from it, and Qt
  // paints an unset brush as solid black — the black chip behind every inline code
  // span. The hover / selected tokens below fall back to it too, so an invalid
  // codeBackground ALSO turns menu-item hover, tool-button hover and sidebar-row
  // selection black (via hexRgb's invalid → #000000). Derive a subtle step off the
  // page background so the chip is always visible-but-soft. Runs BEFORE codeBorder
  // so the border derives from a real code background, not the page background.
  if (!k.codeBackground.isValid()) {
    const QColor base = k.background.isValid() ? k.background : QColor(0xff, 0xff, 0xff);
    k.codeBackground = base.lightness() < 128 ? base.lighter(125) : base.darker(106);
  }
  // Code-block background follows the inline code background (the RenderTheme
  // getter already falls back this way; centralize it so ThemeDefinition is sane).
  if (!k.codeBlockBackground.isValid()) {
    k.codeBlockBackground = k.codeBackground;
  }
  // Code border — inline code spans, code fences, math/HTML block outlines, plus
  // the soft UI lines that borrow it (thematic-break rule, code-fence scrollbar
  // track, heading badge). A theme that declares no `border` on `code` /
  // `.md-fences` leaves this invalid, and Qt renders an unset QPen/QBrush as
  // solid black — the black box around every inline code span on Night/Pixyll/
  // Newsprint/Whitey. Derive a subtle edge off the code background (one step
  // darker on light pages, lighter on dark) so the outline stays
  // visible-but-soft on every theme. Themes that DO declare a border (e.g.
  // github #e7eaed) keep their explicit colour. This runs AFTER the chrome-
  // hairline block above, so the hairline still sees the original (possibly
  // invalid) codeBorder before this fallback fills it in.
  if (!k.codeBorder.isValid()) {
    QColor base = k.codeBackground;
    if (base.alpha() < 255) {
      const QColor canvas = k.background.isValid() ? k.background : QColor(Qt::white);
      const qreal alpha = base.alphaF();
      base = QColor(qRound(base.red() * alpha + canvas.red() * (1 - alpha)),
                    qRound(base.green() * alpha + canvas.green() * (1 - alpha)),
                    qRound(base.blue() * alpha + canvas.blue() * (1 - alpha)));
    }
    k.codeBorder = base.lightness() < 128 ? base.lighter(140) : base.darker(112);
  }
  if (!k.hover.isValid())
    k.hover = k.codeBackground;
  if (!k.selected.isValid())
    k.selected = k.codeBackground;
  if (!k.accent.isValid())
    k.accent = k.link;
  // Chrome selection pair. `selected` is authored for the editor's text selection
  // and may carry alpha (newsprint: rgba(32,43,51,.63) over cream). As a chrome fill
  // that alpha composites against whatever is underneath — inside the Win11 combo
  // popup the unpainted band is BLACK, so a dark translucent selection renders as a
  // black row with near-black chromeText on it. Flatten the tint onto `surface`
  // (what the selected row actually sits on) so the fill is opaque and stable, then
  // pair it with white or chromeText by luminance — dark fills get light text, the
  // pairing the theme author already chose for prose selection (newsprint ships
  // --active-file-text-color: white for exactly this tint).
  {
    const QColor fillBase = k.selected.isValid() ? k.selected : QColor(0x33, 0x33, 0x33);
    const QColor base = k.surface.isValid() ? k.surface : QColor(0xff, 0xff, 0xff);
    const qreal alpha = fillBase.alphaF();
    const QColor flattened(int(fillBase.red() * alpha + base.red() * (1.0 - alpha)),
                           int(fillBase.green() * alpha + base.green() * (1.0 - alpha)),
                           int(fillBase.blue() * alpha + base.blue() * (1.0 - alpha)));
    k.chromeSelection = flattened;
    // Pair the fill with the best-contrasting text: the theme's own ink when it
    // already separates (keeps authored hues), else white or near-black. A plain
    // "dark fill → white, light fill → chromeText" rule breaks on dark themes,
    // whose chromeText is itself LIGHT — a light selected fill there needs dark ink.
    const qreal fillL = flattened.lightnessF();
    const QColor ink = k.chromeText.isValid() ? k.chromeText : QColor(0x1a, 0x1a, 0x1a);
    const qreal inkDistance = qAbs(ink.lightnessF() - fillL) * 1.05; // prefer theme ink on ties
    const qreal whiteDistance = qAbs(1.0 - fillL);
    const qreal blackDistance = fillL;
    k.chromeSelectionText =
        inkDistance >= whiteDistance && inkDistance >= blackDistance
            ? ink
            : (whiteDistance >= blackDistance ? QColor(0xff, 0xff, 0xff) : QColor(0x1a, 0x1a, 0x1a));
  }
  // Highlight (==mark==) background — most themes declare no `mark`, leaving it
  // invalid (the `==text==` fill, and BlockLayoutBuilder's HTML palette, both
  // paint an unset brush as solid black). Default to a soft amber (dark amber on
  // dark pages). isDark is not set here, so derive from the page luminance.
  if (!k.highlight.isValid()) {
    const QColor base = k.background.isValid() ? k.background : QColor(0xff, 0xff, 0xff);
    k.highlight = base.lightness() < 128 ? QColor(0x6a, 0x53, 0x16) : QColor(0xff, 0xf1, 0x73);
  }
  // Text-selection background — a theme with no ::selection leaves it invalid and
  // the source-mode selection paints black. Default to a soft accent blue.
  if (!k.selection.isValid()) {
    k.selection = k.accent.isValid() ? k.accent : (k.link.isValid() ? k.link : QColor(0x3b, 0x82, 0xf6));
  }
}

ThemeDefinition ThemeDefinition::fromCss(const QString& cssPath, const QString& id) {
  QFile f(cssPath);
  if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
    return ThemeDefinition{}; // default-constructed → invalid (no background/text)
  }
  const QString text = [&] {
    diag::ScopedPerfProbe perf("theme.readCss", themeLoadPerf());
    return QString::fromUtf8(f.readAll());
  }();
  f.close();
  // @import urls resolve relative to the CSS file's directory. Works for both
  // filesystem paths and :/resource paths (QFile/QDir handle both).
  const QString baseDir = QFileInfo(cssPath).absolutePath();
  const auto sheet = CssThemeParser::parse(text, baseDir, QFileInfo(cssPath).absoluteFilePath());
  // Register @font-face fonts before translation so the font-family stacks the
  // mapper reads are backed by registered typefaces by the time anything paints.
  const auto fontSheet = [&] {
    diag::ScopedPerfProbe perf("theme.evaluateFontSheet", themeLoadPerf());
    return sheet.evaluated({});
  }();
  const auto aliases = registerThemeFonts(fontSheet);
  auto definition = CssThemeMapper::fromSheet(sheet, id);
  definition.fontAliases = aliases;
  return definition;
}

QHash<QString, QString> ThemeDefinition::registerFonts(const CssThemeSheet& sheet) {
  return registerThemeFonts(sheet);
}

QString ThemeDefinition::fontFamilyAlias(const QString& declaredName) {
  // Resolve a CSS @font-face declared family name to the family name QFontDatabase
  // registered (the font file's internal name), or empty if it isn't an @font-face
  // alias. See fontFaceAliases() for why this mapping is necessary.
  if (declaredName.isEmpty()) {
    return {};
  }
  const auto& map = fontFaceAliases();
  const auto it = map.constFind(declaredName.toLower());
  return it != map.constEnd() ? it.value() : QString();
}

const std::vector<ThemeDefinition>& ThemeDefinition::builtIns() {
  // Built-ins are authored as community-CSS CSS at :/themes/<id>.css and
  // loaded through the SAME fromCss path as user themes — one format, one
  // code path. The display order + labels are fixed here; the colours live in
  // the CSS. testFromDefinitionReproducesBuiltIns guards that each CSS built-in
  // still reproduces the matching RenderTheme factory bit-for-bit.
  static const std::vector<ThemeDefinition> kBuiltIns = [] {
    std::vector<ThemeDefinition> out;
    for (const auto& descriptor : builtInDescriptors())
      if (auto d = builtIn(descriptor.id))
        out.push_back(std::move(*d));
    return out;
  }();
  return kBuiltIns;
}

const std::vector<ThemeDescriptor>& ThemeDefinition::builtInDescriptors() {
  static const std::vector<ThemeDescriptor> descriptors = {
      {QStringLiteral("github"), QStringLiteral("GitHub"), true},
      {QStringLiteral("newsprint"), QStringLiteral("Newsprint"), true},
      {QStringLiteral("night"), QStringLiteral("Night"), true},
      {QStringLiteral("pixyll"), QStringLiteral("Pixyll"), true},
      {QStringLiteral("whitey"), QStringLiteral("Whitey"), true},
      {QStringLiteral("muffin-light"), QStringLiteral("Muffin Light"), true},
      {QStringLiteral("muffin-dark"), QStringLiteral("Muffin Dark"), true}};
  return descriptors;
}

std::optional<ThemeDefinition> ThemeDefinition::builtIn(const QString& id) {
  static QHash<QString, ThemeDefinition> loaded;
  if (const auto found = loaded.constFind(id); found != loaded.cend())
    return *found;
  for (const auto& descriptor : builtInDescriptors()) {
    if (descriptor.id == id) {
      auto d = fromCss(QStringLiteral(":/themes/%1.css").arg(id), id);
      d.label = descriptor.label;
      d.isBuiltIn = true;
      if (!d.valid())
        return std::nullopt;
      loaded.insert(id, d);
      return d;
    }
  }
  return std::nullopt;
}

} // namespace muffin
