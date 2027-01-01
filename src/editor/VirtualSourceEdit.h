#pragma once

#include "editor/InputMethodState.h"
#include "editor/SelectionAutoScroll.h"
#include "editor/SmoothScrollController.h"

#include "document/PieceTable.h"
#include "editor/SourceLineHeightIndex.h"
#include "editor/ViewportPosition.h"
#include "Export.h"

#include <QAbstractScrollArea>
#include <QColor>
#include <QElapsedTimer>
#include <QFont>
#include <QHash>
#include <QList>
#include <QPoint>
#include <QRect>
#include <QRectF>
#include <QString>
#include <QTextLayout>
#include <QVector>

#include <memory>
#include <utility>

class QContextMenuEvent;
class QDragEnterEvent;
class QDragMoveEvent;
class QDragLeaveEvent;
class QDropEvent;
class QMimeData;
class QFocusEvent;
class QInputMethodEvent;
class QKeyEvent;
class QMouseEvent;
class QPaintEvent;
class QResizeEvent;
class QTimer;
class QVariant;

namespace muffin {

class TextLayout;

class DocumentSession;
class EditorController;
class RenderTheme;
struct BatchTextCommand;

struct SourceEditorColors {
  QColor background;
  QColor gutterBackground;
  QColor text;
  QColor currentLine;
  QColor lineNumber;
  QColor selection;
  QColor selectionText;
  QColor heading;
  QColor listMarker;
  QColor linkLabel;
  QColor linkTarget;
  QColor inlineCodeText;
  QColor inlineCodeBackground;
  QColor fence;
  QColor quote;
  QColor emphasis;
  QColor table;
  QColor zeroWidthText;
  QColor zeroWidthBackground;
  QColor spell;

  static SourceEditorColors fromTheme(const RenderTheme& theme);
};

// Source editor whose text remains in DocumentSession::PieceTable. It owns no
// QTextDocument and creates QTextLayout objects only for visible logical lines.
class MUFFIN_UI_EXPORT VirtualSourceEdit final : public QAbstractScrollArea {
  Q_OBJECT

public:
  explicit VirtualSourceEdit(QWidget* parent = nullptr);
  ~VirtualSourceEdit() override;

  void bindSession(DocumentSession* session);
  void syncFromSession(bool preserveCursor = true);
  void notifyDocumentChanged();
  void setStandaloneText(QString text);
  QString text() const;

  qsizetype cursorPosition() const;
  qsizetype anchorPosition() const;
  qsizetype selectionStart() const;
  qsizetype selectionEnd() const;
  bool hasSelection() const;
  QString selectedText() const;
  void setCursorPosition(qsizetype position, bool keepAnchor = false);
  void setSelection(qsizetype start, qsizetype end);
  void selectAll();
  void selectLine();
  void selectWord();

  void insertText(const QString& text, bool userInput = false);
  void toggleInlineMarkup(const QString& prefix, const QString& suffix);
  void replaceAllWithUndo(const QString& text);
  void replaceSelection(const QString& text);
  void deleteForward();
  void deleteBackward();
  void deleteWord();
  void deleteLineContent();
  void deleteWholeLine();
  void moveCurrentLineUp();
  void moveCurrentLineDown();

  bool canUndo() const;
  bool canRedo() const;
  void undo();
  void redo();

  void moveDocumentStart();
  void moveDocumentEnd();
  void moveLineStart();
  void moveLineEnd();
  void moveLineVertical(int delta);
  void selectNextOccurrence();
  qsizetype findText(QStringView text, qsizetype from = 0) const;
  qsizetype findTextBackward(QStringView text, qsizetype from = -1) const;

  void ensureCursorVisible();
  void centerCursor();
  void centerCursorAnimated();
  void setSmoothAnimationsEnabled(bool enabled);
  bool smoothAnimationsEnabled() const { return smoothAnimationsEnabled_; }
  void setFocusMode(bool enabled);
  void setTypewriterMode(bool enabled, bool cursorMiddle);
  ViewportPosition viewportPosition() const;
  void restoreViewportPosition(const ViewportPosition& position);
  int cursorLine() const;
  int cursorColumn() const;

  void setWordWrapEnabled(bool enabled);
  bool wordWrapEnabled() const;
  void setSourceFont(QFont font);
  void setColors(SourceEditorColors colors);
  void setPlaceholderText(QString text);
  void setDocumentPath(QString path);
  void setReadOnly(bool readOnly);
  bool isReadOnly() const;
  // Full IME context for the source editor (cursor rect/position, selection, surrounding text).
  // Public like the rendered editor's so tests query it directly.
  QVariant inputMethodQuery(Qt::InputMethodQuery query) const override;

signals:
  void cursorPositionChanged(int line, int column);
  void editApplied();

protected:
  bool event(QEvent* event) override;
  void changeEvent(QEvent* event) override;
  void paintEvent(QPaintEvent* event) override;
  void resizeEvent(QResizeEvent* event) override;
  void wheelEvent(QWheelEvent* event) override;
  void keyPressEvent(QKeyEvent* event) override;
  void mousePressEvent(QMouseEvent* event) override;
  void mouseMoveEvent(QMouseEvent* event) override;
  void mouseReleaseEvent(QMouseEvent* event) override;
  void mouseDoubleClickEvent(QMouseEvent* event) override;
  void focusInEvent(QFocusEvent* event) override;
  void focusOutEvent(QFocusEvent* event) override;
  void inputMethodEvent(QInputMethodEvent* event) override;
  void contextMenuEvent(QContextMenuEvent* event) override;
  void dragEnterEvent(QDragEnterEvent* event) override;
  void dragMoveEvent(QDragMoveEvent* event) override;
  void dragLeaveEvent(QDragLeaveEvent* event) override;
  void dropEvent(QDropEvent* event) override;

private:
  InputMethodState inputMethodState_{this};
  void retranslateAccessibility();
  struct EditRecord {
    qsizetype start = 0;
    QString removed;
    QString inserted;
    qsizetype beforeAnchor = 0;
    qsizetype beforeCursor = 0;
    qsizetype afterAnchor = 0;
    qsizetype afterCursor = 0;
    std::shared_ptr<BatchTextCommand> batch;
  };

