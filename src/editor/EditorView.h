#pragma once

#include "editor/InputMethodState.h"
#include "blocks/code/CodeFenceScrollController.h"
#include "editor/SelectionAutoScroll.h"
#include "editor/SmoothScrollController.h"

#include "document/TopLevelRangeChange.h"
#include "document/BlockStructure.h"
#include "editor/HtmlBlockHoverController.h"
#include "editor/ViewportPosition.h"
#include "Export.h"
#include "mermaid/editor/MermaidRenderCache.h"
#include "render/DocumentLayout.h"
#include "render/CssPaintAnimation.h"
#include "theme/RenderTheme.h"

#include <QAbstractScrollArea>
#include <QDeadlineTimer>
#include <QElapsedTimer>
#include <QPoint>
#include <QPointer>
#include <QPixmap>
#include "document/SourceTextChange.h"
#include <QRectF>
#include <QHash>
#include <QSet>
#include <QTextLayout>

#include <memory>
#include <functional>
#include <optional>

class QTimer;
class QWidget;

namespace muffin {
namespace diag {
struct MemoryAccounting;
}

class CodeCopyButton;
class CodeLanguageEditor;
struct TypewriterBand;
class MarkdownDocument;
class TableToolbar;

class MUFFIN_UI_EXPORT EditorView final : public QAbstractScrollArea {
  friend struct diag::MemoryAccounting;
  Q_OBJECT

public:
  explicit EditorView(QWidget* parent = nullptr);

  void setDocument(const MarkdownDocument& document, QString documentPath = {}, bool cooperative = false);
  bool isLayoutPending() const { return bool(layoutBuild_); }
  // A live preview retains only its last viewport-sized frame while a new AST
  // is laid out. The retained image never refers to nodes in the retired AST.
  void setLivePreview(bool enabled);
  ViewportPosition lastPresentedViewportPosition() const;
  void mapPreviewReadingPosition(const SourceTextChange& change);
  // The tab supplies the same document source resolver used by editing and
  // navigation. Resolve only on publication, after the newest AST is bound.
  void setReadingPositionResolver(std::function<CursorPosition(qsizetype)> resolver) {
    readingPositionResolver_ = std::move(resolver);
  }
  // True while an async open parse is in flight: paintEvent shows a centered loading hint instead of
  // the (stale/empty) page.
  void setLoading(bool loading);
  // Consume coalesced resource changes only while visible and ready. Tab owners
  // call this after applying a deferred theme/document, before querying geometry.
  void refreshPendingResources();
  bool refreshBlock(NodeId blockId, const MarkdownDocument& document);
  bool refreshBlocks(const QVector<NodeId>& blockIds, const MarkdownDocument& document);
  // Re-runs the per-block rebuild only for currently-promoted (visible) top-level blocks — used
  // by the spell-check overlay toggle so we don't rebuild the whole large document at once;
  // un-promoted blocks pick up the new state when they scroll into view.
  bool refreshVisibleBlocks(const MarkdownDocument& document);
  bool refreshTopLevelRange(TopLevelRangeChange range, const MarkdownDocument& document, bool preserveViewport = false);
  // Full IME context (surrounding text, cursor offset within it, current selection, font) so
  // predictive/conversion IMEs (pinyin, kana) can see context and do reconversion. Public like
  // cursorHit()/effectiveCursorRect() so tests can query it directly.
  QVariant inputMethodQuery(Qt::InputMethodQuery query) const override;
  void setZoomPercent(int percent);
  void setFontSizePx(int px);
  void setContentWidthPx(int px);
  void setTheme(RenderTheme theme);
  void setCursorHit(HitTestResult hit);
  void setCursorPosition(CursorPosition position);
  void setSelectionRange(SelectionRange selection);
  void setEditingHtmlBlock(NodeId id, CursorPosition cursor = {});
  // EditorController supplies persistent horizontal offsets for tables and code fences.
  // Standalone views use local state.
  void setCodeFenceScroll(CodeFenceScrollController* controller);
  // The shared mermaid render cache (milestone I); print/PDF export reuses it in
  // sync mode so diagrams appear without a second render.
  muffin::mermaid::editor::MermaidRenderCache* mermaidRenderCache() { return &mermaidCache_; }
  void clearCursor();
  void setCodeLanguageSuggestions(QStringList languages);

