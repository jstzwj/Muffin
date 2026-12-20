#pragma once
#include "render/LayoutBox.h"
#include "render/InlineDisplayMap.h"
#include "render/InlineComposition.h"
#include "render/InlineFormatting.h"
#include "render/InlineTextFormats.h"
#include "render/TextShadowPainter.h"

#include "document/InlineNode.h"
#include "projection/InlineProjection.h"
#include "editor/CursorPosition.h"
#include "html/HtmlTextMeasurer.h"
#include "html/HtmlLayoutResult.h"
#include "math/MathRenderer.h"
#include "math/MathRenderNode.h"
#include "theme/RenderTheme.h"

#include <QColor>
#include <QImage>
#include <QPair>
#include <QPointF>
#include <QPainterPath>
#include <QRectF>
#include <QSizeF>
#include <QStringView>
#include "render/TextLayout.h"
#include <QString>
#include <Qt>
#include <QVector>

#include <functional>
#include <memory>

class QPainter;

namespace muffin {

class CssPaintContext;

class InlineLayout {
public:
  struct BuildOptions {
    QTextOption::WrapMode wrapMode = QTextOption::WrapAtWordBoundaryOrAnywhere;
    bool anywhereMinimum = false;
    LayoutStyleCache* styleCache = nullptr;
    InlineProjectionState projectionState;
    const MarkdownNode* styleNode = nullptr;
    QString documentPath; // resource base belongs to this layout/document, never global CWD
    QHash<QString, std::shared_ptr<void>>* imageResources = nullptr;
    // Same signed source-to-inline coordinate transform as InlineProjection (0 = identity).
    qsizetype sourceBase = 0;
    qsizetype pendingPrefixLength = 0;
    QVector<InlineSourceReplacement> sourceReplacements;
    // When set, misspelled prose words within Text spans receive a SpellCheck underline.
    // Supplied by the builder from the SpellChecker; InlineLayout itself stays free of any
    // spell-check dependency.
    std::function<bool(QStringView)> isMisspelled;
    // Display-only smart punctuation (Convert on Rendering); no-op by default.
    SmartPunctRenderOptions smartPunct;
    // markdown/renderEmoji (default on): decode `:shortcode:` emoji at display
    // time via the projection's decode-span path. Supplied by the builder from
    // the same setting so the painted projection and the editing projection agree.
    bool renderEmoji = true;
    // Base text colour override (e.g. a theme's per-heading colour). Invalid →
    // the layout falls back to theme.textColor() for plain Text runs. Span-level
    // colours (links, code, highlight) still take precedence per span.
    QColor baseTextColor;
    // CSS `:hover { color }` target for the owning element (e.g. a heading).
    // Invalid → no hover recolour. Only the runs that INHERIT the element colour
    // are recoloured at paint time; links/code/del/kbd keep their own colours.
    QColor hoverTextColor;
    // CSS `:focus { color }` target — same mechanism as hoverTextColor, blended
    // on top of the hover target (focus first, then hover) so the two orthogonal
    // states compose. Invalid → no focus recolour.
    QColor focusTextColor;
    qreal lineHeightMultiplier = 0.0;
    Qt::Alignment alignment;
    // CSS text-transform (uppercase/lowercase/capitalize) applied to the projected
    // display text. Length-preserving per-code-point mapping ⇒ offsets stay exact.
    TextTransform textTransform = TextTransform::None;
    // CSS `text-shadow` on the element; present=false ⇒ none.
    TextShadow textShadow;
    // CSS `text-indent` of the block, resolved against its containing block.
    TextIndentLines textIndent;
    // Render a single '\n' soft break as a line break instead of joining it
    // into the paragraph (CommonMark). Defaults off so standalone/test layouts stay CommonMark.
    bool breakOnSingleNewline = false;
    // Active IME composition to splice into the laid-out text at the caret, so the in-progress
    // glyphs push following text right (and wrap) instead of overlapping it. Set only on the caret
    // block. All offsets are PREEDIT-relative (over [0, preeditText.length()]); buildTextLayout
    // shifts them by the caret's display offset when splicing into the composed text.
    QString preeditText;
    QVector<QTextLayout::FormatRange> preeditFormats;
    int preeditCursor = -1;                     // composition caret within the preedit (-1 = none)
    qsizetype preeditInsertAtSourceOffset = -1; // caret CONTENT-LOCAL source offset in this block
    // Generated heading pseudo-elements are supplied by the same resolved theme
    // tree as the host. They are inserted into the inline display stream before
    // shaping so wrapping, hit testing and painting share one geometry.
    std::optional<PseudoElementRule> pseudoBefore;
    std::optional<PseudoElementRule> pseudoAfter;
    QString pseudoBeforeText;
    QString pseudoAfterText;
  };

