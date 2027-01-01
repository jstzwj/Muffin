#include "editor/VirtualSourceEdit.h"
#include <QSignalBlocker>
#include "editor/EditorController.h"
#include "editor/EditorKeyRouting.h"
#include "editor/InputMethodReplacement.h"
#include "editor/ShortcutSettings.h"
#include "editor/TypewriterScroll.h"

#include "document/DocumentSession.h"
#include "document/PendingBlockMarker.h"
#include "editor/WordBoundary.h"
#include "editor/ProseSpacing.h"
#include "io/FilePathOps.h"
#include "io/MuffinMime.h"
#include "projection/SelectionSerializer.h"
#include "spellcheck/SpellChecker.h"
#include "theme/FontRendering.h"
#include "theme/ChromeStyleSheet.h"
#include "theme/RenderTheme.h"

#include <QApplication>
#include <QAccessible>
#include <QAccessibleEvent>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDragLeaveEvent>
#include <QDrag>
#include <QDropEvent>
#include <QFileInfo>
#include <QFocusEvent>
#include "render/TextLayout.h"
#include <QInputMethodEvent>
#include <QInputMethod>
#include <QKeyEvent>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QRegularExpression>
#include <QScrollBar>
#include <QTextCharFormat>
#include <QTextOption>
#include <QTimer>
#include <QUrl>
#include <QVariant>

#include <algorithm>
#include <cmath>
#include <limits>