  QRectF nodeRect(NodeId id) const;
  // Map a document-coordinate point to viewport coordinates (applies the current vertical scroll).
  QPointF mapDocumentToViewport(const QPointF& documentPos) const;
  // Exposed for tests: the current caret hit and the laid-out document height.
  HitTestResult cursorHit() const { return cursorHit_; }
  // The caret is the focus of the selection; the view keeps no second copy of it.
  CursorPosition cursorPosition() const { return selection_.focus; }
  qreal layoutTotalHeight() const { return layout_ ? layout_->totalHeight() : 0.0; }
  qsizetype residentLayoutCount() const { return layout_ ? layout_->residentDetailCount() : 0; }
  const RenderTheme& theme() const { return theme_; }
  // Optional host for CSS viewport units/media queries. Layout still uses the
  // editor's available width; standalone views default to their own viewport.
  void setThemeViewport(QWidget* host) { themeViewport_ = host; }
  QSize themeViewportSize() const {
    return themeViewport_ ? themeViewport_->contentsRect().size() : viewport()->size();
  }
  void scrollToNode(NodeId id);
  void scrollToNodeAnimated(NodeId id);
  CursorPosition specialAnchorTarget(const QString& href) const;
  ViewportPosition viewportPosition() const;
  // Resolve textPosition through the owner's source/cursor mapper after parsing.
  void restoreViewportPosition(const ViewportPosition& position, CursorPosition textPosition = {});
  void ensureCursorVisible();
  void scrollToCursorCentered();
  void scrollToCursorCenteredAnimated();
  void setSmoothAnimationsEnabled(bool enabled);
  bool smoothAnimationsEnabled() const { return smoothAnimationsEnabled_; }
  void setTypewriterMode(bool enabled);
  // editor/typewriterCursorMiddle: when typewriter mode is on, keep the cursor centered (on) or
  // only scroll when it leaves the comfort margins (off).
  void setTypewriterCursorMiddle(bool enabled);
  void setFocusMode(bool enabled);
  // 锁定编辑 (locked editing): stop showing the caret, suppress inline floating popups
  // (table toolbar, code-fence language editor, HTML source toggle) and reject keyboard,
  // IME and drop input. Mouse selection and the right-click context menu keep working.
  void setEditingLocked(bool locked);
  bool editingLocked() const { return editingLocked_; }
  void setBlockHandlesEnabled(bool enabled);
  bool blockHandlesEnabled() const { return blockHandlesEnabled_; }
  BlockTarget blockHandleTarget() const { return blockHandleTarget_; }
  QRectF blockHandleRect() const;
  bool blockInteractionActive() const { return blockHandlePressed_; }
  void cancelBlockInteraction();
  const BlockLayout* blockAtViewportPos(QPointF viewportPos) const;
  // Direct layout lookup by node id (resolves nested blocks such as a list item,
  // unlike blockAtViewportPos which returns the innermost block under a point).
  const BlockLayout* blockLayoutForNode(NodeId id) const;
  HitTestResult hitForCursorPosition(CursorPosition position) const;
  HitTestResult hitTest(QPointF viewportPos) const;
  // Document-space caret after horizontal scrolling, shared by paint, IME and dirty rects.
  QRectF effectiveCursorRect() const;

signals:
  void themeChanged(const RenderTheme& theme);
  // Finish queued model changes before resolving a pointer against layout IDs
  // and source ranges. Painting may be deferred; editing targets may not.
  void hitTestAboutToStart() const;
  void layoutBusyChanged(bool busy);
  void layoutReady();
  // Geometry changes inside a layout transaction do not represent user scrolling.
  void viewportPositionChanged();
  void linkActivated(QString href);
  void historyNavigationRequested(bool forward);
  void blockClicked(HitTestResult result);
  // The controller resolves the initial model position; focus alone must not
  // invent a display-only caret disconnected from keyboard/IME editing.
  void initialCursorRequested();
  void selectionChanged(SelectionRange selection, HitTestResult focusHit);
  void textCommitted(QString text);
  void folderDropped(QString path);
  void markdownFileDropped(QString path);
  void importableFileDropped(QString path);
  void codeLanguageCommitted(NodeId codeId, QString language);
  void tableResizeRequested(int rows, int columns);
  void tableColumnAlignmentRequested(TableAlignment alignment);
  void tableDeleteRequested();
  void tableMoreActionsRequested(QPoint globalPos);
  void htmlEditToggleRequested(NodeId blockId);
  void taskCheckboxToggled(NodeId blockId);
  // Right-click in rendered mode: carries the hit under the cursor (zone/link/
  // image/table context) plus the global position. The caret has already been
  // moved to the click (unless it landed on the current selection), so the
  // receiver can build a caret-based menu from the command registry. MainWindow
  // owns commands_ and builds/execs the menu; EditorView stays decoupled.
  void contextMenuRequested(HitTestResult hit, QPoint globalPos);
  void blockMenuRequested(BlockTarget target, QPoint globalPos);
  void blockMoveRequested(BlockTarget source, BlockTarget destination, bool after);

protected:
  void changeEvent(QEvent* event) override;
  bool event(QEvent* event) override;
  void paintEvent(QPaintEvent* event) override;
  void resizeEvent(QResizeEvent* event) override;
  void scrollContentsBy(int dx, int dy) override;
  void wheelEvent(QWheelEvent* event) override;
  void mousePressEvent(QMouseEvent* event) override;
  void mouseDoubleClickEvent(QMouseEvent* event) override;
  void mouseMoveEvent(QMouseEvent* event) override;
  bool viewportEvent(QEvent* event) override;
  void mouseReleaseEvent(QMouseEvent* event) override;
  void contextMenuEvent(QContextMenuEvent* event) override;
  void focusInEvent(QFocusEvent* event) override;
  void focusOutEvent(QFocusEvent* event) override;
  void inputMethodEvent(QInputMethodEvent* event) override;
  void dragEnterEvent(QDragEnterEvent* event) override;
  void dragMoveEvent(QDragMoveEvent* event) override;
  void dropEvent(QDropEvent* event) override;

private:
  InputMethodState inputMethodState_{this};
  bool blockHandlesAvailable() const;
  void updateBlockHandleHover(QPointF point);
  BlockTarget blockTargetAt(QPointF point) const;
  bool blockHandlePress(QMouseEvent* event);
  bool blockHandleMove(QMouseEvent* event);
  bool blockHandleRelease(QMouseEvent* event);
  void updateBlockDrop(QPointF point);
  void startBlockHandleFade(qreal target);
  void paintBlockHandle(QPainter& painter) const;
  bool blockHandlesEnabled_ = false;
  BlockTarget blockHandleTarget_, blockDragSource_, blockDropTarget_;
  bool blockHandlePressed_ = false, blockHandleDragging_ = false, blockDropAfter_ = false;
  QPointF blockHandlePressPosition_, blockDragPosition_;
  QTimer* blockDragScrollTimer_ = nullptr;
  QTimer* blockHandleFadeTimer_ = nullptr;
  QElapsedTimer blockHandleFadeClock_;
  qreal blockHandleOpacity_ = 1.0;
  qreal blockHandleFadeStart_ = 1.0;
  qreal blockHandleFadeTarget_ = 1.0;
  qreal blockHandleFadeElapsed_ = 0.0;
  CooperativeTask prepareLayoutBuild(const MarkdownDocument& document);
  void advanceLayoutBuild(quint64 generation, quint64 revision);
  void retireLayout(std::unique_ptr<DocumentLayout> layout);
  std::unique_ptr<DocumentLayout> layoutBuild_;
  std::optional<RenderTheme> layoutBuildTheme_;
  CooperativeTask layoutBuildTask_;
  quint64 layoutBuildGeneration_ = 0;
  quint64 layoutBuildRevision_ = 0;
  std::optional<QPair<ViewportPosition, CursorPosition>> layoutReadingPosition_;
  std::function<CursorPosition(qsizetype)> readingPositionResolver_;
  bool publishingLayout_ = false;
  bool livePreview_ = false;
  QPixmap previewFrame_;
  ViewportPosition previewFramePosition_;
  qreal previewFrameScrollY_ = 0;
  void syncViewportBackground();
  void retranslateAccessibility();
  struct HeadingBadge {
    NodeId blockId;
    QRectF viewportRect;
    int level = 0;