  InlineLayout() = default;
  InlineLayout(const InlineLayout&) = delete;
  InlineLayout& operator=(const InlineLayout&) = delete;
  InlineLayout(InlineLayout&&) noexcept = default;
  InlineLayout& operator=(InlineLayout&&) noexcept = default;

  void build(const QVector<InlineNode>& inlines, const RenderTheme& theme, qreal width, const QFont& baseFont);
  void build(const QVector<InlineNode>& inlines, const RenderTheme& theme, qreal width, const QFont& baseFont,
             BuildOptions options);
  void build(const QVector<InlineNode>& inlines, QString sourceText, const RenderTheme& theme, qreal width,
             const QFont& baseFont, BuildOptions options);

  // Tables need the formatted runs before the final column width is known.
  // Prepare once, measure intrinsicWidths(), then break the lines at that width.
  void prepare(const QVector<InlineNode>& inlines, QString sourceText, const RenderTheme& theme, qreal width,
               const QFont& baseFont, BuildOptions options);
  bool needsWidthForPreparation() const;
  void layoutPrepared(qreal width, TextIndentLines textIndent);

  QSizeF size() const;
  qreal height() const;
  QRectF visualTextBounds() const;
  QPair<qreal, qreal> intrinsicWidths() const;
  // Baseline Y of the first text line, relative to the layout origin. Includes
  // the line-height centering offset (line.y()), so callers drawing decoration
  // that must align with the first line (placeholder text, list markers) land on
  // the same baseline as the painted text and the caret — which otherwise drift
  // apart under a large theme line-height.
  qreal firstLineBaselineY() const;
  qreal lastLineBaselineY() const;
  // Inline-start edge of the first line, where its first caret and any text
  // typed there begin. Differs from 0 under CSS `text-indent`.
  qreal firstLineX() const;
  // Paint the laid-out text + atoms at `origin`. When a hover and/or focus colour
  // was supplied at build and the corresponding phase > 0, the heading's OWN text
  // runs are recoloured toward a blended target (focus applied first, then hover)
  // — CSS `:hover`/`:focus { color }` animated by the HoverAnimator/FocusAnimator.
  // Implemented by passing foreground-only `selection`s to QTextLayout::draw (a
  // draw-time override), NOT a format swap: setFormats() after endLayout() is
  // broken in this Qt build. Only the runs that inherit the element colour are
  // recoloured; links/code/del/kbd keep their own colours, so the recolour never
  // bleeds into styled spans.
  void paint(QPainter& painter, QPointF origin, qreal hoverPhase = 0.0, qreal focusPhase = 0.0,
             CssPaintContext* context = nullptr, const QString& identity = {}, qsizetype focusSourceOffset = -1,
             const ThemeElementStyle* hostStyle = nullptr) const;
  qsizetype hitTestTextOffset(QPointF localPos) const;
  qsizetype hitTestSourceOffset(QPointF localPos) const;
  QRectF hitTestCursorRect(QPointF localPos) const;
  QString linkHrefAtLocalPos(QPointF localPos) const;
  QString imageSrcAtLocalPos(QPointF localPos) const;
  QRectF cursorRect(qsizetype textOffset) const;
  QRectF cursorRectForSourceOffset(qsizetype sourceOffset) const;
  // Rect of the composition caret within the spliced preedit (empty when no preedit is active).
  // Origin is the layout's top-left, same as cursorRect. EditorView draws the caret from this.
  QRectF preeditCursorRect(QPointF origin) const;
  // True when this layout has an IME preedit spliced into its laid-out text (the composition is
  // rendered by the normal text paint, so EditorView draws only the caret — not overlay glyphs).
  bool hasPreedit() const { return composition_.active(); }
  bool projectionMatchesState(const InlineProjectionState& state) const {
    return !hasPreedit() && projection_.matchesState(state);
  }
  bool hasHtmlContent() const { return hasHtmlContent_; }
  // Painted rects (document space, origin-relative) of the inline math atoms — the same rects
  // paintTextLayoutMathAtoms draws. Exposed so tests can verify atoms shift with the spliced preedit.
  QVector<QRectF> mathAtomRects(QPointF origin) const;
  QVector<QRectF> generatedPseudoRects() const;
  QVector<QRectF> htmlAtomRects() const {
    QVector<QRectF> result;
    for (const auto& atom : htmlAtoms_)
      result.push_back(atom.rect);
    return result;
  }
  int visualLineCount() const;
  int visualLineIndexForTextOffset(qsizetype textOffset) const;
  int visualLineIndexForSourceOffset(qsizetype sourceOffset) const;
  QRectF visualLineRect(int lineIndex) const;
  QRectF allocatedLineRect(int lineIndex) const { return lineBoxes_.value(lineIndex); }
  qsizetype textOffsetAtVisualLineX(int lineIndex, qreal localX) const;
  qsizetype sourceOffsetAtVisualLineX(int lineIndex, qreal localX) const;
  QVector<QRectF> selectionRects(qsizetype startOffset, qsizetype endOffset) const;
  QVector<QRectF> selectionRectsForSourceOffsets(qsizetype startSourceOffset, qsizetype endSourceOffset) const;