namespace muffin {
namespace {

constexpr int kGutterWidth = 48;
constexpr int kTextInset = 16;
constexpr qreal kLineSpacingScale = 1.4;
constexpr qsizetype kLongLineThreshold = 16 * 1024;
constexpr int kMaxCachedLayouts = 256;
constexpr QChar kZeroWidthSpace(0x200b);

// The centered band while the caret is kept in the middle, the comfort band otherwise.
TypewriterBand typewriterBand(bool cursorMiddle, int viewportHeight) {
  return cursorMiddle ? TypewriterBand::centered(viewportHeight) : TypewriterBand::comfort(viewportHeight);
}

QTextCharFormat sourceFormat(QColor foreground, bool bold = false) {
  QTextCharFormat format;
  format.setForeground(foreground);
  if (bold)
    format.setFontWeight(QFont::Bold);
  return format;
}

void appendRegexFormats(const QString& text, const QRegularExpression& regex, const QTextCharFormat& format,
                        QVector<QTextLayout::FormatRange>& ranges) {
  auto iterator = regex.globalMatch(text);
  while (iterator.hasNext()) {
    const QRegularExpressionMatch match = iterator.next();
    ranges.push_back(QTextLayout::FormatRange{static_cast<int>(match.capturedStart()),
                                              static_cast<int>(match.capturedLength()), format});
  }
}

QVector<QTextLayout::FormatRange> sourceFormats(const QString& text, const SourceEditorColors& colors) {
  QVector<QTextLayout::FormatRange> ranges;
  const auto whole = [&](const QTextCharFormat& format) {
    ranges.push_back(QTextLayout::FormatRange{0, static_cast<int>(text.size()), format});
  };

  static const QRegularExpression headingRe(QStringLiteral("^(#{1,6})(\\s.*)?$"));
  const QRegularExpressionMatch heading = headingRe.match(text);
  if (text.startsWith(QStringLiteral("```")) || text.startsWith(QStringLiteral("~~~"))) {
    whole(sourceFormat(colors.fence));
  } else if (heading.hasMatch()) {
    whole(sourceFormat(colors.heading, true));
  } else {
    static const QRegularExpression quoteRe(QStringLiteral("^\\s*>+"));
    static const QRegularExpression listRe(QStringLiteral("^\\s*(?:[-+*]|\\d+[.)])\\s+"));
    static const QRegularExpression codeRe(QStringLiteral("`[^`]*`"));
    static const QRegularExpression linkRe(QStringLiteral("!?\\[([^\\]]*)\\]\\(([^\\)]*)\\)"));
    static const QRegularExpression emphasisRe(QStringLiteral("(\\*\\*|__|\\*|_|~~)"));
    static const QRegularExpression tableRe(QStringLiteral("\\|"));
    appendRegexFormats(text, quoteRe, sourceFormat(colors.quote), ranges);
    appendRegexFormats(text, listRe, sourceFormat(colors.listMarker), ranges);
    QTextCharFormat code = sourceFormat(colors.inlineCodeText);
    code.setBackground(colors.inlineCodeBackground);
    appendRegexFormats(text, codeRe, code, ranges);
    appendRegexFormats(text, emphasisRe, sourceFormat(colors.emphasis), ranges);
    appendRegexFormats(text, tableRe, sourceFormat(colors.table), ranges);

    auto links = linkRe.globalMatch(text);
    while (links.hasNext()) {
      const QRegularExpressionMatch match = links.next();
      ranges.push_back({static_cast<int>(match.capturedStart()), static_cast<int>(match.capturedLength()),
                        sourceFormat(colors.linkTarget)});
      if (match.capturedStart(1) >= 0) {
        ranges.push_back({static_cast<int>(match.capturedStart(1) - 1), static_cast<int>(match.capturedLength(1) + 2),
                          sourceFormat(colors.linkLabel)});
      }
    }
  }

  QTextCharFormat zeroWidth = sourceFormat(colors.zeroWidthText, true);
  zeroWidth.setBackground(colors.zeroWidthBackground);
  for (qsizetype i = 0; i < text.size(); ++i) {
    if (text.at(i) == kZeroWidthSpace) {
      ranges.push_back({static_cast<int>(i), 1, zeroWidth});
    }
  }

  SpellChecker& checker = SpellChecker::instance();
  if (checker.isEnabled()) {
    static const QRegularExpression wordRe(QStringLiteral("[\\p{L}][\\p{L}'\\x{2019}]*"),
                                           QRegularExpression::UseUnicodePropertiesOption);
    static const QRegularExpression skipRe(
        QStringLiteral("`[^`]*`|\\b(?:https?|ftp|file)://\\S+|\\bwww\\.[^\\s]+|[\\w.+-]+@[\\w-]+(?:\\.[\\w-]+)+"));
    QVector<QPair<int, int>> skip;
    auto skips = skipRe.globalMatch(text);
    while (skips.hasNext()) {
      const auto match = skips.next();
      skip.push_back({static_cast<int>(match.capturedStart()), static_cast<int>(match.capturedEnd())});
    }
    QTextCharFormat spell;
    spell.setUnderlineColor(colors.spell);
    spell.setUnderlineStyle(QTextCharFormat::SpellCheckUnderline);
    auto words = wordRe.globalMatch(text);
    while (words.hasNext()) {
      const auto match = words.next();
      if (match.capturedLength() <= 1)
        continue;
      const int start = static_cast<int>(match.capturedStart());
      const int end = static_cast<int>(match.capturedEnd());
      const bool excluded = std::any_of(skip.cbegin(), skip.cend(), [start, end](const auto& range) {
        return start < range.second && end > range.first;
      });
      if (!excluded && !checker.isCorrect(match.captured())) {
        ranges.push_back({start, end - start, spell});
      }
    }
  }
  return ranges;
}

int boundedScrollRange(qint64 value) {
  return static_cast<int>(qBound<qint64>(qint64(0), value, static_cast<qint64>(std::numeric_limits<int>::max())));
}

QColor mixColor(const QColor& from, const QColor& to, qreal amount) {
  const qreal t = qBound<qreal>(0.0, amount, 1.0);
  return QColor::fromRgbF(
      from.redF() + (to.redF() - from.redF()) * t, from.greenF() + (to.greenF() - from.greenF()) * t,
      from.blueF() + (to.blueF() - from.blueF()) * t, from.alphaF() + (to.alphaF() - from.alphaF()) * t);
}

qreal linearColorChannel(qreal channel) {
  return channel <= 0.04045 ? channel / 12.92 : std::pow((channel + 0.055) / 1.055, 2.4);
}

qreal colorLuminance(const QColor& color) {
  return 0.2126 * linearColorChannel(color.redF()) + 0.7152 * linearColorChannel(color.greenF()) +
         0.0722 * linearColorChannel(color.blueF());
}

qreal colorContrast(const QColor& a, const QColor& b) {
  const qreal lighter = qMax(colorLuminance(a), colorLuminance(b));
  const qreal darker = qMin(colorLuminance(a), colorLuminance(b));
  return (lighter + 0.05) / (darker + 0.05);
}

QColor ensureContrast(const QColor& color, const QColor& background, qreal minimum, bool dark) {
  if (colorContrast(color, background) >= minimum)
    return color;

  const QColor target = dark ? QColor(Qt::white) : QColor(Qt::black);
  qreal low = 0.0;
  qreal high = 1.0;
  for (int i = 0; i < 12; ++i) {
    const qreal middle = (low + high) / 2.0;
    if (colorContrast(mixColor(color, target, middle), background) >= minimum) {
      high = middle;
    } else {
      low = middle;
    }
  }
  return mixColor(color, target, high);
}

} // namespace

struct VirtualSourceEdit::LineLayout {
  int line = 0;
  qsizetype sourceStart = 0;
  qsizetype length = 0;
  QString text;
  std::unique_ptr<TextLayout> layout;
  int height = 1;
  qreal width = 0.0;
  bool longLine = false;
};

SourceEditorColors SourceEditorColors::fromTheme(const RenderTheme& theme) {
  const bool dark = theme.backgroundColor().lightness() < 128;
  SourceEditorColors colors;
  colors.background = theme.backgroundColor();
  colors.text = theme.textColor();
  // Source syntax has many foreground colours, including the selection's own
  // accent. Use a quiet theme tint and a paired ink colour for every selected
  // glyph, independent of its syntax. Flatten alpha once so the current-line
  // background cannot change the selection's contrast.
  const QColor accent = theme.selectionColor().isValid() ? theme.selectionColor() : theme.linkColor();
  colors.selection =
      mixColor(colors.background, QColor::fromRgb(accent.rgb()), qMin<qreal>(accent.alphaF(), dark ? 0.26 : 0.24));
  colors.selection.setAlpha(255);
  colors.selectionText = ensureContrast(colors.text, colors.selection, 4.5, colorLuminance(colors.selection) < 0.179);
  colors.inlineCodeText = theme.textColor();
  colors.inlineCodeBackground = theme.codeBackgroundColor();
  colors.spell = theme.spellCheckColor();
  colors.linkTarget = theme.linkColor();
  colors.heading = dark ? QColor(QStringLiteral("#ff8fb3")) : QColor(QStringLiteral("#e34f8b"));
  colors.emphasis = dark ? QColor(QStringLiteral("#ff7ad9")) : QColor(QStringLiteral("#a00070"));
  colors.listMarker = dark ? QColor(QStringLiteral("#ffb347")) : QColor(QStringLiteral("#c27a00"));
  colors.linkLabel = dark ? QColor(QStringLiteral("#ffc070")) : QColor(QStringLiteral("#c77700"));
  colors.fence = dark ? QColor(QStringLiteral("#e0a85a")) : QColor(QStringLiteral("#8a5a00"));
  colors.quote = dark ? QColor(QStringLiteral("#8b949e")) : QColor(QStringLiteral("#7a7a7a"));
  colors.table = dark ? QColor(QStringLiteral("#6cb6ff")) : QColor(QStringLiteral("#1a60a8"));
  // Keep source chrome in the active theme's tonal range. The old fixed
  // near-black gutter detached medium-dark themes such as Night from the page.
  colors.gutterBackground = mixColor(colors.background, QColor(Qt::black), dark ? 0.08 : 0.025);
  colors.lineNumber =
      ensureContrast(mixColor(colors.background, colors.text, 0.65), colors.gutterBackground, 3.1, dark);
  colors.currentLine = mixColor(colors.background, QColor(Qt::black), dark ? 0.12 : 0.04);
  colors.zeroWidthText = colors.heading;
  colors.zeroWidthBackground = dark ? QColor(QStringLiteral("#3a2230")) : QColor(QStringLiteral("#fff0f6"));
  return colors;
}

VirtualSourceEdit::VirtualSourceEdit(QWidget* parent)
    : QAbstractScrollArea(parent), colors_(SourceEditorColors::fromTheme(RenderTheme::github())) {
  setFocusPolicy(Qt::StrongFocus);
  retranslateAccessibility();
  setAttribute(Qt::WA_InputMethodEnabled, true);
  setAcceptDrops(true);
  setFrameShape(QFrame::NoFrame);
  setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
  setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  viewport()->setCursor(Qt::IBeamCursor);
  viewport()->setMouseTracking(true);
  sourceFont_ = font_rendering::sourceEditorFont();
  lineNumberFont_ = sourceFont_;
  lineNumberFont_.setPointSizeF(10.0);
  cursorTimer_ = new QTimer(this);
  cursorTimer_->setInterval(QApplication::cursorFlashTime() / 2);
  caretResetClock_.start();
  caretFrameClock_.start();
  focusOpacityTimer_ = new QTimer(this);
  focusOpacityTimer_->setTimerType(Qt::PreciseTimer);
  connect(focusOpacityTimer_, &QTimer::timeout, this, &VirtualSourceEdit::onFocusOpacityTick);
  dragScrollTimer_ = new QTimer(this);
  dragScrollTimer_->setInterval(40);
  connect(dragScrollTimer_, &QTimer::timeout, this, [this] {
    if (isReadOnly() || dropPosition_ < 0) {
      clearDropPosition();
      return;
    }
    const auto step = [](int position, int minimum, int maximum) {
      constexpr int margin = 20;
      if (position < minimum + margin)
        return -qBound(1, minimum + margin - position, 48);
      if (position > maximum - margin)
        return qBound(1, position - maximum + margin, 48);
      return 0;
    };
    verticalScrollBar()->setValue(verticalScrollBar()->value() + step(dropPoint_.y(), 0, viewport()->height()));
    if (!wordWrap_)
      horizontalScrollBar()->setValue(horizontalScrollBar()->value() +
                                      step(dropPoint_.x(), kGutterWidth + kTextInset, viewport()->width()));
    updateDropPosition(dropPoint_);
  });
  connect(cursorTimer_, &QTimer::timeout, this, &VirtualSourceEdit::onCaretTimerTick);
  connect(verticalScrollBar(), &QScrollBar::valueChanged, viewport(), qOverload<>(&QWidget::update));
  connect(horizontalScrollBar(), &QScrollBar::valueChanged, viewport(), qOverload<>(&QWidget::update));
  connect(&SpellChecker::instance(), &SpellChecker::enabledChanged, this, [this] {
    invalidateLayoutCache();
    viewport()->update();
  });
  connect(&SpellChecker::instance(), &SpellChecker::languageChanged, this, [this] {
    invalidateLayoutCache();
    viewport()->update();
  });
  applyScrollBarStyle();
  resetGeometryIndex(false);
}

void VirtualSourceEdit::retranslateAccessibility() {
  setAccessibleName(QCoreApplication::translate("muffin::VirtualSourceEdit", "Markdown source editor"));
  setAccessibleDescription(QCoreApplication::translate("muffin::VirtualSourceEdit", "Plain-text Markdown source"));
}

void VirtualSourceEdit::changeEvent(QEvent* event) {
  QAbstractScrollArea::changeEvent(event);
  if (event->type() == QEvent::LanguageChange) {
    retranslateAccessibility();
  }
}

const PieceTable& VirtualSourceEdit::source() const {
  return session_ ? session_->markdownText() : standalone_;
}

PieceTable& VirtualSourceEdit::standaloneSource() {
  return standalone_;
}

void VirtualSourceEdit::bindSession(DocumentSession* session) {
  if (session_ == session)
    return;
  QObject::disconnect(replacementConnection_);
  QObject::disconnect(editingConnection_);
  QObject::disconnect(textConnection_);
  historyController_.reset();
  session_ = session;
  invalidateTextDrags();
  if (session_) {
    textConnection_ = connect(session_, &DocumentSession::documentTextChanged, this, [this] { syncFromSession(); });
    historyController_ = std::make_unique<EditorController>();
    historyController_->attach(session_, nullptr);
    connect(historyController_.get(), &EditorController::historySelectionRestored, this,
            [this](qsizetype anchor, qsizetype cursor) {
              if (anchor >= 0 && cursor >= 0) {
                anchor_ = boundedOffset(anchor);
                cursor_ = boundedOffset(cursor);
              }
            });
    editingConnection_ =
        connect(session_, &DocumentSession::editingAvailabilityChanged, this, [this] { updateReadOnlyState(); });
    replacementConnection_ = connect(session_, &DocumentSession::documentAboutToBeReplaced, this, [this] {
      invalidateTextDrags();
      undoStack_.clear();
      redoStack_.clear();
      cursor_ = anchor_ = 0;
      preferredColumn_ = -1;
      preedit_.clear();
      preeditFormats_.clear();
      preeditCursor_ = -1;
    });
  }
  undoStack_.clear();
  redoStack_.clear();
  syncFromSession(false);
  updateReadOnlyState();
}

void VirtualSourceEdit::syncFromSession(bool preserveCursor) {
  // A full-parse fallback publishes the new text while applyEdit still owns
  // the caret, undo record and incremental line-height update.
  if (applyingEdit_)
    return;
  invalidateTextDrags();
  if (!preserveCursor)
    cursor_ = anchor_ = 0;
  cursor_ = boundedOffset(cursor_);
  anchor_ = boundedOffset(anchor_);
  resetGeometryIndex(preserveCursor);
  emitCursorPosition();
}

void VirtualSourceEdit::notifyDocumentChanged() {
  // Our own delta is reconciled by applyEdit after the session has emitted its signals.
  if (applyingEdit_)
    return;
  invalidateTextDrags();
  undoStack_.clear();
  redoStack_.clear();
  cursor_ = boundedOffset(cursor_);
  anchor_ = boundedOffset(anchor_);
  resetGeometryIndex(true);
}

void VirtualSourceEdit::setStandaloneText(QString text) {
  invalidateTextDrags();
  QObject::disconnect(replacementConnection_);
  QObject::disconnect(editingConnection_);
  QObject::disconnect(textConnection_);
  historyController_.reset();
  session_ = nullptr;
  standalone_ = PieceTable(std::move(text));
  cursor_ = anchor_ = 0;
  undoStack_.clear();
  redoStack_.clear();
  resetGeometryIndex(false);
  emitCursorPosition();
  updateReadOnlyState();
}

QString VirtualSourceEdit::text() const {
  return source().toString();
}
qsizetype VirtualSourceEdit::cursorPosition() const {
  return cursor_;
}
qsizetype VirtualSourceEdit::anchorPosition() const {
  return anchor_;
}
qsizetype VirtualSourceEdit::selectionStart() const {
  return qMin(anchor_, cursor_);
}
qsizetype VirtualSourceEdit::selectionEnd() const {
  return qMax(anchor_, cursor_);
}
bool VirtualSourceEdit::hasSelection() const {
  return anchor_ != cursor_;
}

QString VirtualSourceEdit::selectedText() const {
  return hasSelection() ? source().mid(selectionStart(), selectionEnd() - selectionStart()) : QString();
}

qsizetype VirtualSourceEdit::boundedOffset(qsizetype offset) const {
  return qBound<qsizetype>(0, offset, source().size());
}

qsizetype VirtualSourceEdit::previousCharacterOffset(qsizetype offset) const {
  return words::previousCharacterOffset(source(), offset);
}

qsizetype VirtualSourceEdit::nextCharacterOffset(qsizetype offset) const {
  return words::nextCharacterOffset(source(), offset);
}

qsizetype VirtualSourceEdit::previousWordOffset(qsizetype offset) const {
  return words::previousWordOffset(source(), offset);
}

qsizetype VirtualSourceEdit::nextWordOffset(qsizetype offset) const {
  return words::nextWordOffset(source(), offset);
}

void VirtualSourceEdit::setCursorPosition(qsizetype position, bool keepAnchor) {
  resetSelectionDrag();
  moveCursorTo(position, keepAnchor);
  ensureCursorVisible();
}

void VirtualSourceEdit::setSelection(qsizetype start, qsizetype end) {
  resetSelectionDrag();
  anchor_ = boundedOffset(start);
  cursor_ = boundedOffset(end);
  preferredColumn_ = -1;
  resetCursorBlink();
  ensureCursorVisible();
  emitCursorPosition();
  viewport()->update();
}

void VirtualSourceEdit::selectAll() {
  setSelection(0, source().size());
}

int VirtualSourceEdit::lineForOffset(qsizetype offset) const {
  return qMax(0, source().lineForOffset(boundedOffset(offset)) - 1);
}

qsizetype VirtualSourceEdit::lineStart(int zeroBasedLine) const {
  return source().lineStartOffset(qBound(0, zeroBasedLine + 1, source().lineCount()));
}

qsizetype VirtualSourceEdit::lineEnd(int zeroBasedLine) const {
  return source().lineEndOffset(qBound(0, zeroBasedLine + 1, source().lineCount()));
}

QString VirtualSourceEdit::lineText(int zeroBasedLine) const {
  const qsizetype start = lineStart(zeroBasedLine);
  const qsizetype end = lineEnd(zeroBasedLine);
  return start >= 0 && end >= start ? source().mid(start, end - start) : QString();
}

void VirtualSourceEdit::selectLine() {
  const int line = lineForOffset(cursor_);
  setSelection(lineStart(line), lineEnd(line));
}

std::pair<qsizetype, qsizetype> VirtualSourceEdit::wordRangeAt(qsizetype position) const {
  const qsizetype bounded = boundedOffset(position);
  const int line = lineForOffset(bounded);
  return words::wordRangeAt(source(), bounded, lineStart(line), lineEnd(line));
}

void VirtualSourceEdit::selectWord() {
  const auto [start, end] = wordRangeAt(cursor_);
  setSelection(start, end);
}

void VirtualSourceEdit::toggleInlineMarkup(const QString& prefix, const QString& suffix) {
  qsizetype start = selectionStart(), end = selectionEnd();
  const bool reversed = cursor_ < anchor_;
  QString content = source().mid(start, end - start);
  qsizetype contentStart = start;
  QString replacement;
  if (content.size() >= prefix.size() + suffix.size() && content.startsWith(prefix) && content.endsWith(suffix)) {
    content = content.mid(prefix.size(), content.size() - prefix.size() - suffix.size());
    replacement = content;
  } else if (start >= prefix.size() && end + suffix.size() <= source().size() &&
             source().mid(start - prefix.size(), prefix.size()) == prefix &&
             source().mid(end, suffix.size()) == suffix) {
    start -= prefix.size();
    end += suffix.size();
    contentStart = start;
    replacement = content;
  } else {
    replacement = prefix + content + suffix;
    contentStart += prefix.size();
  }
  if (applyEdit(start, end, replacement, true)) {
    const auto contentEnd = contentStart + content.size();
    setSelection(reversed ? contentEnd : contentStart, reversed ? contentStart : contentEnd);
    // Redo must restore the selected content / skeleton's interior caret too.
    updateHistorySelection();
  }
}

bool VirtualSourceEdit::applyEdit(qsizetype start, qsizetype end, const QString& inserted, bool recordUndo,
                                  qsizetype caret) {
  if (isReadOnly())
    return false;
  start = boundedOffset(start);
  end = qBound(start, end, source().size());
  EditRecord record;
  record.start = start;
  record.removed = source().mid(start, end - start);
  record.inserted = inserted;
  if (record.removed == record.inserted)
    return false;
  record.beforeAnchor = anchor_;
  record.beforeCursor = cursor_;
  record.afterAnchor = record.afterCursor = start + (caret < 0 ? inserted.size() : caret);
  const int firstLine = lineForOffset(start);
  const int lastLine = lineForOffset(end);
  const qsizetype oldLineCount = source().lineCount();

  applyingEdit_ = true;
  if (session_) {
    // A structural change can extend beyond the local parse window; the session then re-parses
    // the whole document, so the source edit applies either way.
    if (session_->applyTextEdit(start, end - start, inserted) == TextEditResult::Rejected) {
      applyingEdit_ = false;
      return false;
    }
  } else {
    standaloneSource().replace(start, end, inserted);
  }
  applyingEdit_ = false;
  invalidateTextDrags();

  anchor_ = record.afterAnchor;
  cursor_ = record.afterCursor;
  if (recordUndo) {
    if (session_) {
      session_->undoStack().push(EditTransaction(EditTransaction::Kind::ReplaceDocumentText, {},
                                                 SourceTextCommand{{start, record.removed, inserted},
                                                                   record.beforeAnchor,
                                                                   record.beforeCursor,
                                                                   record.afterAnchor,
                                                                   record.afterCursor}));
    } else {
      undoStack_.push_back(record);
      redoStack_.clear();
    }
  }
  invalidateLayoutCache();
  const qsizetype replacementLines = lastLine - firstLine + 1 + source().lineCount() - oldLineCount;
  heights_.replaceLines(firstLine, lastLine - firstLine + 1, replacementLines);
  // Measure the edited line and the caret before updating the range: an estimated single row
  // can otherwise clamp a wrapped paragraph's scrollbar to zero on every keystroke.
  heights_.setHeight(firstLine, measuredLineHeight(firstLine));
  const int caretLine = lineForOffset(cursor_);
  heights_.setHeight(caretLine, measuredLineHeight(caretLine));
  updateScrollBars();
  preferredColumn_ = -1;
  resetCursorBlink();
  ensureCursorVisible();
  emitCursorPosition();
  emit editApplied();
  if (QAccessible::isActive()) {
    QAccessibleTextUpdateEvent event(this, static_cast<int>(start), record.removed, inserted);
    QAccessible::updateAccessibility(&event);
  }
  viewport()->update();
  return true;
}

void VirtualSourceEdit::insertText(const QString& text, bool userInput) {
  // An empty replacement still removes the selection (including Replace All's whole document).
  if (text.isEmpty() && !hasSelection())
    return;
  QString normalized = text;
  normalized.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
  normalized.replace(QLatin1Char('\r'), QLatin1Char('\n'));
  const auto caret = userInput && session_
                         ? prose_spacing::prepareInput(*session_, selectionStart(), selectionEnd(), normalized)
                         : normalized.size();
  applyEdit(selectionStart(), selectionEnd(), normalized, true, caret);
}

void VirtualSourceEdit::paste() {
  if (isReadOnly())
    return;
  // A non-text clipboard is not an instruction to delete the selection.
  const auto text = QApplication::clipboard()->text();
  if (!text.isEmpty())
    insertText(text, true);
}

void VirtualSourceEdit::replaceSelection(const QString& text) {
  if (hasSelection())
    insertText(text);
}

void VirtualSourceEdit::replaceAllWithUndo(const QString& text) {
  QString normalized = text;
  normalized.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
  normalized.replace(QLatin1Char('\r'), QLatin1Char('\n'));
  applyEdit(0, source().size(), normalized, true);
}

void VirtualSourceEdit::deleteForward() {
  if (hasSelection()) {
    applyEdit(selectionStart(), selectionEnd(), {}, true);
  } else if (cursor_ < source().size()) {
    qsizetype end = cursor_ + 1;
    if (source().at(cursor_).isHighSurrogate() && end < source().size() && source().at(end).isLowSurrogate())
      ++end;
    applyEdit(cursor_, end, {}, true);
  }
}

void VirtualSourceEdit::deleteBackward() {
  if (hasSelection()) {
    applyEdit(selectionStart(), selectionEnd(), {}, true);
  } else if (cursor_ > 0) {
    qsizetype start = cursor_ - 1;
    if (source().at(start).isLowSurrogate() && start > 0 && source().at(start - 1).isHighSurrogate())
      --start;
    applyEdit(start, cursor_, {}, true);
  }
}

void VirtualSourceEdit::deleteWord() {
  const auto [start, end] = wordRangeAt(cursor_);
  if (start != end)
    applyEdit(start, end, {}, true);
}

void VirtualSourceEdit::deleteLineContent() {
  const int line = lineForOffset(cursor_);
  applyEdit(lineStart(line), lineEnd(line), {}, true);
}

void VirtualSourceEdit::deleteWholeLine() {
  const int line = lineForOffset(cursor_);
  qsizetype start = lineStart(line);
  qsizetype end = lineEnd(line);
  if (line + 1 < source().lineCount()) {
    end = lineStart(line + 1);
  }
  applyEdit(start, end, {}, true);
}

void VirtualSourceEdit::moveCurrentLineUp() {
  const int line = lineForOffset(cursor_);
  if (line <= 0)
    return;
  const qsizetype previousStart = lineStart(line - 1);
  const qsizetype currentStart = lineStart(line);
  const qsizetype currentEnd = lineEnd(line);
  const QString previous = source().mid(previousStart, currentStart - previousStart - 1);
  const QString current = source().mid(currentStart, currentEnd - currentStart);
  const qsizetype column = cursor_ - currentStart;
  if (applyEdit(previousStart, currentEnd, current + QLatin1Char('\n') + previous, true)) {
    setCursorPosition(previousStart + qMin(column, static_cast<qsizetype>(current.size())));
    updateHistorySelection();
  }
}

void VirtualSourceEdit::moveCurrentLineDown() {
  const int line = lineForOffset(cursor_);
  if (line + 1 >= source().lineCount())
    return;
  const qsizetype currentStart = lineStart(line);
  const qsizetype nextStart = lineStart(line + 1);
  const qsizetype nextEnd = lineEnd(line + 1);
  const QString current = source().mid(currentStart, nextStart - currentStart - 1);
  const QString next = source().mid(nextStart, nextEnd - nextStart);
  const qsizetype column = cursor_ - currentStart;
  if (applyEdit(currentStart, nextEnd, next + QLatin1Char('\n') + current, true)) {
    setCursorPosition(currentStart + next.size() + 1 + qMin(column, static_cast<qsizetype>(current.size())));
    updateHistorySelection();
  }
}

bool VirtualSourceEdit::canUndo() const {
  return !isReadOnly() && (historyController_ ? historyController_->canUndo() : !undoStack_.isEmpty());
}
bool VirtualSourceEdit::canRedo() const {
  return !isReadOnly() && (historyController_ ? historyController_->canRedo() : !redoStack_.isEmpty());
}

bool VirtualSourceEdit::applyEditRecord(const EditRecord& record, bool reverse) {
  if (record.batch) {
    standalone_ = reverse ? record.batch->before : record.batch->after;
    anchor_ = reverse ? record.beforeAnchor : record.afterAnchor;
    cursor_ = reverse ? record.beforeCursor : record.afterCursor;
    invalidateTextDrags();
    resetGeometryIndex(true);
    ensureCursorVisible();
    emitCursorPosition();
    emit editApplied();
    return true;
  }
  const QString& remove = reverse ? record.inserted : record.removed;
  const QString& insert = reverse ? record.removed : record.inserted;
  if (source().mid(record.start, remove.size()) != remove)
    return false;
  if (applyEdit(record.start, record.start + remove.size(), insert, false)) {
    anchor_ = reverse ? record.beforeAnchor : record.afterAnchor;
    cursor_ = reverse ? record.beforeCursor : record.afterCursor;
    ensureCursorVisible();
    emitCursorPosition();
    return true;
  }
  return false;
}

void VirtualSourceEdit::undo() {
  if (!canUndo())
    return;
  if (historyController_) {
    replayHistory(true);
    return;
  }
  EditRecord record = undoStack_.takeLast();
  if (applyEditRecord(record, true)) {
    redoStack_.push_back(std::move(record));
  } else {
    undoStack_.push_back(std::move(record));
  }
}

void VirtualSourceEdit::redo() {
  if (!canRedo())
    return;
  if (historyController_) {
    replayHistory(false);
    return;
  }
  EditRecord record = redoStack_.takeLast();
  if (applyEditRecord(record, false)) {
    undoStack_.push_back(std::move(record));
  } else {
    redoStack_.push_back(std::move(record));
  }
}

void VirtualSourceEdit::moveDocumentStart() {
  setCursorPosition(0);
}

VirtualSourceEdit::~VirtualSourceEdit() = default;

void VirtualSourceEdit::replayHistory(bool undo) {
  const auto position = viewportPosition();
  applyingEdit_ = true;
  if (undo)
    historyController_->undo();
  else
    historyController_->redo();
  applyingEdit_ = false;
  if (session_ && session_->isBatchPending())
    return;
  resetGeometryIndex(false);
  restoreViewportPosition(position);
  ensureCursorVisible();
  emitCursorPosition();
  emit editApplied();
}

void VirtualSourceEdit::updateHistorySelection() {
  if (session_)
    session_->undoStack().updateSourceSelection(anchor_, cursor_);
  else if (!undoStack_.isEmpty()) {
    undoStack_.back().afterAnchor = anchor_;
    undoStack_.back().afterCursor = cursor_;
  }
}
void VirtualSourceEdit::moveDocumentEnd() {
  setCursorPosition(source().size());
}
void VirtualSourceEdit::moveLineStart() {
  setCursorPosition(lineStart(lineForOffset(cursor_)));
}
void VirtualSourceEdit::moveLineEnd() {
  setCursorPosition(lineEnd(lineForOffset(cursor_)));
}

void VirtualSourceEdit::moveLineVertical(int delta) {
  const int currentLine = lineForOffset(cursor_);
  if (preferredColumn_ < 0)
    preferredColumn_ = cursorColumn() - 1;
  const int targetLine = qBound(0, currentLine + delta, source().lineCount() - 1);
  setCursorPosition(qMin(lineStart(targetLine) + preferredColumn_, lineEnd(targetLine)));
  preferredColumn_ = qMax(0, preferredColumn_);
}

void VirtualSourceEdit::selectNextOccurrence() {
  QString needle = selectedText();
  if (needle.isEmpty()) {
    const auto [start, end] = wordRangeAt(cursor_);
    needle = source().mid(start, end - start);
  }
  if (needle.isEmpty())
    return;
  qsizetype found = source().indexOf(needle, selectionEnd());
  if (found < 0)
    found = source().indexOf(needle);
  if (found >= 0)
    setSelection(found, found + needle.size());
}

qsizetype VirtualSourceEdit::findText(QStringView text, qsizetype from) const {
  return source().indexOf(text, from);
}

qsizetype VirtualSourceEdit::findTextBackward(QStringView text, qsizetype from) const {
  return source().lastIndexOf(text, from);
}

int VirtualSourceEdit::baseLineHeight() const {
  return qMax(14, static_cast<int>(std::ceil(TextFontMetrics(sourceFont_).lineSpacing() * kLineSpacingScale)));
}

int VirtualSourceEdit::textAreaWidth() const {
  return qMax(40, viewport()->width() - kGutterWidth - 2 * kTextInset);
}

std::shared_ptr<VirtualSourceEdit::LineLayout> VirtualSourceEdit::buildLineLayout(int zeroBasedLine) const {
  const auto cached = layoutCache_.constFind(zeroBasedLine);
  if (cached != layoutCache_.cend()) {
    layoutLru_.removeAll(zeroBasedLine);
    layoutLru_.append(zeroBasedLine);
    return cached.value();
  }

  auto result = std::make_shared<LineLayout>();
  result->line = zeroBasedLine;
  result->sourceStart = lineStart(zeroBasedLine);
  const qsizetype end = lineEnd(zeroBasedLine);
  result->length = qMax<qsizetype>(0, end - result->sourceStart);
  const int rowHeight = baseLineHeight();
  if (result->length > kLongLineThreshold) {
    result->longLine = true;
    const qreal advance = qMax<qreal>(1.0, TextFontMetrics(sourceFont_).horizontalAdvance(QLatin1Char('M')));
    if (wordWrap_) {
      const qsizetype columns = qMax<qsizetype>(1, static_cast<qsizetype>(textAreaWidth() / advance));
      const qint64 rows = qMax<qint64>(1, (result->length + columns - 1) / columns);
      result->height = boundedScrollRange(rows * rowHeight);
      result->width = textAreaWidth();
    } else {
      result->height = rowHeight;
      result->width = qMin<qreal>(std::numeric_limits<int>::max(), result->length * advance);
    }
    layoutCache_.insert(zeroBasedLine, result);
    layoutLru_.append(zeroBasedLine);
    if (layoutLru_.size() > kMaxCachedLayouts)
      layoutCache_.remove(layoutLru_.takeFirst());
    return result;
  }

  result->text = source().mid(result->sourceStart, result->length);
  result->layout = std::make_unique<TextLayout>(result->text, sourceFont_);
  QTextOption option;
  option.setWrapMode(wordWrap_ ? QTextOption::WrapAtWordBoundaryOrAnywhere : QTextOption::NoWrap);
  option.setTabStopDistance(TextFontMetrics(sourceFont_).horizontalAdvance(QLatin1Char(' ')) * 4.0);
  result->layout->setTextOption(option);
  result->layout->setFormats(sourceFormats(result->text, colors_));
  result->layout->beginLayout();
  qreal y = 0.0;
  qreal maxWidth = 0.0;
  while (true) {
    TextLine line = result->layout->createLine();
    if (!line.isValid())
      break;
    line.setLineWidth(wordWrap_ ? textAreaWidth() : 1000000000.0);
    line.setPosition(QPointF(0.0, y));
    y += qMax<qreal>(rowHeight, line.height());
    maxWidth = qMax(maxWidth, line.naturalTextWidth());
  }
  result->layout->endLayout();
  result->height = qMax(rowHeight, static_cast<int>(std::ceil(y)));
  result->width = maxWidth;
  layoutCache_.insert(zeroBasedLine, result);
  layoutLru_.append(zeroBasedLine);
  if (layoutLru_.size() > kMaxCachedLayouts)
    layoutCache_.remove(layoutLru_.takeFirst());
  return result;
}

int VirtualSourceEdit::measuredLineHeight(int zeroBasedLine) const {
  return buildLineLayout(zeroBasedLine)->height;
}

void VirtualSourceEdit::resetGeometryIndex(bool preserveScroll) {
  inputMethodState_.schedule();
  const int oldValue = verticalScrollBar()->value();
  invalidateLayoutCache();
  heights_.reset(source().lineCount(), baseLineHeight());
  updateScrollBars();
  if (preserveScroll)
    verticalScrollBar()->setValue(qMin(oldValue, verticalScrollBar()->maximum()));
  viewport()->update();
}

void VirtualSourceEdit::invalidateLayoutCache() {
  layoutCache_.clear();
  layoutLru_.clear();
}

void VirtualSourceEdit::updateScrollBars() {
  verticalScrollBar()->setSingleStep(baseLineHeight());
  verticalScrollBar()->setPageStep(qMax(baseLineHeight(), viewport()->height()));
  // Let the caret rest inside its typewriter band on the first and last row as well.
  const TypewriterBand band = typewriterBand(typewriterCursorMiddle_, viewport()->height());
  const int above = typewriterMode_ ? band.overscrollAbove() : 0;
  const int below = typewriterMode_ ? band.overscrollBelow(viewport()->height()) : 0;
  verticalScrollBar()->setRange(
      -above, boundedScrollRange(qMax<qint64>(0, heights_.totalHeight() - viewport()->height()) + below));
  if (wordWrap_) {
    horizontalScrollBar()->setRange(0, 0);
  } else {
    horizontalScrollBar()->setPageStep(qMax(1, textAreaWidth()));
  }
}

void VirtualSourceEdit::applyScrollBarStyle() {
  setStyleSheet(scrollBarStyleSheet(colors_.background, colors_.text));
}

void VirtualSourceEdit::paintEvent(QPaintEvent* event) {
  QPainter painter(viewport());
  painter.setRenderHint(QPainter::TextAntialiasing, true);
  painter.fillRect(event->rect(), colors_.background);
  painter.fillRect(QRect(0, event->rect().top(), kGutterWidth, event->rect().height()), colors_.gutterBackground);

  const qint64 scrollY = verticalScrollBar()->value();
  int line = static_cast<int>(heights_.lineAtY(scrollY));
  qreal y = static_cast<qreal>(heights_.yForLine(line) - scrollY);
  const int currentLine = lineForOffset(cursor_);
  const qsizetype selStart = selectionStart();
  const qsizetype selEnd = selectionEnd();
  qreal widest = horizontalScrollBar()->maximum() + textAreaWidth();

  while (line < source().lineCount() && y < viewport()->height()) {
    const std::shared_ptr<LineLayout> lineLayout = buildLineLayout(line);
    heights_.setHeight(line, lineLayout->height);
    widest = qMax(widest, lineLayout->width);
    if (line == currentLine) {
      painter.fillRect(QRectF(kGutterWidth, y, viewport()->width() - kGutterWidth, lineLayout->height),
                       colors_.currentLine);
    }

    painter.save();
    const bool dimmedLine =
        focusMode_ && line != currentLine &&
        !(selStart < lineLayout->sourceStart + lineLayout->length && selEnd > lineLayout->sourceStart);
    const qreal targetOpacity = dimmedLine ? 0.35 : 1.0;
    const qreal lineOpacity = focusLineOpacity_.value(line, targetOpacity);
    if (lineOpacity < 0.999)
      painter.setOpacity(lineOpacity);
    painter.setFont(lineNumberFont_);
    painter.setPen(colors_.lineNumber);
    painter.drawText(QRectF(0, y, kGutterWidth - 10, baseLineHeight()), Qt::AlignRight | Qt::AlignVCenter,
                     QString::number(line + 1));

    const qreal originX = kGutterWidth + kTextInset - horizontalScrollBar()->value();
    if (lineLayout->longLine) {
      const qreal advance = qMax<qreal>(1.0, TextFontMetrics(sourceFont_).horizontalAdvance(QLatin1Char('M')));
      const int rowHeight = baseLineHeight();
      const qsizetype columns = wordWrap_
                                    ? qMax<qsizetype>(1, static_cast<qsizetype>(textAreaWidth() / advance))
                                    : qMax<qsizetype>(1, static_cast<qsizetype>(viewport()->width() / advance) + 4);
      const int firstRow = wordWrap_ ? qMax(0, static_cast<int>(std::floor(-y / rowHeight))) : 0;
      const int lastRow = wordWrap_ ? qMin<int>(static_cast<int>((lineLayout->length + columns - 1) / columns),
                                                static_cast<int>(std::ceil((viewport()->height() - y) / rowHeight)) + 1)
                                    : 1;
      painter.setFont(sourceFont_);
      painter.setPen(colors_.text);
      for (int row = firstRow; row < lastRow; ++row) {
        qsizetype chunkStart = wordWrap_ ? static_cast<qsizetype>(row) * columns
                                         : static_cast<qsizetype>(horizontalScrollBar()->value() / advance);
        const qsizetype chunkLength = qMin(columns, lineLayout->length - chunkStart);
        if (chunkLength <= 0)
          break;
        const QString chunk = source().mid(lineLayout->sourceStart + chunkStart, chunkLength);
        const qreal rowY = y + row * rowHeight;
        const qreal chunkX =
            wordWrap_ ? originX : kGutterWidth + kTextInset - std::fmod(horizontalScrollBar()->value(), advance);
        const qsizetype absoluteStart = lineLayout->sourceStart + chunkStart;
        const qsizetype selectedStart = qMax(selStart, absoluteStart);
        const qsizetype selectedEnd = qMin(selEnd, absoluteStart + chunkLength);
        QRectF selectedRect;
        if (selectedEnd > selectedStart) {
          const qreal sx = chunkX + (selectedStart - absoluteStart) * advance;
          selectedRect = QRectF(sx, rowY, (selectedEnd - selectedStart) * advance, rowHeight);
          painter.fillRect(selectedRect, colors_.selection);
        }
        const QPointF baseline(chunkX, rowY + TextFontMetrics(sourceFont_).ascent() +
                                           (rowHeight - TextFontMetrics(sourceFont_).height()) / 2.0);
        if (selectedRect.isEmpty()) {
          drawDocumentText(painter, baseline, chunk);
        } else {
          // Reuse the same shaped chunk. Splitting at selection boundaries can
          // change ligatures, advances and the correspondence with hit testing.
          // Draw each glyph once so antialiased edges do not retain the old ink.
          QPainterPath unselected;
          unselected.setFillRule(Qt::OddEvenFill);
          unselected.addRect(viewport()->rect());
          unselected.addRect(selectedRect);
          painter.save();
          painter.setClipPath(unselected, Qt::IntersectClip);
          drawDocumentText(painter, baseline, chunk);
          painter.restore();
          painter.save();
          painter.setClipRect(selectedRect, Qt::IntersectClip);
          painter.setPen(colors_.selectionText);
          drawDocumentText(painter, baseline, chunk);
          painter.restore();
        }
      }
    } else {
      QVector<QTextLayout::FormatRange> selections;
      const qsizetype localStart = qMax<qsizetype>(0, selStart - lineLayout->sourceStart);
      const qsizetype localEnd = qMin<qsizetype>(lineLayout->length, selEnd - lineLayout->sourceStart);
      if (localEnd > localStart) {
        QTextCharFormat selected;
        selected.setBackground(colors_.selection);
        selected.setForeground(colors_.selectionText);
        selections.push_back({static_cast<int>(localStart), static_cast<int>(localEnd - localStart), selected});
      }
      painter.setPen(colors_.text);
      lineLayout->layout->draw(&painter, QPointF(originX, y), selections);
    }

    painter.restore();
    y += lineLayout->height;
    ++line;
  }

  if (!wordWrap_) {
    horizontalScrollBar()->setRange(0, boundedScrollRange(widest - textAreaWidth()));
  }
  updateScrollBars();

  // The prompt decorates the empty logical line; it must not bypass the shared
  // caret, composition or drop-indicator painting below.
  if (source().isEmpty() && !placeholder_.isEmpty() && preedit_.isEmpty()) {
    painter.setFont(sourceFont_);
    painter.setPen(colors_.lineNumber);
    const auto caret = cursorRectForOffset(0);
    drawDocumentText(painter, QPointF(caret.left(), caret.top() + TextFontMetrics(sourceFont_).ascent()), placeholder_);
  }

  if (hasFocus() && !preedit_.isEmpty()) {
    // Composition rendering: the preedit replaces the plain caret (never blink-gated — a
    // composition must not flicker out mid-cycle). Following text on the caret row is erased and
    // redrawn after the preedit so nothing overlaps; it clips at the viewport edge (composition
    // is transient and does not extend the horizontal scroll range).
    const QRect cursorRect = cursorRectForOffset(cursor_);
    const qreal rowHeight = qMax<qreal>(cursorRect.height(), TextFontMetrics(sourceFont_).height());
    painter.fillRect(QRectF(qreal(cursorRect.left()), qreal(cursorRect.top()),
                            qMax<qreal>(1.0, qreal(viewport()->width()) - cursorRect.left()), rowHeight),
                     colors_.background);

    const auto preeditLayout = buildPreeditLayout();
    const qreal preeditWidth = qMax<qreal>(1.0, qreal(viewport()->width()) - cursorRect.left() - 4.0);
    const QPointF preeditOrigin(cursorRect.left(), cursorRect.top());
    painter.setPen(colors_.text);
    preeditLayout->draw(&painter, preeditOrigin);
    if (preeditCursor_ >= 0 && preeditCursor_ <= preedit_.length()) {
      preeditLayout->drawCursor(&painter, preeditOrigin, preeditCursor_);
    }

    // The rest of the caret row, shifted right by the preedit's advance.
    const int line = lineForOffset(cursor_);
    const qsizetype lineStartOffset = lineStart(line);
    const QString rest = lineText(line).mid(qBound<qsizetype>(0, cursor_ - lineStartOffset, source().size()));
    if (!rest.isEmpty()) {
      const qreal preeditAdvance = preeditLayout->lineAt(0).naturalTextWidth();
      TextLayout restLayout(rest, sourceFont_);
      restLayout.beginLayout();
      {
        TextLine restLine = restLayout.createLine();
        if (restLine.isValid()) {
          restLine.setLineWidth(qMax<qreal>(1.0, preeditWidth - preeditAdvance));
          restLine.setPosition(QPointF(0, 0));
        }
      }
      restLayout.endLayout();
      restLayout.draw(&painter, QPointF(cursorRect.left() + preeditAdvance, cursorRect.top()));
    }
  } else if (dropPosition_ < 0 && !isReadOnly() && hasFocus()) {
    const qreal opacity = smoothAnimationsEnabled_ ? caretOpacity_ : (cursorVisible_ ? 1.0 : 0.0);
    if (opacity > 0.01) {
      const QRect rawRect = cursorRectForOffset(cursor_);
      QRectF drawRect(rawRect.left(), rawRect.top(), 2.0, qMax(1, rawRect.height()));
      if (smoothAnimationsEnabled_ && hasVisualCaret_ && caretGliding_) {
        drawRect = visualCaretDocRect_.translated(-horizontalScrollBar()->value(), -verticalScrollBar()->value());
      }
      QColor caretColor = colors_.text;
      caretColor.setAlphaF(caretColor.alphaF() * qBound<qreal>(0.0, opacity, 1.0));
      painter.save();
      painter.setRenderHint(QPainter::Antialiasing, true);
      painter.setPen(Qt::NoPen);
      painter.setBrush(caretColor);
      painter.drawRoundedRect(drawRect, 0.9, 0.9);
      painter.restore();
    }
  }
  if (dropPosition_ >= 0)
    painter.fillRect(cursorRectForOffset(dropPosition_), colors_.text);
}

QPoint VirtualSourceEdit::contentPoint(const QPoint& viewportPoint) const {
  return QPoint(viewportPoint.x() + horizontalScrollBar()->value(), viewportPoint.y() + verticalScrollBar()->value());
}

qsizetype VirtualSourceEdit::offsetForPoint(const QPoint& viewportPoint) const {
  const qint64 absoluteY = qint64(viewportPoint.y()) + verticalScrollBar()->value();
  const int line = static_cast<int>(heights_.lineAtY(absoluteY));
  const qint64 lineY = heights_.yForLine(line);
  const std::shared_ptr<LineLayout> layout = buildLineLayout(line);
  const qreal x = viewportPoint.x() - kGutterWidth - kTextInset + horizontalScrollBar()->value();
  const qreal localY = absoluteY - lineY;
  qsizetype local = 0;
  if (layout->longLine) {
    const qreal advance = qMax<qreal>(1.0, TextFontMetrics(sourceFont_).horizontalAdvance(QLatin1Char('M')));
    const qsizetype columns =
        wordWrap_ ? qMax<qsizetype>(1, static_cast<qsizetype>(textAreaWidth() / advance)) : layout->length;
    const qsizetype row = wordWrap_ ? qMax<qsizetype>(0, static_cast<qsizetype>(localY / baseLineHeight())) : 0;
    local = row * columns + qMax<qsizetype>(0, static_cast<qsizetype>(std::round(x / advance)));
  } else if (layout->layout) {
    TextLine textLine = layout->layout->lineAt(0);
    for (int i = 0; i < layout->layout->lineCount(); ++i) {
      const TextLine candidate = layout->layout->lineAt(i);
      if (localY >= candidate.y() && localY < candidate.y() + qMax<qreal>(baseLineHeight(), candidate.height())) {
        textLine = candidate;
        break;
      }
    }
    local = textLine.xToCursor(qMax<qreal>(0.0, x));
  }
  return qMin(layout->sourceStart + qMin(local, layout->length), lineEnd(line));
}

QRect VirtualSourceEdit::cursorRectForOffset(qsizetype offset) const {
  offset = boundedOffset(offset);
  const int line = lineForOffset(offset);
  const qsizetype start = lineStart(line);
  const qsizetype local = offset - start;
  const std::shared_ptr<LineLayout> layout = buildLineLayout(line);
  qreal x = kGutterWidth + kTextInset - horizontalScrollBar()->value();
  qreal y = heights_.yForLine(line);
  int height = baseLineHeight();
  if (layout->longLine) {
    const qreal advance = qMax<qreal>(1.0, TextFontMetrics(sourceFont_).horizontalAdvance(QLatin1Char('M')));
    const qsizetype columns = wordWrap_ ? qMax<qsizetype>(1, static_cast<qsizetype>(textAreaWidth() / advance))
                                        : qMax<qsizetype>(1, layout->length + 1);
    // At the end of a full final row the caret belongs after its last character.
    const qsizetype row = qMin(local, layout->length - 1) / columns;
    const qsizetype column = local - row * columns;
    x += column * advance;
    y += row * baseLineHeight();
  } else if (layout->layout) {
    TextLine textLine = layout->layout->lineForTextPosition(static_cast<int>(local));
    if (!textLine.isValid() && layout->layout->lineCount() > 0)
      textLine = layout->layout->lineAt(layout->layout->lineCount() - 1);
    if (textLine.isValid()) {
      x += textLine.cursorToX(static_cast<int>(local));
      y += textLine.y();
      height = qMax(height, static_cast<int>(std::ceil(textLine.height())));
    }
  }
  // Round document geometry before translating it. Rounding a negative
  // offscreen row and then a positive onscreen row at a half pixel must not
  // produce different caret targets on successive typewriter scrolls.
  return QRect(static_cast<int>(std::round(x)), static_cast<int>(std::round(y) - verticalScrollBar()->value()), 2,
               height);
}

void VirtualSourceEdit::moveCursorTo(qsizetype position, bool keepAnchor) {
  cursor_ = boundedOffset(position);
  if (!keepAnchor)
    anchor_ = cursor_;
  preferredColumn_ = -1;
  resetCursorBlink();
  emitCursorPosition();
  viewport()->update();
}

void VirtualSourceEdit::ensureCursorVisible() {
  const int line = lineForOffset(cursor_);
  if (!wordWrap_) {
    auto* bar = horizontalScrollBar();
    const int maximum = boundedScrollRange(qCeil(buildLineLayout(line)->width) - textAreaWidth());
    bar->setMaximum(qMax(bar->maximum(), maximum));
    if (bar->maximum() > 0 && !bar->isVisibleTo(this)) {
      // Qt normally lays out new scrollbars on the next event loop turn.
      // Use the resulting viewport height for this jump to the bottom row.
      QEvent layoutRequest(QEvent::LayoutRequest);
      QCoreApplication::sendEvent(this, &layoutRequest);
    }
  }
  auto rect = cursorRectForOffset(cursor_);
  if (typewriterMode_ || rect.top() < 0 || rect.bottom() >= viewport()->height()) {
    // A jump can land in a region whose heights are still estimates. Measure the
    // destination and the rows that can appear above it before choosing the scroll offset.
    heights_.setHeight(line, measuredLineHeight(line));
    qint64 before = qint64(rect.top()) + verticalScrollBar()->value() - heights_.yForLine(line);
    for (int previous = line - 1; previous >= 0 && before < viewport()->height(); --previous) {
      const int height = measuredLineHeight(previous);
      heights_.setHeight(previous, height);
      before += height;
    }
    updateScrollBars();
    rect = cursorRectForOffset(cursor_);
  }
  // QRect::center() truncates negative half coordinates toward zero. Use a
  // translation-invariant row centre when the old caret is above the viewport.
  const int centerY = rect.top() + rect.height() / 2;
  int vertical = verticalScrollBar()->value();
  if (typewriterMode_) {
    // rect is in viewport coordinates; the band measures the caret row in the document.
    const auto target =
        typewriterBand(typewriterCursorMiddle_, viewport()->height())
            .scrollTarget(centerY + vertical, vertical, verticalScrollBar()->minimum(), verticalScrollBar()->maximum());
    if (target)
      vertical = *target;
  } else if (rect.top() < 0)
    vertical += rect.top() - baseLineHeight();
  else if (rect.bottom() >= viewport()->height())
    vertical += rect.bottom() - viewport()->height() + baseLineHeight();
  verticalScrollBar()->setValue(vertical);
  if (!wordWrap_) {
    int horizontal = horizontalScrollBar()->value();
    const int left = kGutterWidth + kTextInset;
    if (rect.left() < left)
      horizontal += rect.left() - left - kTextInset;
    else if (rect.right() >= viewport()->width())
      horizontal += rect.right() - viewport()->width() + kTextInset;
    horizontalScrollBar()->setValue(horizontal);
  }
}

void VirtualSourceEdit::centerCursor() {
  smoothScroll_.stop();
  const int line = lineForOffset(cursor_);
  heights_.setHeight(line, measuredLineHeight(line));
  updateScrollBars();
  const auto rect = cursorRectForOffset(cursor_);
  verticalScrollBar()->setValue(verticalScrollBar()->value() + rect.top() + rect.height() / 2 -
                                viewport()->height() / 2);
}

void VirtualSourceEdit::centerCursorAnimated() {
  if (!smoothAnimationsEnabled_) {
    centerCursor();
    return;
  }
  const int line = lineForOffset(cursor_);
  heights_.setHeight(line, measuredLineHeight(line));
  updateScrollBars();
  const auto rect = cursorRectForOffset(cursor_);
  const int target = verticalScrollBar()->value() + rect.top() + rect.height() / 2 - viewport()->height() / 2;
  smoothScroll_.scrollTo(target, {}, 140, 280);
}

void VirtualSourceEdit::setSmoothAnimationsEnabled(bool enabled) {
  if (smoothAnimationsEnabled_ == enabled)
    return;
  smoothAnimationsEnabled_ = enabled;
  smoothScroll_.setEnabled(enabled);
  if (!enabled) {
    resetVisualCaret();
    focusLineOpacity_.clear();
    if (focusOpacityTimer_)
      focusOpacityTimer_->stop();
    caretOpacity_ = cursorVisible_ ? 1.0 : 0.0;
  }
  resetCursorBlink();
  viewport()->update();
}

void VirtualSourceEdit::setFocusMode(bool enabled) {
  if (focusMode_ == enabled)
    return;
  focusMode_ = enabled;
  syncFocusOpacityTransitions();
  if (!smoothAnimationsEnabled_)
    viewport()->update();
}

void VirtualSourceEdit::resetVisualCaret() {
  visualCaretDocRect_ = {};
  hasVisualCaret_ = false;
  caretGliding_ = false;
}

void VirtualSourceEdit::updateVisualCaretTarget() {
  if (isReadOnly() || !hasFocus()) {
    resetVisualCaret();
    return;
  }
  const QRect raw = cursorRectForOffset(cursor_);
  const QRectF target(raw.left() + horizontalScrollBar()->value(), raw.top() + verticalScrollBar()->value(), 2.0,
                      qMax(1, raw.height()));
  if (!smoothAnimationsEnabled_ || !hasVisualCaret_ || !preedit_.isEmpty() || !isVisible()) {
    visualCaretDocRect_ = target;
    hasVisualCaret_ = true;
    caretGliding_ = false;
    return;
  }
  const qreal dx = target.left() - visualCaretDocRect_.left();
  const qreal dy = target.top() - visualCaretDocRect_.top();
  const qreal dist = std::hypot(dx, dy);
  if (dist < 0.5 || dist > 260.0 || std::abs(dy) > qMax<qreal>(120.0, viewport()->height() * 0.45)) {
    visualCaretDocRect_ = target;
    caretGliding_ = false;
    return;
  }
  caretGliding_ = true;
  caretFrameClock_.start();
  if (cursorTimer_) {
    cursorTimer_->setTimerType(Qt::PreciseTimer);
    cursorTimer_->setInterval(screenAnimationIntervalMs(this));
    if (!cursorTimer_->isActive())
      cursorTimer_->start();
  }
}

void VirtualSourceEdit::onCaretTimerTick() {
  if (!smoothAnimationsEnabled_) {
    cursorVisible_ = !cursorVisible_;
    caretOpacity_ = cursorVisible_ ? 1.0 : 0.0;
    viewport()->update(cursorRectForOffset(cursor_).adjusted(-2, -2, 2, 2));
    return;
  }

  const qreal dtMs = qBound<qreal>(1.0, static_cast<qreal>(caretFrameClock_.restart()), 50.0);
  bool needsRepaint = false;
  QRect dirty;

  if (caretGliding_) {
    const QRect raw = cursorRectForOffset(cursor_);
    const QRectF target(raw.left() + horizontalScrollBar()->value(), raw.top() + verticalScrollBar()->value(), 2.0,
                        qMax(1, raw.height()));
    dirty = dirty.united(visualCaretDocRect_.translated(-horizontalScrollBar()->value(), -verticalScrollBar()->value())
                             .adjusted(-3, -3, 3, 3)
                             .toAlignedRect());
    constexpr qreal kGlideTauMs = 22.0;
    const qreal alpha = 1.0 - std::exp(-dtMs / kGlideTauMs);
    const qreal nextX = visualCaretDocRect_.left() + (target.left() - visualCaretDocRect_.left()) * alpha;
    const qreal nextY = visualCaretDocRect_.top() + (target.top() - visualCaretDocRect_.top()) * alpha;
    const qreal nextH = visualCaretDocRect_.height() + (target.height() - visualCaretDocRect_.height()) * alpha;
    if (std::abs(target.left() - nextX) < 0.35 && std::abs(target.top() - nextY) < 0.35) {
      visualCaretDocRect_ = target;
      caretGliding_ = false;
    } else {
      visualCaretDocRect_ = QRectF(nextX, nextY, 2.0, nextH);
    }
    dirty = dirty.united(visualCaretDocRect_.translated(-horizontalScrollBar()->value(), -verticalScrollBar()->value())
                             .adjusted(-3, -3, 3, 3)
                             .toAlignedRect());
    needsRepaint = true;
  }

  const int flashMs = QApplication::cursorFlashTime();
  qreal nextOpacity = 1.0;
  if (flashMs <= 0 || !hasFocus() || !preedit_.isEmpty() || isReadOnly()) {
    nextOpacity = 1.0;
    if (!caretGliding_ && cursorTimer_)
      cursorTimer_->stop();
  } else {
    const qreal periodMs = static_cast<qreal>(qMax(400, flashMs));
    const qreal holdMs = qMin<qreal>(360.0, periodMs * 0.34);
    const qreal elapsed = static_cast<qreal>(caretResetClock_.elapsed());
    if (elapsed <= holdMs) {
      nextOpacity = 1.0;
    } else {
      const qreal cycle = std::fmod(elapsed - holdMs, periodMs) / periodMs;
      constexpr qreal kTwoPi = 6.28318530717958647692;
      const qreal wave = 0.5 * (1.0 + std::cos(cycle * kTwoPi));
      nextOpacity = wave < 0.04 ? 0.0 : std::pow(wave, 1.15);
    }
  }

  if (std::abs(nextOpacity - caretOpacity_) > 0.008) {
    caretOpacity_ = nextOpacity;
    cursorVisible_ = caretOpacity_ > 0.01;
    needsRepaint = true;
  }

  if (needsRepaint) {
    dirty = dirty.united(cursorRectForOffset(cursor_).adjusted(-3, -3, 3, 3));
    viewport()->update(dirty);
  }
}

void VirtualSourceEdit::syncFocusOpacityTransitions() {
  constexpr qreal kDimmedOpacity = 0.35;
  const int currentLine = lineForOffset(cursor_);
  if (currentLine == lastFocusLine_ && focusMode_ == lastFocusMode_)
    return;
  const int prevLine = lastFocusLine_;
  const bool prevEnabled = lastFocusMode_;
  lastFocusLine_ = currentLine;
  lastFocusMode_ = focusMode_;

  if (!smoothAnimationsEnabled_ || !isVisible()) {
    focusLineOpacity_.clear();
    if (focusOpacityTimer_)
      focusOpacityTimer_->stop();
    viewport()->update();
    return;
  }

  const qint64 scrollY = verticalScrollBar()->value();
  const int firstLine = qMax(0, static_cast<int>(heights_.lineAtY(scrollY)) - 2);
  const int lastLine =
      qMin(source().lineCount() - 1, static_cast<int>(heights_.lineAtY(scrollY + viewport()->height())) + 2);
  for (int l = firstLine; l <= lastLine; ++l) {
    const qreal prevOpacity = focusLineOpacity_.contains(l) ? focusLineOpacity_.value(l)
                                                            : ((prevEnabled && l != prevLine) ? kDimmedOpacity : 1.0);
    const qreal targetOpacity = (focusMode_ && l != currentLine) ? kDimmedOpacity : 1.0;
    if (std::abs(prevOpacity - targetOpacity) > 0.005)
      focusLineOpacity_.insert(l, prevOpacity);
    else
      focusLineOpacity_.remove(l);
  }

  if (!focusLineOpacity_.isEmpty() && focusOpacityTimer_) {
    focusOpacityClock_.start();
    focusOpacityTimer_->setInterval(screenAnimationIntervalMs(this));
    if (!focusOpacityTimer_->isActive())
      focusOpacityTimer_->start();
  } else if (focusOpacityTimer_) {
    focusOpacityTimer_->stop();
  }
  viewport()->update();
}

void VirtualSourceEdit::onFocusOpacityTick() {
  constexpr qreal kDimmedOpacity = 0.35;
  if (!isVisible() || focusLineOpacity_.isEmpty()) {
    focusLineOpacity_.clear();
    if (focusOpacityTimer_)
      focusOpacityTimer_->stop();
    return;
  }
  const qreal dtMs = qBound<qreal>(1.0, static_cast<qreal>(focusOpacityClock_.restart()), 50.0);
  constexpr qreal kFocusTauMs = 55.0;
  const qreal alpha = 1.0 - std::exp(-dtMs / kFocusTauMs);
  const int currentLine = lineForOffset(cursor_);
  for (auto it = focusLineOpacity_.begin(); it != focusLineOpacity_.end();) {
    const qreal target = (focusMode_ && it.key() != currentLine) ? kDimmedOpacity : 1.0;
    const qreal next = it.value() + (target - it.value()) * alpha;
    if (std::abs(target - next) < 0.006)
      it = focusLineOpacity_.erase(it);
    else {
      it.value() = next;
      ++it;
    }
  }
  viewport()->update();
  if (focusLineOpacity_.isEmpty() && focusOpacityTimer_)
    focusOpacityTimer_->stop();
}

void VirtualSourceEdit::setTypewriterMode(bool enabled, bool cursorMiddle) {
  if (typewriterMode_ == enabled && typewriterCursorMiddle_ == cursorMiddle)
    return;
  typewriterMode_ = enabled;
  typewriterCursorMiddle_ = cursorMiddle;
  updateScrollBars();
  if (enabled)
    ensureCursorVisible();
}

int VirtualSourceEdit::cursorLine() const {
  return lineForOffset(cursor_) + 1;
}
int VirtualSourceEdit::cursorColumn() const {
  return static_cast<int>(cursor_ - lineStart(lineForOffset(cursor_)) + 1);
}

void VirtualSourceEdit::setWordWrapEnabled(bool enabled) {
  if (wordWrap_ == enabled)
    return;
  wordWrap_ = enabled;
  setHorizontalScrollBarPolicy(enabled ? Qt::ScrollBarAlwaysOff : Qt::ScrollBarAsNeeded);
  horizontalScrollBar()->setValue(0);
  resetGeometryIndex(true);
  ensureCursorVisible();
}

bool VirtualSourceEdit::wordWrapEnabled() const {
  return wordWrap_;
}

void VirtualSourceEdit::setSourceFont(QFont font) {
  sourceFont_ = std::move(font);
  sourceFont_.setStyleHint(QFont::Monospace);
  sourceFont_.setFixedPitch(true);
  font_rendering::configureForScreen(sourceFont_);
  lineNumberFont_ = sourceFont_;
  lineNumberFont_.setPointSizeF(qMax(8.0, sourceFont_.pointSizeF() * 10.0 / 13.0));
  resetGeometryIndex(true);
}

void VirtualSourceEdit::setColors(SourceEditorColors colors) {
  colors_ = std::move(colors);
  applyScrollBarStyle();
  invalidateLayoutCache();
  viewport()->update();
}

void VirtualSourceEdit::setPlaceholderText(QString text) {
  placeholder_ = std::move(text);
  viewport()->update();
}

void VirtualSourceEdit::setDocumentPath(QString path) {
  documentPath_ = std::move(path);
}

void VirtualSourceEdit::setReadOnly(bool readOnly) {
  if (readOnly_ == readOnly)
    return;
  readOnly_ = readOnly;
  updateReadOnlyState();
}

bool VirtualSourceEdit::isReadOnly() const {
  return readOnly_ || (session_ && !session_->isEditingAllowed());
}

void VirtualSourceEdit::updateReadOnlyState() {
  if (isReadOnly()) {
    clearDropPosition();
    preedit_.clear();
    preeditFormats_.clear();
    preeditCursor_ = -1;
  }
  setAttribute(Qt::WA_InputMethodEnabled, !isReadOnly());
  resetCursorBlink();
  viewport()->update();
}

ViewportPosition VirtualSourceEdit::viewportPosition() const {
  ViewportPosition position;
  position.atStart = verticalScrollBar()->value() == 0;
  position.horizontal = horizontalScrollBar()->value();
  position.sourceOffset = offsetForPoint(QPoint(kGutterWidth + kTextInset - position.horizontal, 0));
  position.screenOffset = cursorRectForOffset(position.sourceOffset).top();
  position.textAnchor = true;
  return position;
}

void VirtualSourceEdit::restoreViewportPosition(const ViewportPosition& position) {
  if (position.sourceOffset < 0)
    return;
  smoothScroll_.stop();
  const auto offset = boundedOffset(position.sourceOffset);
  const int line = lineForOffset(offset);
  const auto measured = buildLineLayout(line);
  heights_.setHeight(line, measured->height);
  if (!wordWrap_)
    horizontalScrollBar()->setRange(0, qMax(0, qCeil(measured->width) - textAreaWidth()));
  updateScrollBars();
  const auto rect = cursorRectForOffset(offset);
  verticalScrollBar()->setValue(
      position.atStart ? 0 : qRound(verticalScrollBar()->value() + rect.top() - position.screenOffset));
  horizontalScrollBar()->setValue(position.horizontal);
  viewport()->update();
}

void VirtualSourceEdit::resizeEvent(QResizeEvent* event) {
  const auto position = viewportPosition();
  if (event->size().width() != event->oldSize().width()) {
    {
      // Estimated heights may briefly clamp the scrollbar. Do not publish
      // that intermediate position to a linked preview during rewrapping.
      const QSignalBlocker block(verticalScrollBar());
      QAbstractScrollArea::resizeEvent(event);
      resetGeometryIndex(false);
    }
    restoreViewportPosition(position);
  } else {
    QAbstractScrollArea::resizeEvent(event);
    // Showing or hiding window chrome changes height without rewrapping text.
    // Keep the reader's scroll position even when the caret is off screen.
    updateScrollBars();
    viewport()->update();
  }
}

bool VirtualSourceEdit::event(QEvent* event) {
  if (event->type() == QEvent::Hide) {
    smoothScroll_.stop();
    focusLineOpacity_.clear();
    if (focusOpacityTimer_)
      focusOpacityTimer_->stop();
  }
  if (event->type() == QEvent::Hide || event->type() == QEvent::WindowDeactivate)
    resetSelectionDrag();
  if (event->type() == QEvent::KeyPress || event->type() == QEvent::ShortcutOverride) {
    auto* key = static_cast<QKeyEvent*>(event);
    if (key->key() == Qt::Key_Tab && key->modifiers() == Qt::NoModifier) {
      // QWidget consumes Tab for focus traversal before keyPressEvent. Source
      // editing owns plain Tab; modified Tab shortcuts still reach the window.
      event->accept();
      if (event->type() == QEvent::KeyPress)
        keyPressEvent(key);
      return true;
    }
  }
  return QAbstractScrollArea::event(event);
}

void VirtualSourceEdit::keyPressEvent(QKeyEvent* event) {
  const bool shift = event->modifiers().testFlag(Qt::ShiftModifier);
  const bool control = event->modifiers().testFlag(Qt::ControlModifier);
  const bool command = event->modifiers().testFlag(Qt::MetaModifier);
  const bool wordNavigation = control || command;
  const auto& shortcuts = ShortcutSettings::instance();
  if (shortcuts.matches(*event, QStringLiteral("edit.copy"), QKeySequence::Copy)) {
    if (hasSelection())
      QApplication::clipboard()->setText(selectedText());
  } else if (shortcuts.matches(*event, QStringLiteral("edit.cut"), QKeySequence::Cut)) {
    if (!isReadOnly() && hasSelection()) {
      QApplication::clipboard()->setText(selectedText());
      applyEdit(selectionStart(), selectionEnd(), {}, true);
    }
  } else if (shortcuts.matches(*event, QStringLiteral("edit.paste"), QKeySequence::Paste)) {
    paste();
  } else if (shortcuts.matches(*event, QStringLiteral("edit.undo"), QKeySequence::Undo)) {
    undo();
  } else if (shortcuts.matches(*event, QStringLiteral("edit.redo"), QKeySequence::Redo)) {
    redo();
  } else if (shortcuts.matches(*event, QStringLiteral("edit.select_all"), QKeySequence::SelectAll)) {
    selectAll();
  } else if (shortcuts.matches(*event, QStringLiteral("edit.jump_doc_start"), QKeySequence::MoveToStartOfDocument)) {
    moveDocumentStart();
  } else if (shortcuts.matches(*event, QStringLiteral("edit.jump_doc_end"), QKeySequence::MoveToEndOfDocument)) {
    moveDocumentEnd();
  } else if (event->matches(QKeySequence::SelectStartOfDocument)) {
    setCursorPosition(0, true);
  } else if (event->matches(QKeySequence::SelectEndOfDocument)) {
    setCursorPosition(source().size(), true);
  } else if (event->matches(QKeySequence::MoveToStartOfDocument) || event->matches(QKeySequence::MoveToEndOfDocument)) {
    event->accept();
    return;
  } else {
    if (isReadOnly() && !editor_keys::isCursorNavigationKey(event->key())) {
      event->accept();
      return; // Rejected input must not scroll back to an off-screen caret.
    }
    switch (event->key()) {
    case Qt::Key_Left: {
      qsizetype next = cursor_;
      if (!shift && hasSelection())
        next = selectionStart();
      else
        next = wordNavigation ? previousWordOffset(next) : previousCharacterOffset(next);
      moveCursorTo(next, shift);
      break;
    }
    case Qt::Key_Right: {
      qsizetype next = cursor_;
      if (!shift && hasSelection())
        next = selectionEnd();
      else
        next = wordNavigation ? nextWordOffset(next) : nextCharacterOffset(next);
      moveCursorTo(next, shift);
      break;
    }
    case Qt::Key_Up:
    case Qt::Key_Down: {
      const int direction = event->key() == Qt::Key_Up ? -1 : 1;
      const int column = preferredColumn_ >= 0 ? preferredColumn_ : cursorColumn() - 1;
      const int targetLine = qBound(0, lineForOffset(cursor_) + direction, source().lineCount() - 1);
      moveCursorTo(qMin(lineStart(targetLine) + column, lineEnd(targetLine)), shift);
      preferredColumn_ = column;
      break;
    }
    case Qt::Key_Home:
      moveCursorTo(control ? 0 : lineStart(lineForOffset(cursor_)), shift);
      break;
    case Qt::Key_End:
      moveCursorTo(control ? source().size() : lineEnd(lineForOffset(cursor_)), shift);
      break;
    case Qt::Key_PageUp:
    case Qt::Key_PageDown: {
      const int lines = qMax(1, viewport()->height() / baseLineHeight());
      const int direction = event->key() == Qt::Key_PageUp ? -lines : lines;
      const int targetLine = qBound(0, lineForOffset(cursor_) + direction, source().lineCount() - 1);
      moveCursorTo(qMin(lineStart(targetLine) + cursorColumn() - 1, lineEnd(targetLine)), shift);
      break;
    }
    case Qt::Key_Backspace:
      if (wordNavigation && !hasSelection()) {
        applyEdit(previousWordOffset(cursor_), cursor_, {}, true);
      } else {
        deleteBackward();
      }
      break;
    case Qt::Key_Delete:
      if (wordNavigation && !hasSelection()) {
        applyEdit(cursor_, nextWordOffset(cursor_), {}, true);
      } else {
        deleteForward();
      }
      break;
    case Qt::Key_Return:
    case Qt::Key_Enter:
      insertText(QStringLiteral("\n"));
      break;
    case Qt::Key_Tab:
      insertText(QStringLiteral("\t"));
      break;
    default:
      if (!control && !command && !event->modifiers().testFlag(Qt::AltModifier) && !event->text().isEmpty()) {
        insertText(event->text(), true);
      } else {
        QAbstractScrollArea::keyPressEvent(event);
        return;
      }
    }
    ensureCursorVisible();
  }
  event->accept();
}

void VirtualSourceEdit::wheelEvent(QWheelEvent* event) {
  if (smoothScroll_.handleWheel(event)) {
    event->accept();
    return;
  }
  smoothScroll_.stop();
  QAbstractScrollArea::wheelEvent(event);
}

void VirtualSourceEdit::mousePressEvent(QMouseEvent* event) {
  smoothScroll_.stop();
  if (event->button() != Qt::LeftButton)
    return;
  resetSelectionDrag();
  setFocus(Qt::MouseFocusReason);
  QApplication::inputMethod()->commit();
  selectionPressPoint_ = event->position().toPoint();
  const bool extend = event->modifiers().testFlag(Qt::ShiftModifier);
  selectionDragPending_ = !extend && pointInSelection(selectionPressPoint_);
  draggingSelection_ = !selectionDragPending_;
  if (!selectionDragPending_)
    moveCursorTo(offsetForPoint(selectionPressPoint_), extend);
  event->accept();
}

void VirtualSourceEdit::invalidateTextDrags() {
  ++textGeneration_;
  resetSelectionDrag();
  clearDropPosition();
}

void VirtualSourceEdit::resetSelectionDrag() {
  selectionScroll_.stop();
  draggingSelection_ = false;
  selectionDragPending_ = false;
}

void VirtualSourceEdit::updateDragSelection(QPointF point) {
  // Test one pixel past the viewport so a drag can reach both document
  // boundaries even without typewriter overscroll. Hit-test inside the view.
  const qint64 y = qint64(verticalScrollBar()->value()) + qBound(-1, point.toPoint().y(), viewport()->height());
  qsizetype offset;
  if (y < 0)
    offset = 0;
  else if (y >= heights_.totalHeight())
    offset = source().size();
  else {
    auto visible = selectionScroll_.clamped(point).toPoint();
    visible.setX(qMax(visible.x(), kGutterWidth + kTextInset));
    offset = offsetForPoint(visible);
  }
  if (offset != cursor_)
    moveCursorTo(offset, true);
}

void VirtualSourceEdit::mouseMoveEvent(QMouseEvent* event) {
  const auto point = event->position().toPoint();
  viewport()->setCursor(point.x() < kGutterWidth || pointInSelection(point) ? Qt::ArrowCursor : Qt::IBeamCursor);
  if (!event->buttons().testFlag(Qt::LeftButton)) {
    resetSelectionDrag();
    return;
  }
  if (selectionDragPending_) {
    if ((point - selectionPressPoint_).manhattanLength() >= QApplication::startDragDistance())
      startSelectionDrag();
    event->accept();
    return;
  }
  if (!draggingSelection_)
    return;
  selectionScroll_.track(event->position(), wordWrap_ ? -1 : kGutterWidth + kTextInset);
  updateDragSelection(event->position());
  event->accept();
}

void VirtualSourceEdit::mouseReleaseEvent(QMouseEvent* event) {
  if (event->button() == Qt::LeftButton) {
    if (selectionDragPending_)
      moveCursorTo(offsetForPoint(event->position().toPoint()), false);
    else if (draggingSelection_ && (hasSelection() || event->position().toPoint() != selectionPressPoint_))
      updateDragSelection(event->position());
    resetSelectionDrag();
  }
}

void VirtualSourceEdit::mouseDoubleClickEvent(QMouseEvent* event) {
  resetSelectionDrag();
  moveCursorTo(offsetForPoint(event->position().toPoint()), false);
  selectWord();
}

void VirtualSourceEdit::focusInEvent(QFocusEvent* event) {
  QAbstractScrollArea::focusInEvent(event);
  resetCursorBlink();
}

void VirtualSourceEdit::focusOutEvent(QFocusEvent* event) {
  resetSelectionDrag();
  cursorTimer_->stop();
  cursorVisible_ = false;
  caretOpacity_ = 0.0;
  resetVisualCaret();
  if (!preedit_.isEmpty()) {
    // Reset the composition on focus loss instead of waiting for the platform's reset — a stale
    // preedit painted at a caret that has since moved is worse than dropping it here.
    preedit_.clear();
  }
  viewport()->update();
  QAbstractScrollArea::focusOutEvent(event);
}

void VirtualSourceEdit::resetCursorBlink() {
  inputMethodState_.schedule();
  caretResetClock_.start();
  caretFrameClock_.start();
  cursorVisible_ = !isReadOnly();
  caretOpacity_ = cursorVisible_ ? 1.0 : 0.0;
  updateVisualCaretTarget();
  syncFocusOpacityTransitions();
  const int flashMs = QApplication::cursorFlashTime();
  if (smoothAnimationsEnabled_) {
    cursorTimer_->setTimerType(Qt::PreciseTimer);
    cursorTimer_->setInterval(screenAnimationIntervalMs(this));
    if (!isReadOnly() && hasFocus() && preedit_.isEmpty() && (flashMs > 0 || caretGliding_)) {
      if (!cursorTimer_->isActive())
        cursorTimer_->start();
    } else {
      cursorTimer_->stop();
    }
  } else {
    cursorTimer_->setTimerType(Qt::CoarseTimer);
    cursorTimer_->setInterval(qMax(0, flashMs / 2));
    if (!isReadOnly() && hasFocus() && flashMs > 0)
      cursorTimer_->start();
    else
      cursorTimer_->stop();
  }
  viewport()->update();
}

void VirtualSourceEdit::inputMethodEvent(QInputMethodEvent* event) {
  if (isReadOnly()) {
    event->ignore();
    return;
  }
  if (event->replacementLength() || (event->replacementStart() && !event->commitString().isEmpty())) {
    const auto line = lineForOffset(cursor_);
    const auto base = lineStart(line);
    auto edit =
        InputMethodReplacement::resolve(lineText(line), selectionStart() - base, selectionEnd() - base,
                                        event->replacementStart(), event->replacementLength(), event->commitString());
    if (edit) {
      const auto caret = edit->prepare(session_, base);
      applyEdit(base + edit->start, base + edit->end, edit->text, true, caret);
    }
  } else if (!event->commitString().isEmpty()) {
    insertText(event->commitString(), true);
  }
  preedit_ = event->preeditString();
  preeditFormats_.clear();
  preeditCursor_ = -1;
  if (!preedit_.isEmpty()) {
    // Default whole-string underline (composed text must be visible even without attributes),
    // overridden by the IME's TextFormat/Cursor attributes — same policy as the rendered mode.
    QTextCharFormat underline;
    underline.setFontUnderline(true);
    preeditFormats_.append({0, static_cast<int>(preedit_.length()), underline});
    for (const QInputMethodEvent::Attribute& attr : event->attributes()) {
      if (attr.type == QInputMethodEvent::TextFormat && attr.length > 0) {
        preeditFormats_.append({attr.start, attr.length, attr.value.value<QTextFormat>().toCharFormat()});
      } else if (attr.type == QInputMethodEvent::Cursor) {
        preeditCursor_ = attr.start;
      }
    }
  }
  viewport()->update();
  event->accept();
}

std::unique_ptr<TextLayout> VirtualSourceEdit::buildPreeditLayout() const {
  auto layout = std::make_unique<TextLayout>(preedit_, sourceFont_);
  layout->setFormats(preeditFormats_);
  layout->beginLayout();
  auto line = layout->createLine();
  if (line.isValid()) {
    line.setLineWidth(qMax<qreal>(1.0, viewport()->width() - cursorRectForOffset(cursor_).left() - 4.0));
    line.setPosition({0, 0});
  }
  layout->endLayout();
  return layout;
}

QRectF VirtualSourceEdit::inputMethodCursorRect() const {
  const auto insertion = cursorRectForOffset(cursor_);
  if (!preedit_.isEmpty() && preeditCursor_ >= 0) {
    auto cursor = buildPreeditLayout()->cursorRect(preeditCursor_);
    cursor.translate(insertion.topLeft());
    return cursor;
  }
  return insertion;
}

QVariant VirtualSourceEdit::inputMethodQuery(Qt::InputMethodQuery query) const {
  switch (query) {
  case Qt::ImFont:
    return sourceFont_;
  case Qt::ImEnabled:
    return !isReadOnly();
  case Qt::ImCursorRectangle:
    return inputMethodCursorRect().translated(viewport()->pos());
  case Qt::ImInputItemClipRectangle:
    return QRectF(viewport()->geometry());
  case Qt::ImCursorPosition:
    return static_cast<int>(cursor_ - lineStart(lineForOffset(cursor_)));
  case Qt::ImAnchorPosition: {
    const int line = lineForOffset(cursor_);
    return static_cast<int>(qBound(lineStart(line), anchor_, lineEnd(line)) - lineStart(line));
  }
  case Qt::ImAbsolutePosition:
    return static_cast<int>(cursor_);
  case Qt::ImCurrentSelection:
    return selectedText();
  case Qt::ImSurroundingText:
    return lineText(lineForOffset(cursor_));
  default:
    return QAbstractScrollArea::inputMethodQuery(query);
  }
}

void VirtualSourceEdit::contextMenuEvent(QContextMenuEvent* event) {
  const qsizetype clicked = offsetForPoint(event->pos());
  if (!hasSelection() || clicked < selectionStart() || clicked > selectionEnd()) {
    moveCursorTo(clicked, false);
  }

  QMenu menu(this);
  SpellChecker& checker = SpellChecker::instance();
  const auto [wordStart, wordEnd] = wordRangeAt(clicked);
  const QString word = source().mid(wordStart, wordEnd - wordStart);
  if (checker.isEnabled() && !word.isEmpty() && !checker.isCorrect(word)) {
    const QStringList suggestions = checker.suggestions(word);
    if (suggestions.isEmpty()) {
      QAction* none = menu.addAction(QCoreApplication::translate("muffin::EditorView", "(no spelling suggestions)"));
      none->setEnabled(false);
    } else {
      for (int i = 0; i < qMin(8, suggestions.size()); ++i) {
        const QString suggestion = suggestions.at(i);
        QAction* replacement = menu.addAction(suggestion, this, [this, wordStart, wordEnd, suggestion] {
          applyEdit(wordStart, wordEnd, suggestion, true);
        });
        replacement->setEnabled(!isReadOnly());
      }
    }
    menu.addAction(QCoreApplication::translate("muffin::EditorView", "Ignore \"%1\"").arg(word), this, [this, word] {
      SpellChecker::instance().ignoreWord(word);
      invalidateLayoutCache();
      viewport()->update();
    });
    menu.addSeparator();
  }

  QAction* undoAction =
      menu.addAction(QCoreApplication::translate("muffin::VirtualSourceEdit", "Undo"), this, &VirtualSourceEdit::undo);
  QAction* redoAction =
      menu.addAction(QCoreApplication::translate("muffin::VirtualSourceEdit", "Redo"), this, &VirtualSourceEdit::redo);
  undoAction->setEnabled(canUndo());
  redoAction->setEnabled(canRedo());
  menu.addSeparator();
  QAction* cutAction = menu.addAction(QCoreApplication::translate("muffin::VirtualSourceEdit", "Cut"), this, [this] {
    if (hasSelection()) {
      QApplication::clipboard()->setText(selectedText());
      applyEdit(selectionStart(), selectionEnd(), {}, true);
    }
  });
  QAction* copyAction = menu.addAction(QCoreApplication::translate("muffin::VirtualSourceEdit", "Copy"), this, [this] {
    if (hasSelection())
      QApplication::clipboard()->setText(selectedText());
  });
  QAction* pasteAction = menu.addAction(QCoreApplication::translate("muffin::VirtualSourceEdit", "Paste"), this,
                                        &VirtualSourceEdit::paste);
  cutAction->setEnabled(hasSelection());
  copyAction->setEnabled(hasSelection());
  if (isReadOnly()) {
    undoAction->setEnabled(false);
    redoAction->setEnabled(false);
    cutAction->setEnabled(false);
    pasteAction->setEnabled(false);
  }
  menu.addSeparator();
  menu.addAction(QCoreApplication::translate("muffin::VirtualSourceEdit", "Select All"), this,
                 &VirtualSourceEdit::selectAll);
  menu.exec(event->globalPos());
}

bool VirtualSourceEdit::pointInSelection(const QPoint& point) const {
  if (!hasSelection() || point.x() < kGutterWidth || !viewport()->rect().contains(point))
    return false;
  const auto offset = offsetForPoint(point);
  const auto caret = cursorRectForOffset(offset);
  const auto endCaret = cursorRectForOffset(lineEnd(lineForOffset(offset)));
  return offset >= selectionStart() && offset < selectionEnd() && point.y() >= caret.top() &&
         point.y() <= caret.bottom() && (caret.top() != endCaret.top() || point.x() <= endCaret.left());
}

bool VirtualSourceEdit::selectionDragIsCurrent() const {
  return selectionDragActive_ && textGeneration_ == selectionDragGeneration_ &&
         (!session_ || session_->document().revision() == selectionDragRevision_) && anchor_ == selectionDragAnchor_ &&
         cursor_ == selectionDragCursor_;
}

void VirtualSourceEdit::startSelectionDrag() {
  resetSelectionDrag();
  if (!hasSelection())
    return;
  auto* drag = new QDrag(this);
  auto* mime = new QMimeData;
  mime->setText(selectedText());
  drag->setMimeData(mime);
  selectionDragActive_ = true;
  selectionDragGeneration_ = textGeneration_;
  selectionDragRevision_ = session_ ? session_->document().revision() : 0;
  selectionDragAnchor_ = anchor_;
  selectionDragCursor_ = cursor_;
  selectionDropHandled_ = false;
  const auto actions = isReadOnly() ? Qt::DropActions(Qt::CopyAction) : Qt::CopyAction | Qt::MoveAction;
  const QPointer<VirtualSourceEdit> self(this);
  const auto result = drag->exec(actions, isReadOnly() ? Qt::CopyAction : Qt::MoveAction);
  if (!self)
    return;
  // An internal move is committed atomically by dropSelection. Only an accepted
  // move into another editor/application deletes here, and never from a stale
  // buffer after an external reload, intervening edit or selection change.
  if (result == Qt::MoveAction && !selectionDropHandled_ && selectionDragIsCurrent() && !isReadOnly())
    applyEdit(selectionStart(), selectionEnd(), {}, true);
  selectionDragActive_ = false;
  clearDropPosition();
}

bool VirtualSourceEdit::canDrop(const QMimeData* mime, const QObject* dragSource) const {
  if (isReadOnly())
    return false;
  // Native backends may wrap MIME data in a platform proxy. The drag source,
  // rather than MIME object identity, identifies a move within this editor.
  if (dragSource == this)
    return selectionDragIsCurrent();
  if (mime->hasFormat(kMuffinFileTreeDragMime)) {
    if (mime->urls().isEmpty())
      return false;
    const auto url = mime->urls().constFirst();
    return url.isLocalFile() && !QFileInfo(url.toLocalFile()).isDir();
  }
  return mime->hasText() && !mime->text().isEmpty();
}

void VirtualSourceEdit::updateDropPosition(const QPoint& point) {
  dropPoint_ = point;
  dropPosition_ =
      offsetForPoint(QPoint(qMax(kGutterWidth, point.x()), qBound(0, point.y(), qMax(0, viewport()->height() - 1))));
  const bool nearEdge =
      point.y() < 20 || point.y() > viewport()->height() - 20 ||
      (!wordWrap_ && (point.x() < kGutterWidth + kTextInset + 20 || point.x() > viewport()->width() - 20));
  if (nearEdge) {
    if (!dragScrollTimer_->isActive())
      dragScrollTimer_->start();
  } else
    dragScrollTimer_->stop();
  viewport()->update();
}

void VirtualSourceEdit::clearDropPosition() {
  dragScrollTimer_->stop();
  if (std::exchange(dropPosition_, -1) >= 0)
    viewport()->update();
}

bool VirtualSourceEdit::dropSelection(qsizetype position, bool copy) {
  const auto start = selectionStart(), end = selectionEnd();
  // Dropping onto the selected range (including its boundaries) is a no-op.
  if (position >= start && position <= end)
    return true;
  const QString selected = selectedText();
  if (copy) {
    if (!applyEdit(position, position, selected, true))
      return false;
    setSelection(position, position + selected.size());
    updateHistorySelection();
    return true;
  }
  const auto targetStart = position > end ? position - selected.size() : position;
  auto batch = std::make_shared<BatchTextCommand>();
  batch->before = source();
  batch->after = source();
  batch->after.replace(start, end, {});
  batch->after.replace(targetStart, targetStart, selected);
  batch->beforeAnchor = anchor_;
  batch->beforeCursor = cursor_;
  batch->afterAnchor = targetStart;
  batch->afterCursor = targetStart + selected.size();
  batch->beforeViewport = viewportPosition();
  batch->afterViewport = batch->beforeViewport;
  batch->afterViewport.sourceOffset = targetStart;
  batch->afterViewport.screenOffset = cursorRectForOffset(position).top();
  batch->afterViewport.atStart = false;
  if (session_) {
    // Work on shared piece-table snapshots: moving a short selection across a
    // huge document must not copy the intervening source into an undo delta.
    // Parsing and atomic publication use the existing cancellable batch path.
    session_->applyBatchAsync(std::move(batch->after), {}, batch->beforeAnchor, batch->beforeCursor, batch->afterAnchor,
                              batch->afterCursor, batch->beforeViewport, batch->afterViewport);
    return true;
  }
  EditRecord record;
  record.beforeAnchor = anchor_;
  record.beforeCursor = cursor_;
  record.afterAnchor = batch->afterAnchor;
  record.afterCursor = batch->afterCursor;
  record.batch = std::move(batch);
  applyEditRecord(record, false);
  undoStack_.push_back(std::move(record));
  redoStack_.clear();
  return true;
}

void VirtualSourceEdit::dragEnterEvent(QDragEnterEvent* event) {
  if (canDrop(event->mimeData(), event->source())) {
    updateDropPosition(event->position().toPoint());
    event->acceptProposedAction();
  } else {
    event->ignore();
  }
}

void VirtualSourceEdit::dragMoveEvent(QDragMoveEvent* event) {
  if (canDrop(event->mimeData(), event->source())) {
    updateDropPosition(event->position().toPoint());
    event->acceptProposedAction();
  } else {
    clearDropPosition();
    event->ignore();
  }
}

void VirtualSourceEdit::dragLeaveEvent(QDragLeaveEvent* event) {
  clearDropPosition();
  event->accept();
}

void VirtualSourceEdit::dropEvent(QDropEvent* event) {
  clearDropPosition();
  const auto* mime = event->mimeData();
  if (!canDrop(mime, event->source())) {
    event->ignore();
    return;
  }
  const auto position = offsetForPoint(event->position().toPoint());
  bool applied;
  if (event->source() == this) {
    applied = dropSelection(position, event->proposedAction() != Qt::MoveAction);
    selectionDropHandled_ = applied;
  } else {
    QString text = mime->hasFormat(kMuffinFileTreeDragMime)
                       ? FilePathOps::markdownLinkForFile(mime->urls().constFirst().toLocalFile(), documentPath_)
                       : mime->text();
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    text.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    applied = applyEdit(position, position, text, true);
    if (applied) {
      setSelection(position, position + text.size());
      updateHistorySelection();
    }
  }
  if (applied) {
    setFocus(Qt::OtherFocusReason);
    event->acceptProposedAction();
  } else {
    event->ignore();
  }
}

void VirtualSourceEdit::emitCursorPosition() {
  inputMethodState_.schedule();
  emit cursorPositionChanged(cursorLine(), cursorColumn());
  if (QAccessible::isActive()) {
    QAccessibleTextCursorEvent event(this, static_cast<int>(boundedOffset(cursor_)));
    QAccessible::updateAccessibility(&event);
  }
}

void VirtualSourceEdit::scrollContentsBy(int dx, int dy) {
  Q_UNUSED(dx);
  Q_UNUSED(dy);
  viewport()->update();
}

} // namespace muffin