    bool isValid() const { return blockId.isValid() && !viewportRect.isEmpty() && level >= 3 && level <= 6; }
  };

  void rebuildLayout(bool preserveViewport = false);
  void refreshViewportEstimates();
  void queueResourceRefresh();
  void scheduleResourceRefresh();
  void updateScrollBars();
  // Lazy-layout: promote the visible window (+buffer) to full detail, pinning the scrollbar so
  // promoting blocks above the viewport doesn't shift what the user sees.
  void ensureVisibleBuilt();
  void prefetchViewport();
  // Lazy promotion measures what the estimates guessed, and every block below one that came out
  // taller or shorter moves. The caret follows its block wherever its rect is read; this brings
  // the stored hit up to date, and tells whether the block moved.
  bool resolveCaretAfterPromotion();
  // A stable on-screen reference used to keep the viewport from jumping when a layout change moves
  // block heights. Default anchors use a top-level node ID without promoting lazy
  // detail. Explicit anchors also retain the actual child's geometry, so a change
  // inside its render container cannot move the clicked child on screen.
  struct ViewportAnchor {
    bool valid = false;
    NodeId nodeId;
    qreal screenOffset = 0.0; // slotTop minus the unrounded logical scroll position
    NodeId childId;
    qreal childScreenOffset = 0.0;
  };
  // Resolve the block to anchor on into a ViewportAnchor. When `preferNode` is valid it is used
  // directly when its detail is available; the top-level anchor is retained as a
  // fallback if the child disappears or is demoted. Otherwise use the topmost visible block.
  ViewportAnchor captureViewportAnchor(NodeId preferNode = {}) const;
  // Re-pin the captured block to its original screen offset after a layout change; returns true
  // when the scrollbar moved. A no-op (false) when the block was removed — the caller's
  // cursor-follow path then decides where to land. Self-guards inScrollBuild_, so it is safe both
  // inside a ScopedViewportPin and on its own.
  bool restoreViewportAnchor(const ViewportAnchor& anchor);
  // RAII pin: every mutation that can change block Y-coordinates or totalHeight (per-block
  // refresh, range refresh, full rebuild, lazy promotion) runs inside one of these. It captures the
  // viewport anchor on construction, holds inScrollBuild_ so the implicit
  // setRange -> clamp -> valueChanged -> scrollContentsBy -> ensureVisibleBuilt cascade cannot
  // re-enter layout, and on destruction re-derives the scrollbar value so the visible content never
  // jumps. Nested pins are safe: the outermost governs the final scroll position.
  class ScopedViewportPin {
  public:
    explicit ScopedViewportPin(EditorView& view, NodeId preferNode = {});
    ~ScopedViewportPin();
    ScopedViewportPin(const ScopedViewportPin&) = delete;
    ScopedViewportPin& operator=(const ScopedViewportPin&) = delete;