  QString plainText() const;
  QString displayText() const;
  void refreshImageResources();
  QString visibleText() const;
  // True when the block has no visible content: empty text and no rendered
  // image. Distinct from plainText().isEmpty(), which is also empty for a
  // paragraph holding only an image with blank alt text (real content).
  bool isEmpty() const { return isEmpty_; }
  int mathAtomCount() const;
  const QVector<LayoutBox>& inlineBoxes() const { return inlineBoxes_; }
  bool stylesMatch(const RenderTheme& theme, const MarkdownNode& owner) const;
  QVector<QTextLayout::FormatRange> debugTextFormats(const RenderTheme& theme, const QFont& baseFont) const;

private:
  qsizetype styleSourceBase_ = 0;
  using OffsetMapEntry = InlineDisplayMap::OffsetMapEntry;
  using DisplayOffsetMapEntry = InlineDisplayMap::DisplayOffsetMapEntry;
  using DisplayOffsetRange = InlineDisplayMap::DisplayOffsetRange;

  struct MathAtom {
    qsizetype displayStart = 0;
    qsizetype displayEnd = 0;
    qsizetype sourceStart = 0;
    qsizetype sourceEnd = 0;
    qsizetype contentSourceStart = 0;
    qsizetype contentSourceEnd = 0;
    qsizetype visibleStart = 0;
    qsizetype visibleEnd = 0;
    std::shared_ptr<math::MathLayoutResult> layout;
  };

  struct ImageAtom {
    qsizetype displayStart = 0;
    qsizetype displayEnd = 0;
    qsizetype sourceStart = 0;
    qsizetype sourceEnd = 0;
    qsizetype visibleStart = 0;
    qsizetype visibleEnd = 0;
    QString srcUrl;
    QString resourceUrl;
    QSizeF displaySize;
    std::shared_ptr<const LayoutBox> cssBox;
    QImage image;
    bool loaded = false;
  };

  struct HtmlAtom {
    qsizetype displayStart = 0, displayEnd = 0, sourceStart = 0, sourceEnd = 0, visibleStart = 0, visibleEnd = 0;
    std::shared_ptr<html::HtmlLayoutResult> layout;
    QRectF crop, rect;
    qreal baseline = 0;
    QMarginsF margin;
    QVector<qsizetype> sourceOffsets;
  };
  void buildHtmlAtoms(qreal width, const QFont& font, const BuildOptions& options);

  struct GeneratedPseudoAtom {
    enum class Kind { Text, Shape, Icon };
    qsizetype rangeStart = 0, rangeEnd = 0;
    qsizetype displayStart = 0;
    qsizetype displayEnd = 0;
    qreal advance = 0.0;
    qreal width = 0.0;
    qreal height = 0.0;
    qreal marginLeft = 0.0;
    qreal marginRight = 0.0;
    qreal baseline = 0.0;
    QRectF rect;
    LayoutBox box;
    QRectF iconRect;
    bool block = false;
    bool before = false;
    qsizetype visibleAnchor = 0;
    QString href;
    qsizetype hostRangeStart = -1, hostRangeEnd = -1;
    qsizetype hostSourceStart = -1, hostSourceEnd = -1;
    int hostRun = -1;
    Kind kind = Kind::Shape;
    QString text;
    PseudoElementRule rule;
    QFont font;
    bool semanticImage = false;
    bool semanticFillCurrentColor = false;
    std::shared_ptr<const CssImageResource> imageResource;
    QVector<int> fragments;
  };