  struct LineLayout;
  std::unique_ptr<TextLayout> buildPreeditLayout() const;
  QRectF inputMethodCursorRect() const;

  const PieceTable& source() const;
  PieceTable& standaloneSource();
  bool applyEdit(qsizetype start, qsizetype end, const QString& inserted, bool recordUndo, qsizetype caret = -1);
  bool applyEditRecord(const EditRecord& record, bool reverse);
  void resetGeometryIndex(bool preserveScroll = true);
  void updateScrollBars();
  void applyScrollBarStyle();
  int baseLineHeight() const;
  int textAreaWidth() const;
  qsizetype boundedOffset(qsizetype offset) const;
  qsizetype previousCharacterOffset(qsizetype offset) const;
  qsizetype nextCharacterOffset(qsizetype offset) const;
  qsizetype previousWordOffset(qsizetype offset) const;
  qsizetype nextWordOffset(qsizetype offset) const;
  qsizetype lineStart(int zeroBasedLine) const;
  qsizetype lineEnd(int zeroBasedLine) const;
  int lineForOffset(qsizetype offset) const;
  QString lineText(int zeroBasedLine) const;
  std::shared_ptr<LineLayout> buildLineLayout(int zeroBasedLine) const;
  int measuredLineHeight(int zeroBasedLine) const;
  void invalidateLayoutCache();
  QPoint contentPoint(const QPoint& viewportPoint) const;
  qsizetype offsetForPoint(const QPoint& viewportPoint) const;
  QRect cursorRectForOffset(qsizetype offset) const;
  void moveCursorTo(qsizetype position, bool keepAnchor);
  void moveCursorVertically(int delta, bool keepAnchor);
  std::pair<qsizetype, qsizetype> wordRangeAt(qsizetype position) const;
  void resetCursorBlink();
  void onCaretTimerTick();
  void updateVisualCaretTarget();
  void resetVisualCaret();
  void syncFocusOpacityTransitions();
  void onFocusOpacityTick();
  void updateReadOnlyState();
  void emitCursorPosition();
  void updateHistorySelection();
  void replayHistory(bool undo);
  bool pointInSelection(const QPoint& point) const;
  void updateDragSelection(QPointF point);
  void resetSelectionDrag();
  void invalidateTextDrags();
  void startSelectionDrag();
  bool selectionDragIsCurrent() const;
  bool canDrop(const QMimeData* mime, const QObject* dragSource) const;
  void updateDropPosition(const QPoint& point);
  void clearDropPosition();
  bool dropSelection(qsizetype position, bool copy);
  void scrollContentsBy(int dx, int dy) override;

  QMetaObject::Connection replacementConnection_;
  QMetaObject::Connection editingConnection_;
  QMetaObject::Connection textConnection_;
  DocumentSession* session_ = nullptr;
  std::unique_ptr<EditorController> historyController_;
  PieceTable standalone_;
  SourceLineHeightIndex heights_;
  SourceEditorColors colors_;
  QFont sourceFont_;
  QFont lineNumberFont_;
  QString placeholder_;
  QString documentPath_;
  QString preedit_;
  QVector<QTextLayout::FormatRange> preeditFormats_;
  int preeditCursor_ = -1;
  qsizetype cursor_ = 0;
  qsizetype anchor_ = 0;
  int preferredColumn_ = -1;
  bool wordWrap_ = true;
  bool focusMode_ = false;
  bool typewriterMode_ = false;
  bool typewriterCursorMiddle_ = true;
  bool smoothAnimationsEnabled_ = false;
  SmoothScrollController smoothScroll_{this};
  bool draggingSelection_ = false;
  SelectionAutoScroll selectionScroll_{this, [this](QPointF point) { updateDragSelection(point); }};
  bool selectionDragPending_ = false;
  QPoint selectionPressPoint_;
  bool selectionDragActive_ = false;
  quint64 textGeneration_ = 0;
  quint64 selectionDragGeneration_ = 0;
  quint64 selectionDragRevision_ = 0;
  qsizetype selectionDragAnchor_ = 0, selectionDragCursor_ = 0;
  bool selectionDropHandled_ = false;
  qsizetype dropPosition_ = -1;
  QPoint dropPoint_;
  QTimer* dragScrollTimer_ = nullptr;
  bool applyingEdit_ = false;
  bool readOnly_ = false;
  bool cursorVisible_ = true;
  qreal caretOpacity_ = 1.0;
  QElapsedTimer caretResetClock_;
  QElapsedTimer caretFrameClock_;
  QRectF visualCaretDocRect_;
  bool hasVisualCaret_ = false;
  bool caretGliding_ = false;
  QHash<int, qreal> focusLineOpacity_;
  QTimer* focusOpacityTimer_ = nullptr;
  QElapsedTimer focusOpacityClock_;
  int lastFocusLine_ = -1;
  bool lastFocusMode_ = false;
  QTimer* cursorTimer_ = nullptr;
  QVector<EditRecord> undoStack_;
  QVector<EditRecord> redoStack_;
  mutable QHash<int, std::shared_ptr<LineLayout>> layoutCache_;
  mutable QList<int> layoutLru_;
};

} // namespace muffin