  private:
    EditorView& view_;
    ViewportAnchor anchor_;
    bool prevGuard_;
  };
  QRectF documentViewportRect() const;
  qreal scrollY() const;
  // Shared core of refreshBlocks/refreshVisibleBlocks. forceRebuild bypasses the BuiltStamp
  // coalescing check for callers whose visible output depends on state outside the stamp's
  // {selection, revision} key (spell toggle, smart-punct rendering, mermaid async arrival).
  bool refreshBlocksInternal(const QVector<NodeId>& blockIds, const MarkdownDocument& document, bool forceRebuild,
                             DocumentLayout::BlockUpdateReason reason = DocumentLayout::BlockUpdateReason::Content);
  // Drop any active IME composition (splice + state) and rebuild the caret block. Called on
  // focus changes so a composition cannot survive at a caret that has moved on.
  void resetComposition();
  // Restart the caret blink phase (visible + timer armed when focused, not flashing-disabled,
  // and no active composition). Called from every caret-moving entry point.
  void resetCaretBlink();
  void onCaretTimerTick();
  void updateVisualCaretTarget();
  void resetVisualCaret();
  void syncFocusOpacityTransitions();
  void onFocusOpacityTick();
  void requestInitialCursor();
  // Manual multi-click counter (Qt has no triple-click event): press→1, dblclick→2, press→3
  // within doubleClickInterval() and ~4px of the last click. Count 3 selects the block's text.
  int registerClick(QPointF viewportPos);
  void selectBlockForTripleClick(const HitTestResult& hit);
  void applyScrollBarStyle();
  void updateCodeControls();
  void updateCodeCopyButton();
  void updateTableToolbar();
  // Where the layout currently puts the caret, for the typewriter follow.
  struct TypewriterCaretRow {
    bool placed = false; // whether the layout gives the caret a row; a new paragraph gets one late
    qreal row = 0.0;     // that row, in viewport pixels
  };
  // `caretBeforeLayout` is the caret as typewriterCaretRow saw it before the layout change this
  // call accounts for. Typewriter mode follows the caret when it moves, but against the layout
  // from before that change, so it follows again when the change moved the caret on screen or
  // gave it a row.
  void updateCursorHitFromPosition(std::optional<TypewriterCaretRow> caretBeforeLayout = std::nullopt);
  void refreshInlineProjectionForSelectionChange(SelectionRange previousSelection);
  void addSelectionBlocks(QVector<NodeId>& blockIds, const SelectionRange& selection) const;
  // Bounding document rect of everything paintSelection would draw for `selection`
  // (empty when collapsed or when no covered block is promoted). refreshBlocks only
  // dirties the anchor/focus endpoint blocks, but the overlay spans every block in
  // between, so selection changes must additionally invalidate this region.
  QRectF selectionOverlayDocumentRect(const SelectionRange& selection) const;
  void paintCurrentTableCell(QPainter& painter) const;
  void paintSelection(QPainter& painter) const;
  // Translate and clip selection highlights to the same window as the text.
  void paintSelectionRectsForBlock(QPainter& painter, const BlockLayout* block,
                                   const QVector<QRectF>& documentRects) const;
  // Typora-style thin blue outline around a whole-selected thematic break (no text to highlight).
  void paintSelectedRuleOutline(QPainter& painter, const BlockLayout* block) const;
  // True when `viewportPos` falls inside the current selection's painted rects.
  // Used by contextMenuEvent to decide whether a right-click should move the
  // caret: a click on an existing selection leaves it intact (so Cut/Copy act on
  // it), a click elsewhere repositions the caret to the click so caret-based
  // commands target the clicked location.
  bool selectionContainsViewportPoint(const HitTestResult& hit, QPointF viewportPos) const;
  void paintInsertionCursor(QPainter& painter) const;
  // Render the active IME composition (preedit) at the caret, in place of the blinking caret. While
  // a composition is active it owns lastPaintedCaretDocumentRect_, so the existing caret dirty-rect
  // machinery erases/redraws it on every change — no separate preedit repaint hooks.
  void paintPreedit(QPainter& painter) const;
  // The rendered font at the caret, so the preedit baseline-aligns with surrounding text.
  QFont preeditFont() const;
  // Move the caret to the block/inline hit under a viewport position (the same hitTest +
  // setCursorHit + blockClicked sequence mousePressEvent uses). Used by dropEvent so a
  // dropped file-link/image lands where the user released, not at the stale caret.
  void moveCaretToViewportPos(QPointF viewportPos);
  void paintHeadingBadge(QPainter& painter) const;
  void paintHtmlHoverOverlay(QPainter& painter) const;
  // Centered spinner + H1-sized translatable "Loading…" shown while an async open parse is
  // in flight, replacing the stale/empty page so the user gets immediate feedback.
  void paintLoadingOverlay(QPainter& painter) const;
  void paintDocument(QPainter& painter, const QRegion& dirtyRegion);
  HeadingBadge headingBadgeForBlock(NodeId blockId) const;
  QRectF headingBadgeViewportRectForBlock(NodeId blockId) const;
  QRectF htmlHoverButtonViewportRect() const;
  void updateHtmlHover(QPointF viewportPos);
  void repaintAnimatedMermaidBlocks();
  void updateMermaidAnimationDriver(bool hasVisibleAnimation);
  void clearHtmlHover();
  HtmlBlockHoverController::Inputs htmlHoverInputs() const;
  void applySelectionRange(SelectionRange selection);
  // Stores a selection and does what follows a caret or selection change.
  void adoptSelection(SelectionRange selection, bool hitIsFresh = false);
  void updateDragSelection(QPointF viewportPos);
  void finishSelectionDrag();
  void resetSelectionDrag();
  void updateMouseCursor(QPointF viewportPos);
  void stopScrollAnimation();
  // Horizontal scrolling within a table or code fence.
  bool scrollBlockHorizontally(QWheelEvent* event, bool horizontal);
  void dragHorizontalScrollBarTo(NodeId blockId, QPointF viewportPos);
  void ensureHorizontalCursorVisible();
  // Scroll value that brings the caret back into the typewriter band (TypewriterBand), or nullopt
  // when the relaxed policy finds the caret comfortable where it is. The value is negative for a
  // caret near the document start.
  std::optional<int> typewriterScrollTarget(const QRectF& cursor) const;
  // The centered band while the cursor is kept in the middle, the comfort band otherwise.
  TypewriterBand typewriterBand() const;
  // nullopt outside typewriter mode or without a caret.
  std::optional<TypewriterCaretRow> typewriterCaretRow() const;