  using HtmlFormatSpan = InlineHtmlFormatSpan;

  void buildOffsetMapFromProjection();
  struct HtmlInlineBoxRun {
    qsizetype start = 0, end = 0;
    LayoutBox box;
  };
  QVector<HtmlInlineBoxRun> htmlInlineBoxRuns_;
  void buildHtmlFormatSpans(const RenderTheme& theme, qreal width);
  void buildInlineBoxSpacing();
  void buildGeneratedPseudoAtoms(const RenderTheme& theme, const QFont& baseFont, qreal width,
                                 const BuildOptions& options);
  void insertGeneratedPseudoText(const QString& text, const PseudoElementRule& rule, GeneratedPseudoAtom::Kind kind,
                                 const QFont& font, qreal width, qreal height, qreal marginLeft, qreal marginRight,
                                 bool before, qsizetype projectionAnchor, qsizetype visibleAnchor, QString href = {},
                                 qsizetype layoutPosition = -1);
  void buildMathAtoms(const QVector<InlineNode>& inlines, const RenderTheme& theme, qreal width);
  void buildImageAtoms(const QVector<InlineNode>& inlines, const RenderTheme& theme, qreal width,
                       const QString& documentPath, QHash<QString, std::shared_ptr<void>>* resources);
  QString texForInlineMathSpan(const QVector<InlineNode>& inlines, const InlineProjectionSpan& span) const;
  void prepareTextLayout(const RenderTheme& theme, const QFont& baseFont);
  QString shapingText() const;
  // Map a display-space offset to a composed-text offset, accounting for the spliced preedit
  // (offsets strictly after the splice point advance by the preedit length; the splice point itself
  // and everything before are unchanged). Identity when no preedit is spliced.
  int toLayoutOffset(int displayOffset) const;
  // From the layout's own format ranges, collect the contiguous display-offset
  // runs whose effective foreground is the element's base colour (i.e. they
  // inherit it) — exactly the runs a `:hover { color }` should recolour. Spans
  // with their own foreground (links/code/del/kbd/HTML-colour) and transparent
  // atom placeholders are excluded by construction. Computed once at build.
  void computeHoverRecolourRanges(const QVector<QTextLayout::FormatRange>& formats, const RenderTheme& theme);
  void paintTextLayoutCodeSpans(QPainter& painter, QPointF origin) const;
  void paintTextLayoutInlineDecorations(QPainter& painter, QPointF origin) const;
  void paintTextLayoutHtmlBackgrounds(QPainter& painter, QPointF origin) const;
  void paintTextLayoutHtmlKeyboardSpans(QPainter& painter, QPointF origin) const;
  // Offscreen-render the text as an alpha mask, recolour to the shadow colour,
  // blur, and composite at origin + offset (behind the crisp text).
  void paintTextShadow(QPainter& painter, QPointF origin, const TextShadow& shadow, const QVector<QRectF>& rects = {},
                       const QVector<QTextLayout::FormatRange>& formats = {}) const;
  void paintTextLayoutMathAtoms(QPainter& painter, QPointF origin) const;
  void paintTextLayoutImageAtoms(QPainter& painter, QPointF origin) const;
  QRectF imageAtomRect(const ImageAtom& atom) const;
  void paintGeneratedPseudoAtoms(QPainter& painter, QPointF origin, CssPaintContext* context, const QString& identity,
                                 qreal hoverPhase, qreal focusPhase, qsizetype focusSourceOffset) const;
  int generatedPseudoState(const GeneratedPseudoAtom& atom, QPainter& painter, QPointF origin,
                           const CssPaintContext& context, qreal hoverPhase, qreal focusPhase,
                           qsizetype focusSourceOffset) const;
  void paintImagePreview(QPainter& painter, QPointF origin) const;
  QVector<QTextLayout::FormatRange> textLayoutFormats(const RenderTheme& theme, const QFont& baseFont,
                                                      const QString& layoutText) const;
  qsizetype visibleOffsetForDisplayOffset(qsizetype displayOffset) const;
  qsizetype displayOffsetForVisibleOffset(qsizetype visibleOffset) const;
  qsizetype projectionDisplayOffsetForLayoutOffset(qsizetype layoutOffset, InlineProjectionBias bias) const;
  qsizetype layoutDisplayOffsetForProjectionOffset(qsizetype projectionOffset, InlineProjectionBias bias) const;
  bool layoutDisplayOffsetForSourceOffset(qsizetype sourceOffset, InlineProjectionBias bias,
                                          qsizetype& layoutOffset) const;
  DisplayOffsetRange layoutDisplayRangeForProjectionRange(qsizetype projectionStart, qsizetype projectionEnd) const;
  struct TextLayoutPointHit;
  TextLayoutPointHit textLayoutHitForPoint(QPointF localPos) const;
  qsizetype textLayoutDisplayOffsetForPoint(QPointF localPos) const;
  QRectF textLayoutCursorRectForDisplayOffset(qsizetype displayOffset) const;
  QVector<QRectF> selectionRectsForDisplayOffsets(qsizetype startDisplayOffset, qsizetype endDisplayOffset) const;

  std::unique_ptr<TextLayout> textLayout_;
  mutable TextShadowPainter shadowPainter_;
  QSizeF size_;

  QColor baseTextColorOverride_; // invalid → theme.textColor() for plain runs
  QColor hoverTextColor_;        // invalid → no hover recolour (CSS :hover colour)
  QColor focusTextColor_;        // invalid → no focus recolour (CSS :focus colour)
  QColor baseRunColor_;          // the element base colour the own-text runs render in
  QVector<QPair<int, int>>
      hoverRecolourRanges_; // display-offset runs that inherit the base colour (used by both hover and focus recolour)
  qreal lineHeightMultiplier_ = 0.0;
  qreal zoomScale_ = 1;
  Qt::Alignment alignment_;
  QTextOption::WrapMode wrapMode_ = QTextOption::WrapAtWordBoundaryOrAnywhere;
  bool anywhereMinimum_ = false;
  TextShadow textShadow_; // present=false ⇒ no shadow
  TextIndentLines textIndent_;
  std::shared_ptr<const LayoutBox> codeStyle_;
  QVector<LayoutBox> inlineBoxes_;
  QVector<QRectF> lineBoxes_;
  QHash<qsizetype, std::shared_ptr<const LayoutBox>> spanStyles_;
  struct ElementRun {
    qsizetype start = 0, end = 0, sourceStart = 0, sourceEnd = 0;
    int parent = -1;
    int ancestorDepth = 0;
    qsizetype paintStart = 0, paintEnd = 0;
    QString identity;
    std::shared_ptr<const LayoutBox> style;
    QVector<int> fragments;
    QPainterPath contentPath;
  };
  QVector<ElementRun> elementRuns_;
  void buildInlineBoxes();
  QVector<GeneratedPseudoAtom> generatedPseudoAtoms_;
  struct InlinePseudoFingerprint {
    qsizetype sourceOffset = 0;
    QString tag, pseudo;
    quint64 fingerprint = 0;
    int ancestorDepth = -1;
  };
  QVector<InlinePseudoFingerprint> inlinePseudoFingerprints_;
  QVector<quint64> inlineImageFingerprints_;
  quint64 pseudoBeforeFingerprint_ = 0, pseudoAfterFingerprint_ = 0;
  QVector<QTextLayout::FormatRange> generatedPseudoFormats_;
  GradientSpec markGradient_;
  QString plainText_;
  bool isEmpty_ = true;
  bool hasHtmlContent_ = false;
  InlineDisplayMap displayMap_;
  InlineComposition composition_;
  // Active IME preedit spliced into layoutText_ (NOT displayText_ — the projection/offset maps stay
  // pristine). Empty/-1 when no composition is active. Set from BuildOptions in build(); read in
  // buildTextLayout (splice), the decoration painters (toLayoutOffset), and preeditCursorRect.
  QString preeditText_;
  QVector<QTextLayout::FormatRange> preeditFormats_;
  int preeditCursor_ = -1; // composition caret within the preedit
  qsizetype preeditInsertAtSourceOffset_ = -1;
  QVector<MathAtom> mathAtoms_;
  QVector<ImageAtom> imageAtoms_;
  QVector<std::shared_ptr<void>> imageResources_;
  QVector<HtmlAtom> htmlAtoms_;
  QVector<ImageAtom> previewAtoms_; // Active images rendered as block preview below text
  qreal previewHeight_ = 0.0;       // Total height of image previews
  QVector<HtmlFormatSpan> htmlFormatSpans_;

  QVector<InlineSpacer> inlineSpacers_;
  InlineProjection projection_;
  math::MathRenderer mathRenderer_;
  std::function<bool(QStringView)> isMisspelled_;
};

} // namespace muffin