  QPointer<const MarkdownDocument> document_;
  CursorPosition footnoteOrigin_;
  QPointer<QWidget> themeViewport_;
  QString documentPath_;
  RenderTheme theme_ = RenderTheme::defaultTheme();
  std::unique_ptr<DocumentLayout> layout_;
  SelectionRange selection_;
  // Where the caret was resolved. Its rectangles belong to the place its block had then; lazy
  // layout moves the block afterwards without a new hit, and effectiveCursorRect() follows it.
  HitTestResult cursorHit_;
  bool cursorVisible_ = false;
  // Document-coordinate rect of the last painted caret; dirtied on the next
  // refresh so a moved caret is erased at its old position, even when that
  // position lies outside any block (e.g. the virtual trailing paragraph).
  mutable QRectF lastPaintedCaretDocumentRect_;
  // Active IME composition (paint-layer only — never touches the document; only commitString is
  // inserted). Empty when no composition is in progress. Set in inputMethodEvent, read in paintPreedit.
  QString preedit_;
  QVector<QTextLayout::FormatRange> preeditFormats_; // underline/highlight ranges over preedit_
  int preeditCursor_ = -1; // caret position within preedit_ from the IME's Cursor attribute (-1 = none)
  // Mouse drag-selection state machine: Idle (no button) → Pending (pressed, below drag
  // threshold) → Dragging (threshold crossed). Replaces the draggingSelection_/dragSelectionPending_
  // bool pair. `dragState_ != Idle` covers the old `(pending || dragging)` "armed" check.
  enum class DragState { Idle, Pending, Dragging };
  DragState dragState_ = DragState::Idle;
  SelectionAutoScroll selectionScroll_{this, [this](QPointF point) { updateDragSelection(point); }};
  SelectionRange preDragSelection_;
  QPointF dragStartViewportPos_;
  HitTestResult dragAnchorHit_;
  // Double-click drag-extend: dragging off a word selection anchors at the word's far end.
  bool dragFromWord_ = false;
  CursorPosition dragWordStart_;
  CursorPosition dragWordEnd_;
  int clickCount_ = 0;
  QElapsedTimer clickClock_;
  QPointF lastClickViewportPos_;
  CodeLanguageEditor* codeLanguageEditor_ = nullptr;
  CodeCopyButton* codeCopyButton_ = nullptr;
  TableToolbar* tableToolbar_ = nullptr;
  bool typewriterMode_ = false;
  bool typewriterCursorMiddle_ = true;
  bool focusMode_ = false;
  bool editingLocked_ = false; // 锁定编辑: no caret, no inline popups, no text input
  bool smoothAnimationsEnabled_ = false;
  bool smoothScrollIsTypewriter_ = false;
  SmoothScrollController smoothScroll_{this};
  NodeId editingHtmlBlockId_;
  // Per-block coalesce of the per-keystroke double-refresh (immediate selection refresh + deferred
  // BrushQueue edit refresh both rebuild the same block). A block is skipped only if it was last
  // built with the CURRENT selection AND the CURRENT document revision — so a genuinely different
  // selection or a content edit still wins. Cleared on full rebuild (setDocument).
  struct BuiltStamp {
    SelectionRange selection;
    quint64 revision;
  };
  QHash<NodeId, BuiltStamp> blockBuiltAt_;
  bool resourcesDirty_ = false;
  bool resourceRefreshQueued_ = false;
  // Standalone views and read-only previews can also contain wide tables.
  CodeFenceScrollController localScroll_;
  CodeFenceScrollController* codeFenceScroll_ = &localScroll_;
  // Cached, async mermaid renderer (milestone I). Owned by the view; the layout
  // builder reads it. When a render finishes, the visible blocks are refreshed so
  // the diagram replaces its loading placeholder at the correct height.
  muffin::mermaid::editor::MermaidRenderCache mermaidCache_;
  NodeId horizontalScrollDragId_;
  HtmlBlockHoverController htmlHover_;
  CssPaintContext cssPaintContext_;
  QElapsedTimer cssPaintClock_;
  QTimer* cssPaintTimer_ = nullptr;
  QTimer* mermaidAnimationTimer_ = nullptr;
  QTimer* viewportEstimateTimer_ = nullptr;
  QTimer* viewportPrefetchTimer_ = nullptr;
  QDeadlineTimer viewportPrefetchDeadline_;
  QElapsedTimer mermaidAnimationClock_;
  QHash<NodeId, QSet<QString>> openSequenceMenus_;
  // True while a ScopedViewportPin (or restoreViewportAnchor) is reconciling the scrollbar, so the
  // implicit setRange -> clamp -> valueChanged -> scrollContentsBy -> ensureVisibleBuilt cascade
  // cannot re-enter layout and re-promote mid-transaction.
  bool inScrollBuild_ = false;
  // QScrollBar stores integers. Paint and hit testing also use this fraction
  // so deferred height updates neither accumulate drift nor jitter by a pixel.
  // Explicit scrolling starts a new reference; guarded layout scrolling keeps it.
  qreal viewportScrollRemainder_ = 0.0;
  // A checkbox click edits in place, even when the text caret is offscreen.
  bool togglingTaskCheckbox_ = false;
  bool loading_ = false;           // set by setLoading; paintEvent shows a loading hint while true
  QTimer* loadingTimer_ = nullptr; // idle-gated: runs only while loading_, advancing loadingPhase_
  QElapsedTimer loadingClock_;     // wall-clock elapsed time for refresh-rate-independent spinner phase
  QTimer* cursorTimer_ = nullptr;  // caret blink (and smooth breathe/glide when animations enabled)
  bool caretBlinkOn_ = true;       // blink phase; stays true unfocused/offscreen (steady caret)
  qreal caretOpacity_ = 1.0;       // continuous caret alpha for smooth breathing
  QElapsedTimer caretResetClock_;  // tracks solid-hold + smooth breathing cycle
  QElapsedTimer caretFrameClock_;  // frame-to-frame dt for caret glide
  QRectF visualCaretDocumentRect_; // smoothly interpolated document-space caret rect
  bool hasVisualCaret_ = false;
  bool caretGliding_ = false;
  QHash<NodeId, qreal> focusBlockOpacity_; // transitioning per-block opacities for Focus Mode
  QTimer* focusOpacityTimer_ = nullptr;
  QElapsedTimer focusOpacityClock_;
  NodeId lastFocusActiveBlock_;
  bool lastFocusModeEnabled_ = false;
  qreal loadingPhase_ = 0.0; // 0..1 head position of the bright wave around the dot ring
};

} // namespace muffin
