#include "editor/EditorView.h"
#include "editor/ShortcutSettings.h"
#include "diagnostics/ViewportUpdate.h"

#include "diagnostics/ScopedPerfProbe.h"

#include "blocks/code/CodeFenceScrollController.h"
#include "document/MarkdownDocument.h"
#include "editor/ClipboardController.h"
#include "editor/CodeCopyButton.h"
#include "editor/CodeLanguageEditor.h"
#include "editor/CursorMapper.h"
#include "editor/EditorKeyRouting.h"
#include "editor/EditorViewGeometry.h"
#include "editor/HtmlBlockHoverController.h"
#include "editor/ResourceUrl.h"
#include "editor/TableToolbar.h"
#include "io/FilePathOps.h"
#include "document/ImageSyntaxOps.h"
#include "document/LinkSyntaxOps.h"
#include "io/MuffinMime.h"
#include "render/DecorationPainter.h"
#include "render/ImageLoader.h"
#include "render/LayoutResources.h"
#include "render/KeyframeSampler.h"
#include "theme/MarkdownFlow.h"
#include "diagnostics/ThemePerformance.h"

#include <QAction>
#include <QApplication>
#include <QContextMenuEvent>
#include <QDesktopServices>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QElapsedTimer>
#include <QFileInfo>
#include "render/TextLayout.h"
#include <QList>
#include <QMimeData>
#include <QPainter>
#include <QSet>
#include <QLoggingCategory>
#include <QScrollBar>
#include <QScopedValueRollback>
#include <QTimer>
#include <QVector>
#include <QWheelEvent>
#include <QMouseEvent>
#include <QInputMethodEvent>
#include <QTextCharFormat>
#include <QUrl>
#include <QKeyEvent>
#include <algorithm>
#include <cmath>

namespace muffin {

// Pull the stateless geometry/hit-test helpers into scope so call sites read as
// before (isSelectableZone, selectableLength, …). The moved logic lives in
// editor_geometry; EditorView keeps only the stateful orchestration.
using namespace editor_geometry;

namespace {

Q_LOGGING_CATEGORY(viewPerf, "muffin.perf", QtWarningMsg)

bool sameSelectionRange(const SelectionRange& a, const SelectionRange& b) {
  return a.anchor == b.anchor && a.focus == b.focus;
}

// Image extensions whose drop inserts an inline ![alt](path) rather than a [name](path)
// link. Shared by the file-tree-drop and external-image-drop paths.
bool isImageSuffix(QStringView suffix) {
  static const QSet<QString> kImageSuffixes = {QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg"),
                                               QStringLiteral("gif"), QStringLiteral("svg"), QStringLiteral("webp"),
                                               QStringLiteral("bmp"), QStringLiteral("ico"), QStringLiteral("tiff"),
                                               QStringLiteral("tif")};
  return kImageSuffixes.contains(suffix.toString().toLower());
}

struct PerfTimer : diag::ScopedPerfProbe {
  explicit PerfTimer(const char* label) : diag::ScopedPerfProbe(label, viewPerf()) {}
};

} // namespace

EditorView::EditorView(QWidget* parent) : QAbstractScrollArea(parent), layout_(std::make_unique<DocumentLayout>()) {
  setFrameShape(QFrame::NoFrame);
  setFocusPolicy(Qt::StrongFocus);
  setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
  setAttribute(Qt::WA_InputMethodEnabled, true);
  viewport()->setMouseTracking(true);
  viewport()->setAutoFillBackground(false);
  syncViewportBackground();
  layout_->setMermaidRenderCache(&mermaidCache_);
  connect(&LayoutResources::instance(), &LayoutResources::resourceChanged, this,
          [this](const QString&) { queueResourceRefresh(); });
  // Enable external drag-and-drop. acceptDrops defaults to false, so without
  // this the overridden drag*/dropEvent handlers are never delivered and drops
  // of folders/.md/.txt/images onto the window are silently ignored. The
  // viewport is the real drop target for a QAbstractScrollArea (its events are
  // forwarded to these handlers), so it must accept drops too.
  setAcceptDrops(true);
  viewport()->setAcceptDrops(true);
  setBackgroundRole(QPalette::Base);
  applyScrollBarStyle();
  cssPaintClock_.start();
  cssPaintTimer_ = new QTimer(this);
  cssPaintTimer_->setObjectName(QStringLiteral("cssAnimation"));
  cssPaintTimer_->setTimerType(Qt::PreciseTimer);
  cssPaintTimer_->setInterval(screenAnimationIntervalMs(this));
  connect(cssPaintTimer_, &QTimer::timeout, this, [this] { diag::updateViewport(viewport()); });
  mermaidAnimationTimer_ = new QTimer(this);
  mermaidAnimationTimer_->setTimerType(Qt::PreciseTimer);
  mermaidAnimationTimer_->setInterval(screenAnimationIntervalMs(this));
  QObject::connect(mermaidAnimationTimer_, &QTimer::timeout, this, [this] { repaintAnimatedMermaidBlocks(); });
  // Idle-gated spinner driver: runs only while loading_, advancing the bright wave
  // smoothly at native display refresh rate using wall-clock time (1.2s per revolution).
  loadingTimer_ = new QTimer(this);
  loadingTimer_->setTimerType(Qt::PreciseTimer);
  loadingTimer_->setInterval(screenAnimationIntervalMs(this));
  QObject::connect(loadingTimer_, &QTimer::timeout, this, [this] {
    loadingPhase_ = std::fmod(static_cast<qreal>(loadingClock_.elapsed()) / 1200.0, 1.0);
    diag::updateViewport(viewport());
  });
  // Caret blink, unified with the source editor's cadence (cursorFlashTime/2). The timer only
  // runs while focused with an active caret and no composition; each toggle dirties nothing but
  // the caret rect. Offscreen tests never gain focus, so the caret stays deterministically on.
  cursorTimer_ = new QTimer(this);
  cursorTimer_->setObjectName(QStringLiteral("caretBlink"));
  cursorTimer_->setInterval(qMax(0, QApplication::cursorFlashTime() / 2));
  QObject::connect(cursorTimer_, &QTimer::timeout, this, &EditorView::onCaretTimerTick);
  caretResetClock_.start();
  caretFrameClock_.start();

  focusOpacityTimer_ = new QTimer(this);
  focusOpacityTimer_->setObjectName(QStringLiteral("focusOpacity"));
  focusOpacityTimer_->setTimerType(Qt::PreciseTimer);
  QObject::connect(focusOpacityTimer_, &QTimer::timeout, this, &EditorView::onFocusOpacityTick);

  smoothScroll_.setAfterStepCallback([this] {
    updateCodeControls();
    updateTableToolbar();
  });

  codeCopyButton_ = new CodeCopyButton(viewport());
  retranslateAccessibility();
  connect(codeCopyButton_, &QToolButton::clicked, this, [this] {
    const auto* code = document_ ? document_->node(codeCopyButton_->blockId()) : nullptr;
    if (code && code->type() == BlockType::CodeFence && ClipboardController::copyPlainText(code->literal()))
      codeCopyButton_->showCopied();
  });
  codeLanguageEditor_ = new CodeLanguageEditor(viewport(), this);
  codeLanguageEditor_->setTheme(theme_);
  codeLanguageEditor_->setSuggestions({
      QStringLiteral("bash"),        QStringLiteral("c"),          QStringLiteral("cpp"),
      QStringLiteral("csharp"),      QStringLiteral("css"),        QStringLiteral("go"),
      QStringLiteral("html"),        QStringLiteral("ini"),        QStringLiteral("java"),
      QStringLiteral("javascript"),  QStringLiteral("json"),       QStringLiteral("kotlin"),
      QStringLiteral("lua"),         QStringLiteral("markdown"),   QStringLiteral("mermaid"),
      QStringLiteral("objective-c"), QStringLiteral("pascal"),     QStringLiteral("pegjs"),
      QStringLiteral("perl"),        QStringLiteral("perl6"),      QStringLiteral("pgp"),
      QStringLiteral("php"),         QStringLiteral("powershell"), QStringLiteral("python"),
      QStringLiteral("qml"),         QStringLiteral("r"),          QStringLiteral("ruby"),
      QStringLiteral("rust"),        QStringLiteral("sql"),        QStringLiteral("swift"),
      QStringLiteral("text"),        QStringLiteral("toml"),       QStringLiteral("typescript"),
      QStringLiteral("xml"),         QStringLiteral("yaml"),
  });
  connect(codeLanguageEditor_, &CodeLanguageEditor::languageCommitted, this, &EditorView::codeLanguageCommitted);

  tableToolbar_ = new TableToolbar(viewport(), this);
  tableToolbar_->setTheme(theme_);
  connect(tableToolbar_, &TableToolbar::columnAlignmentRequested, this, &EditorView::tableColumnAlignmentRequested);
  connect(tableToolbar_, &TableToolbar::moreActionsRequested, this, &EditorView::tableMoreActionsRequested);
  connect(tableToolbar_, &TableToolbar::deleteRequested, this, &EditorView::tableDeleteRequested);
  connect(tableToolbar_, &TableToolbar::resizeRequested, this, &EditorView::tableResizeRequested);

  connect(verticalScrollBar(), &QScrollBar::valueChanged, this, [this] {
    if (!blockInteractionActive())
      cancelBlockInteraction();
    clearHtmlHover();
    updateCodeControls();
    updateTableToolbar();
  });
  connect(verticalScrollBar(), &QScrollBar::sliderPressed, this, [this] { stopScrollAnimation(); });

  viewportEstimateTimer_ = new QTimer(this);
  viewportEstimateTimer_->setObjectName(QStringLiteral("viewportEstimates"));
  viewportEstimateTimer_->setSingleShot(true);
  connect(viewportEstimateTimer_, &QTimer::timeout, this, &EditorView::refreshViewportEstimates);
  viewportPrefetchTimer_ = new QTimer(this);
  viewportPrefetchTimer_->setObjectName(QStringLiteral("viewportPrefetch"));
  viewportPrefetchTimer_->setSingleShot(true);
  connect(viewportPrefetchTimer_, &QTimer::timeout, this, &EditorView::prefetchViewport);
}

void EditorView::queueResourceRefresh() {
  resourcesDirty_ = true;
  scheduleResourceRefresh();
}

void EditorView::scheduleResourceRefresh() {
  if (!resourcesDirty_ || resourceRefreshQueued_ || !isVisible() || loading_ || !document_ || !layout_)
    return;
  resourceRefreshQueued_ = true;
  // Show must not synchronously rebuild the old theme: QStackedWidget shows a
  // page before currentChanged lets its owner install the deferred snapshot.
  // Keep one callback at most, and recheck visibility when it is dispatched.
  QTimer::singleShot(0, this, [this] {
    resourceRefreshQueued_ = false;
    refreshPendingResources();
  });
}

void EditorView::refreshPendingResources() {
  if (!resourcesDirty_ || !isVisible() || loading_ || !document_ || !layout_)
    return;
  PerfTimer perf("view.refreshResources");
  // A resource can finish while rebuilding (e.g. first diagram/font use). Clear
  // before work so a new notification survives and schedules another pass.
  resourcesDirty_ = false;
  const auto previousScroll = scrollY();
  DocumentLayout::ResourceRefreshResult result;
  {
    ScopedViewportPin pin(*this);
    result = layout_->refreshResources(theme_, selection_, livePreview_);
  }
  if (result.needsRebuild) {
    setDocument(*document_, documentPath_, true);
    return;
  }
  if (!result.updatedBlocks)
    return;
  blockBuiltAt_.clear();
  updateCursorHitFromPosition();
  updateTableToolbar();
  if (previousScroll != scrollY()) {
    diag::updateViewport(viewport());
  } else {
    auto dirty = result.dirty.translated(0, -scrollY()).adjusted(-3, -3, 3, 3).toAlignedRect();
    dirty = uniteDocumentRectDirty(dirty, lastPaintedCaretDocumentRect_, scrollY(), viewport()->size());
    dirty = uniteDocumentRectDirty(dirty, effectiveCursorRect(), scrollY(), viewport()->size());
    diag::updateViewport(viewport(), dirty);
  }
}

void EditorView::setDocument(const MarkdownDocument& document, QString documentPath, bool cooperative) {
  cancelBlockInteraction();
  resetSelectionDrag();
  cooperative = cooperative || livePreview_;
  if (document_ != &document || documentPath_ != documentPath) {
    footnoteOrigin_ = {};
    layoutReadingPosition_.reset();
    previewFrame_ = {};
    previewFramePosition_ = {};
    stopScrollAnimation();
    resetVisualCaret();
    focusBlockOpacity_.clear();
    if (focusOpacityTimer_)
      focusOpacityTimer_->stop();
    lastFocusActiveBlock_ = {};
  }
  if (livePreview_ && !layoutReadingPosition_)
    layoutReadingPosition_ = qMakePair(previewFramePosition_, CursorPosition{});
  cssPaintContext_.clear();
  cssPaintTimer_->stop();
  if (document_ != &document || documentPath_ != documentPath) {
    openSequenceMenus_.clear();
    viewportScrollRemainder_ = 0.0;
  }
  document_ = &document;
  documentPath_ = std::move(documentPath);
  blockBuiltAt_.clear(); // fresh document: every block's build stamp is stale
  if (cooperative) {
    layoutBuildRevision_ = document.revision();
    ++layoutBuildGeneration_;
    layoutBuildTask_ = {};
    if (layoutBuild_)
      retireLayout(std::move(layoutBuild_));
    layoutBuild_ = std::make_unique<DocumentLayout>();
    layoutBuild_->setCodeFenceScroll(codeFenceScroll_);
    layoutBuild_->setMermaidRenderCache(&mermaidCache_);
    layoutBuild_->setEditingHtmlBlock(editingHtmlBlockId_);
    const auto size = themeViewportSize();
    theme_.updateForViewport(size.width(), size.height());
    layoutBuildTheme_ = theme_.detachedPrototype();
    layoutBuildTask_ = prepareLayoutBuild(document);
    setLoading(true);
    emit layoutBusyChanged(true);
    const auto generation = layoutBuildGeneration_, revision = document.revision();
    QTimer::singleShot(0, this, [this, generation, revision] { advanceLayoutBuild(generation, revision); });
    return;
  }
  rebuildLayout();
  updateTableToolbar();
  requestInitialCursor();
}

void EditorView::setLivePreview(bool enabled) {
  if (livePreview_ == enabled)
    return;
  livePreview_ = enabled;
  if (enabled)
    cancelBlockInteraction();
  if (enabled)
    stopScrollAnimation();
  if (!enabled) {
    if (!isLayoutPending())
      layoutReadingPosition_.reset();
    previewFrame_ = {};
    previewFramePosition_ = {};
  }
  setLoading(loading_);
  viewport()->update();
}

ViewportPosition EditorView::lastPresentedViewportPosition() const {
  return livePreview_ ? previewFramePosition_ : viewportPosition();
}

void EditorView::mapPreviewReadingPosition(const SourceTextChange& change) {
  if (!livePreview_)
    return;
  const auto map = [&](ViewportPosition& position) { position.sourceOffset = change.mapOffset(position.sourceOffset); };
  map(previewFramePosition_);
  if (layoutReadingPosition_)
    map(layoutReadingPosition_->first);
}

void EditorView::retireLayout(std::unique_ptr<DocumentLayout> layout) {
  if (!layout)
    return;
  auto* timer = new QTimer(qApp);
  const auto retired = std::shared_ptr<DocumentLayout>(std::move(layout));
  connect(timer, &QTimer::timeout, timer, [retired, timer] {
    if (!retired->releaseDetails()) {
      timer->stop();
      timer->deleteLater();
    }
  });
  timer->start(0);
}

CooperativeTask EditorView::prepareLayoutBuild(const MarkdownDocument& document) {
  auto task = layoutBuild_->rebuildSteps(document, *layoutBuildTheme_, viewport()->width(), selection_, documentPath_,
                                         DocumentLayout::BuildPolicy::Lazy);
  while (task.resumeFor(0))
    co_yield nullptr;
  if (!livePreview_)
    co_return;
  // Materialize the destination before publication. A single HTML container
  // can own thousands of Markdown children; promoting it after publication
  // would put the entire cost back into the GUI-thread commit.
  for (;;) {
    const auto position = layoutReadingPosition_ ? layoutReadingPosition_->first : previewFramePosition_;
    const auto& nodes = document.root().children();
    if (nodes.empty())
      co_return;
    const auto offset = qMax<qsizetype>(0, position.sourceOffset);
    const auto next = std::lower_bound(nodes.begin(), nodes.end(), offset, [](const auto& node, qsizetype value) {
      return node->sourceRange().byteEnd < value;
    });
    const auto* node = (next == nodes.end() ? nodes.back() : *next).get();
    const auto index = layoutBuild_->topLevelIndexFor(node->id());
    if (index >= 0) {
      auto build = layoutBuild_->ensureBuiltSteps(index, index, *layoutBuildTheme_);
      while (build.resumeFor(0))
        co_yield nullptr;
      const auto* block = layoutBuild_->block(node->id());
      const auto top = block ? block->rect().top() - position.screenOffset : layoutBuild_->slotTop(index);
      const auto range = layoutBuild_->slotRangeOverlappingY(top - 80, top + viewport()->height() + 80);
      auto visible = layoutBuild_->ensureBuiltSteps(range.first, range.second, *layoutBuildTheme_);
      while (visible.resumeFor(0))
        co_yield nullptr;
    }
    const auto latest = layoutReadingPosition_ ? layoutReadingPosition_->first : previewFramePosition_;
    if (latest.sourceOffset == position.sourceOffset && latest.screenOffset == position.screenOffset)
      break;
  }
}

void EditorView::advanceLayoutBuild(quint64 generation, quint64 revision) {
  if (generation != layoutBuildGeneration_ || !layoutBuild_)
    return;
  if (!document_ || document_->revision() != revision) {
    layoutBuildTask_ = {};
    retireLayout(std::move(layoutBuild_));
    setLoading(false);
    emit layoutBusyChanged(false);
    return;
  }
  bool pending;
  {
    // Stack-based performance scopes must end before yielding to other views.
    ThemePerfScope performance(ThemePerfStage::Layout);
    pending = layoutBuildTask_.resumeFor(4);
  }
  if (pending) {
    QTimer::singleShot(0, this, [this, generation, revision] { advanceLayoutBuild(generation, revision); });
    return;
  }
  layoutBuildTask_ = {};
  const QScopedValueRollback<bool> publishing(publishingLayout_, true);
  theme_ = std::move(*layoutBuildTheme_);
  layoutBuildTheme_.reset();
  retireLayout(std::move(layout_));
  layout_ = std::move(layoutBuild_);
  {
    ScopedViewportPin pin(*this);
    if (!livePreview_ && selection_.focus.isValid()) {
      const auto index = layout_->topLevelIndexFor(selection_.focus.blockId);
      if (index >= 0)
        layout_->ensureBuilt(index, index, theme_);
    }
  }
  if (layoutReadingPosition_) {
    const auto position = std::exchange(layoutReadingPosition_, {});
    restoreViewportPosition(position->first, position->second);
  } else {
    ensureVisibleBuilt();
  }
  if (selection_.focus.isValid()) {
    cursorHit_ = editor_geometry::hitForCursorPosition(*layout_, theme_, selection_.focus);
    cursorVisible_ = cursorHit_.isValid();
    ensureHorizontalCursorVisible();
  }
  setLoading(false);
  updateCodeControls();
  updateTableToolbar();
  viewport()->update();
  emit layoutBusyChanged(false);
  requestInitialCursor();
  inputMethodState_.schedule();
  emit layoutReady();
}

void EditorView::setLoading(bool loading) {
  loading = loading || isLayoutPending();
  if (loading)
    codeCopyButton_->hide();
  if (loading_ != loading) {
    loading_ = loading;
    if (!loading_) {
      queueResourceRefresh(); // Also consume deferred updates if an open was cancelled.
    }
    diag::updateViewport(viewport());
  }
  if (loading_ && (!livePreview_ || previewFrame_.isNull())) {
    if (!loadingTimer_->isActive()) {
      loadingPhase_ = 0.0;
      loadingClock_.start();
      loadingTimer_->setInterval(screenAnimationIntervalMs(this));
      loadingTimer_->start();
    }
  } else {
    loadingTimer_->stop();
  }
}

bool EditorView::refreshBlock(NodeId blockId, const MarkdownDocument& document) {
  PerfTimer perf("view.refreshBlock");
  if (!layout_ || isLayoutPending() || document_ != &document) {
    return false;
  }

  // Rebuild inside a viewport pin: an edit that changes a block's height reflows every block below
  // it and changes totalHeight, which must never move what the user is looking at. The pin
  // re-derives the scrollbar value at scope exit, so the dirty rects below are computed against the
  // final scroll offset (a no-op when nothing above the viewport moved).
  DocumentLayout::BlockRebuildResult result;
  const std::optional<TypewriterCaretRow> caretRow = typewriterCaretRow();
  {
    ScopedViewportPin pin(*this);
    const auto it = blockBuiltAt_.constFind(blockId);
    const bool current = it != blockBuiltAt_.constEnd() && sameSelectionRange(it.value().selection, selection_) &&
                         it.value().revision == document.revision();
    if (!current) {
      result = layout_->rebuildBlock(blockId, document, theme_, selection_);
      if (!result.rebuilt) {
        return false; // pin reconciles (nothing moved); caller falls back to setDocument
      }
      blockBuiltAt_[blockId] = {selection_, document.revision()};
    }
    // else: already built with the current selection + revision (the immediate selection refresh,
    // same keystroke) — skip the O(block) rebuildBlock; the caret/fence/dirty work below still runs.
  }

  updateCursorHitFromPosition(caretRow);
  // Typing in a wrap-OFF code fence grows the line at its natural width; once the caret crosses the
  // visible window's right edge it would otherwise scroll off-screen. setCursorHit/rebuildLayout
  // already follow, but the per-keystroke refresh path needs the same horizontal keep-visible.
  ensureHorizontalCursorVisible();
  updateTableToolbar();
  QRect dirty;
  addRebuildDirtyRect(dirty, result, documentViewportRect(), scrollY(), viewport()->size());
  const QRectF badgeRect = headingBadgeViewportRectForBlock(selection_.focus.blockId);
  if (!badgeRect.isEmpty()) {
    dirty = dirty.united(badgeRect.adjusted(-2, -2, 2, 2).toAlignedRect());
  }
  // The caret may sit outside the refreshed block (e.g. on the virtual trailing
  // paragraph below the last block). Dirty both the new caret position (to draw
  // it) and the previously painted one (to erase the ghost on move).
  dirty = uniteDocumentRectDirty(dirty, effectiveCursorRect(), scrollY(), viewport()->size());
  dirty = uniteDocumentRectDirty(dirty, lastPaintedCaretDocumentRect_, scrollY(), viewport()->size());
  if (dirty.isEmpty()) {
    dirty = viewport()->rect();
  }
  diag::updateViewport(viewport(), dirty);
  return true;
}

bool EditorView::refreshBlocks(const QVector<NodeId>& blockIds, const MarkdownDocument& document) {
  return refreshBlocksInternal(blockIds, document, /*forceRebuild=*/false);
}

// forceRebuild skips the BuiltStamp coalescing check. Keystroke refreshes (force=false) rely on the
// stamp to avoid re-running the O(block) rebuild for the same {selection, revision}. But
// refreshVisibleBlocks exists precisely for callers whose visible output depends on state OUTSIDE
// the stamp's key — spell-check enablement, markdown/convertOnRendering, codeBlockWrap, an async
// mermaid render arriving — so its blocks must rebuild even when the stamp says "current".
bool EditorView::refreshBlocksInternal(const QVector<NodeId>& blockIds, const MarkdownDocument& document,
                                       bool forceRebuild, DocumentLayout::BlockUpdateReason reason) {
  PerfTimer perf("view.refreshBlocks");
  if (!layout_ || isLayoutPending() || document_ != &document) {
    return false;
  }

  // Rebuild every block inside one viewport pin (the suffix shift from each rebuild accumulates),
  // then compute dirty rects against the reconciled scroll offset.
  QVector<DocumentLayout::BlockRebuildResult> results;
  const std::optional<TypewriterCaretRow> caretRow = typewriterCaretRow();
  {
    ScopedViewportPin pin(*this);
    const quint64 revision = document.revision();
    for (NodeId blockId : blockIds) {
      const auto it = blockBuiltAt_.constFind(blockId);
      if (!forceRebuild && it != blockBuiltAt_.constEnd() && sameSelectionRange(it.value().selection, selection_) &&
          it.value().revision == revision) {
        continue; // already built with the current selection + revision — skip the O(block) rebuild
      }
      const DocumentLayout::BlockRebuildResult result =
          layout_->rebuildBlock(blockId, document, theme_, selection_, reason);
      if (!result.rebuilt) {
        return false;
      }
      results.append(result);
      blockBuiltAt_[blockId] = {selection_, revision};
    }
  }

  QRect dirty;
  for (const DocumentLayout::BlockRebuildResult& result : results) {
    addRebuildDirtyRect(dirty, result, documentViewportRect(), scrollY(), viewport()->size());
  }
  const QRectF badgeRect = headingBadgeViewportRectForBlock(selection_.focus.blockId);
  if (!badgeRect.isEmpty()) {
    dirty = dirty.united(badgeRect.adjusted(-2, -2, 2, 2).toAlignedRect());
  }
  updateCursorHitFromPosition(caretRow);
  updateTableToolbar();
  if (reason != DocumentLayout::BlockUpdateReason::Representation)
    ensureCursorVisible();
  // Include the caret so a caret outside the refreshed blocks (e.g. on the
  // virtual trailing paragraph below the last block) repaints too — both the
  // new position (to draw) and the previous one (to erase the ghost on move).
  dirty = uniteDocumentRectDirty(dirty, effectiveCursorRect(), scrollY(), viewport()->size());
  dirty = uniteDocumentRectDirty(dirty, lastPaintedCaretDocumentRect_, scrollY(), viewport()->size());
  diag::updateViewport(viewport(), dirty.isEmpty() ? viewport()->rect() : dirty);
  return true;
}

bool EditorView::refreshTopLevelRange(TopLevelRangeChange range, const MarkdownDocument& document,
                                      bool preserveViewport) {
  PerfTimer perf("view.refreshTopLevelRange");
  if (!layout_ || isLayoutPending() || document_ != &document) {
    return false;
  }
  if (livePreview_ && !layout_->supportsLocalRangeRebuild(range, document))
    return false; // The caller schedules a cancellable cooperative replacement.

  // Rebuild the changed range inside a viewport pin, then dirty against the reconciled offset.
  DocumentLayout::RangeRebuildResult result;
  const std::optional<TypewriterCaretRow> caretRow = typewriterCaretRow();
  {
    ScopedViewportPin pin(*this);
    result = layout_->rebuildTopLevelRange(range, document, theme_, selection_);
    if (!result.rebuilt) {
      return false;
    }
  }

  updateCursorHitFromPosition(caretRow);
  updateCodeControls();
  updateTableToolbar();
  if (!preserveViewport)
    ensureCursorVisible();
  QRect dirty;
  addRebuildDirtyRect(dirty, result, documentViewportRect(), scrollY(), viewport()->size());
  const QRectF badgeRect = headingBadgeViewportRectForBlock(selection_.focus.blockId);
  if (!badgeRect.isEmpty()) {
    dirty = dirty.united(badgeRect.adjusted(-2, -2, 2, 2).toAlignedRect());
  }
  // Structural range rebuilds (undo/redo of a block move/delete) can relocate the caret well
  // outside the range's {old, new, shifted} rects — e.g. onto the trailing paragraph after the
  // caret block was removed. Dirty both caret positions like refreshBlock does, or the old caret
  // pixels survive as a ghost.
  dirty = uniteDocumentRectDirty(dirty, effectiveCursorRect(), scrollY(), viewport()->size());
  dirty = uniteDocumentRectDirty(dirty, lastPaintedCaretDocumentRect_, scrollY(), viewport()->size());
  diag::updateViewport(viewport(), dirty.isEmpty() ? viewport()->rect() : dirty);
  return true;
}

void EditorView::setZoomPercent(int percent) {
  theme_.setZoomPercent(percent);
  applyScrollBarStyle();
  syncViewportBackground();
  rebuildLayout();
}

void EditorView::setFontSizePx(int px) {
  theme_.setFontSizePx(px);
  rebuildLayout();
}

void EditorView::setContentWidthPx(int px) {
  theme_.setContentWidthPx(px);
  rebuildLayout();
}

void EditorView::syncViewportBackground() {
  viewport()->setPalette(QPalette(theme_.backgroundColor()));
  // paintEvent fills every dirty pixel before drawing the page. Solid themes
  // need no repeated paint of the splitter/stack/window below a caret update.
  viewport()->setAttribute(Qt::WA_OpaquePaintEvent, theme_.viewportBackgroundColor().alpha() == 255);
}

void EditorView::setTheme(RenderTheme theme) {
  PerfTimer perf("theme.setView");
  cssPaintContext_.clear();
  cssPaintTimer_->stop();
  const int zoom = theme_.zoomPercent();
  const int fontSize = theme_.fontSizePx();
  const int contentWidth = theme_.contentWidthPx();
  theme.reuseDocumentSemantics(theme_);
  theme_ = std::move(theme);
  theme_.setZoomPercent(zoom);
  theme_.setFontSizePx(fontSize);
  theme_.setContentWidthPx(contentWidth);
  applyScrollBarStyle();
  if (codeLanguageEditor_)
    codeLanguageEditor_->setTheme(theme_);
  if (tableToolbar_)
    tableToolbar_->setTheme(theme_);
  syncViewportBackground();
  rebuildLayout();
  emit themeChanged(theme_);
}

// Stores the selection and does what follows a change of the caret or the selection, always in
// this order: the caret blink starts over, the blocks whose look depends on the selection are
// laid out again (which also brings the hit test up to date), the caret is scrolled into view,
// and the table toolbar follows it.
//
// `hitIsFresh` says the hit test was just made for this caret, as it is after a click. Only then
// is the caret also revealed inside an unwrapped code fence: that reads the hit's rectangle, and
// a hit made for an earlier caret can name a block of a layout that no longer exists.
void EditorView::adoptSelection(SelectionRange selection, bool hitIsFresh) {
  const SelectionRange previousSelection = selection_;
  selection_ = selection;
  resetCaretBlink();
  refreshInlineProjectionForSelectionChange(previousSelection);
  updateVisualCaretTarget();
  syncFocusOpacityTransitions();
  if (hitIsFresh) {
    ensureHorizontalCursorVisible();
  }
  ensureCursorVisible();
  updateTableToolbar();
}

void EditorView::setCursorHit(HitTestResult hit) {
  PerfTimer perf("view.setCursorHit");
  resetSelectionDrag();
  cursorHit_ = hit;
  adoptSelection({hit.cursorPosition(), hit.cursorPosition()}, true);
}

void EditorView::setCursorPosition(CursorPosition position) {
  // A collapsed selection echoed by the controller is still part of the drag.
  // The pointer can cross the anchor and continue in the opposite direction.
  if (dragState_ == DragState::Dragging && selection_.isCollapsed() && position == selection_.focus)
    return;
  resetSelectionDrag();
  if (layoutBuild_) {
    // Only the selection is stored here: the document is being re-laid out, and setDocument
    // starts from the selection once the layout exists.
    selection_ = {position, position};
    if (document_)
      setDocument(*document_, documentPath_, true);
    return;
  }
  adoptSelection({position, position});
}

void EditorView::setSelectionRange(SelectionRange selection) {
  if (dragState_ != DragState::Idle && sameSelectionRange(selection_, selection)) {
    return;
  }
  resetSelectionDrag();
  applySelectionRange(selection);
}

void EditorView::setEditingHtmlBlock(NodeId id, CursorPosition cursor) {
  if (editingHtmlBlockId_ == id) {
    if (cursor.isValid())
      setCursorPosition(cursor);
    return;
  }
  // Switching representation must not follow the previous block's caret or
  // publish geometry for the new caret against the old HTML preview.
  const ScopedViewportPin pin(*this, id.isValid() ? id : selection_.focus.blockId);
  const auto previousId = editingHtmlBlockId_;
  const auto previousSelection = selection_;
  editingHtmlBlockId_ = id;
  if (cursor.isValid()) {
    // The selection is stored without the usual follow-up: scrolling to the caret has to wait
    // until the block below is shown in its new representation.
    selection_ = {cursor, cursor};
    resetCaretBlink();
  }
  if (layout_) {
    layout_->setEditingHtmlBlock(id);
  }
  clearHtmlHover();
  if (document_) {
    QVector<NodeId> dirty;
    addSelectionBlocks(dirty, previousSelection);
    addSelectionBlocks(dirty, selection_);
    for (const auto blockId : {previousId, id})
      if (blockId.isValid() && !dirty.contains(blockId))
        dirty.append(blockId);
    if (!refreshBlocksInternal(dirty, *document_, true, DocumentLayout::BlockUpdateReason::Representation))
      rebuildLayout(true);
  }
}

void EditorView::applySelectionRange(SelectionRange selection) {
  if (layoutBuild_) {
    // Only the selection is stored here: the document is being re-laid out, and setDocument
    // starts from the selection once the layout exists.
    selection_ = selection;
    if (document_)
      setDocument(*document_, documentPath_, true);
    return;
  }
  if (dragState_ == DragState::Dragging) {
    // While the mouse drags a selection the caret stays hidden, so only the selection is stored
    // and the covered area repainted.
    selection_ = selection;
    cursorVisible_ = false;
    cursorTimer_->stop();
    diag::updateViewport(viewport());
    updateTableToolbar();
    return;
  }
  adoptSelection(selection);
}

void EditorView::setEditingLocked(bool locked) {
  if (editingLocked_ == locked) {
    return;
  }
  editingLocked_ = locked;
  if (locked)
    cancelBlockInteraction();
  setAttribute(Qt::WA_InputMethodEnabled, !locked);
  if (locked) {
    resetComposition();
    // Hide editing controls while keeping selection and copying available.
    cursorVisible_ = false;
    caretBlinkOn_ = false;
    caretOpacity_ = 0.0;
    resetVisualCaret();
    if (cursorTimer_) {
      cursorTimer_->stop();
    }
    if (tableToolbar_) {
      tableToolbar_->forceHide();
    }
    updateCodeControls();
  } else {
    updateCursorHitFromPosition();
    requestInitialCursor();
    resetCaretBlink();
  }
  viewport()->update();
}

void EditorView::requestInitialCursor() {
  if (hasFocus() && !editingLocked_ && !layoutBuild_ && !selection_.focus.isValid() && document_ &&
      document_->markdownText().isEmpty())
    emit initialCursorRequested();
}

void EditorView::setSmoothAnimationsEnabled(bool enabled) {
  if (smoothAnimationsEnabled_ == enabled) {
    return;
  }
  smoothAnimationsEnabled_ = enabled;
  viewport()->setProperty("muffinSmoothAnimations", enabled);
  smoothScroll_.setEnabled(enabled);
  if (!enabled) {
    resetVisualCaret();
    focusBlockOpacity_.clear();
    if (focusOpacityTimer_) {
      focusOpacityTimer_->stop();
    }
    if (blockHandleFadeTimer_) {
      blockHandleFadeTimer_->stop();
    }
    blockHandleOpacity_ = 1.0;
    blockHandleFadeTarget_ = 1.0;
    caretOpacity_ = caretBlinkOn_ ? 1.0 : 0.0;
  }
  resetCaretBlink();
  diag::updateViewport(viewport());
}

void EditorView::resetVisualCaret() {
  visualCaretDocumentRect_ = {};
  hasVisualCaret_ = false;
  caretGliding_ = false;
}

void EditorView::updateVisualCaretTarget() {
  if (!cursorVisible_ || !cursorHit_.isValid()) {
    resetVisualCaret();
    return;
  }
  const QRectF raw = effectiveCursorRect();
  if (raw.isEmpty()) {
    resetVisualCaret();
    return;
  }
  const QRectF target(raw.left(), raw.top(), 1.8, qBound<qreal>(14.0, raw.height(), 96.0));
  if (!smoothAnimationsEnabled_ || !hasVisualCaret_ || !preedit_.isEmpty() || !isVisible() || !hasFocus()) {
    visualCaretDocumentRect_ = target;
    hasVisualCaret_ = true;
    caretGliding_ = false;
    return;
  }
  const qreal dx = target.left() - visualCaretDocumentRect_.left();
  const qreal dy = target.top() - visualCaretDocumentRect_.top();
  const qreal dist = std::hypot(dx, dy);
  if (dist < 0.5 || dist > 260.0 || std::abs(dy) > qMax<qreal>(120.0, viewport()->height() * 0.45)) {
    visualCaretDocumentRect_ = target;
    caretGliding_ = false;
    return;
  }
  caretGliding_ = true;
  caretFrameClock_.start();
  if (cursorTimer_) {
    cursorTimer_->setTimerType(Qt::PreciseTimer);
    cursorTimer_->setInterval(screenAnimationIntervalMs(this));
    if (!cursorTimer_->isActive()) {
      cursorTimer_->start();
    }
  }
}

void EditorView::onCaretTimerTick() {
  if (!smoothAnimationsEnabled_) {
    caretBlinkOn_ = !caretBlinkOn_;
    caretOpacity_ = caretBlinkOn_ ? 1.0 : 0.0;
    QRect dirty = uniteDocumentRectDirty({}, lastPaintedCaretDocumentRect_, scrollY(), viewport()->size());
    dirty = uniteDocumentRectDirty(dirty, effectiveCursorRect(), scrollY(), viewport()->size());
    if (!dirty.isEmpty()) {
      diag::updateViewport(viewport(), dirty);
    }
    return;
  }

  const qreal dtMs = qBound<qreal>(1.0, static_cast<qreal>(caretFrameClock_.restart()), 50.0);
  bool needsRepaint = false;

  if (caretGliding_) {
    const QRectF raw = effectiveCursorRect();
    if (!cursorVisible_ || !cursorHit_.isValid() || raw.isEmpty()) {
      resetVisualCaret();
    } else {
      const QRectF target(raw.left(), raw.top(), 1.8, qBound<qreal>(14.0, raw.height(), 96.0));
      constexpr qreal kGlideTauMs = 22.0;
      const qreal alpha = 1.0 - std::exp(-dtMs / kGlideTauMs);
      const qreal nextX = visualCaretDocumentRect_.left() + (target.left() - visualCaretDocumentRect_.left()) * alpha;
      const qreal nextY = visualCaretDocumentRect_.top() + (target.top() - visualCaretDocumentRect_.top()) * alpha;
      const qreal nextH =
          visualCaretDocumentRect_.height() + (target.height() - visualCaretDocumentRect_.height()) * alpha;
      if (std::abs(target.left() - nextX) < 0.35 && std::abs(target.top() - nextY) < 0.35 &&
          std::abs(target.height() - nextH) < 0.5) {
        visualCaretDocumentRect_ = target;
        caretGliding_ = false;
      } else {
        visualCaretDocumentRect_ = QRectF(nextX, nextY, 1.8, nextH);
      }
      needsRepaint = true;
    }
  }

  const int flashMs = QApplication::cursorFlashTime();
  qreal nextOpacity = 1.0;
  if (flashMs <= 0 || !hasFocus() || !preedit_.isEmpty() || editingLocked_) {
    nextOpacity = 1.0;
    if (!caretGliding_ && cursorTimer_) {
      cursorTimer_->stop();
    }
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
    caretBlinkOn_ = caretOpacity_ > 0.01;
    needsRepaint = true;
  }

  if (needsRepaint) {
    QRect dirty = uniteDocumentRectDirty({}, lastPaintedCaretDocumentRect_, scrollY(), viewport()->size());
    dirty = uniteDocumentRectDirty(dirty, caretGliding_ ? visualCaretDocumentRect_ : effectiveCursorRect(), scrollY(),
                                   viewport()->size());
    if (!dirty.isEmpty()) {
      diag::updateViewport(viewport(), dirty);
    }
  }
}

void EditorView::resetCaretBlink() {
  inputMethodState_.schedule();
  caretResetClock_.start();
  caretFrameClock_.start();
  caretBlinkOn_ = true;
  caretOpacity_ = 1.0;
  if (editingLocked_) {
    cursorTimer_->stop(); // 锁定编辑: the caret stays hidden even when the view has focus
    return;
  }
  // Flash time 0 means "no blinking" (accessibility); no focus means no blink (offscreen tests
  // stay deterministic); an active composition replaces the caret entirely.
  const int flashMs = QApplication::cursorFlashTime();
  if (smoothAnimationsEnabled_) {
    cursorTimer_->setTimerType(Qt::PreciseTimer);
    cursorTimer_->setInterval(screenAnimationIntervalMs(this));
    if (hasFocus() && preedit_.isEmpty() && (flashMs > 0 || caretGliding_)) {
      if (!cursorTimer_->isActive()) {
        cursorTimer_->start();
      }
    } else {
      cursorTimer_->stop();
    }
  } else {
    cursorTimer_->setTimerType(Qt::CoarseTimer);
    cursorTimer_->setInterval(qMax(0, flashMs / 2));
    if (hasFocus() && flashMs > 0 && preedit_.isEmpty()) {
      cursorTimer_->start();
    } else {
      cursorTimer_->stop();
    }
  }
}

void EditorView::clearCursor() {
  inputMethodState_.schedule();
  selection_ = {};
  preDragSelection_ = {};
  cursorHit_ = {};
  cursorVisible_ = false;
  cursorTimer_->stop();
  lastPaintedCaretDocumentRect_ = {};
  resetVisualCaret();
  syncFocusOpacityTransitions();
  resetSelectionDrag();
  updateCodeControls();
  updateTableToolbar();
  diag::updateViewport(viewport());
}

void EditorView::setCodeLanguageSuggestions(QStringList languages) {
  if (codeLanguageEditor_) {
    codeLanguageEditor_->setSuggestions(std::move(languages));
  }
}

void EditorView::setFocusMode(bool enabled) {
  if (focusMode_ == enabled) {
    return;
  }
  focusMode_ = enabled;
  syncFocusOpacityTransitions();
  if (!smoothAnimationsEnabled_) {
    diag::updateViewport(viewport());
  }
}

void EditorView::syncFocusOpacityTransitions() {
  constexpr qreal kDimmedOpacity = 0.35;
  const NodeId activeTopLevel = (focusMode_ && selection_.focus.isValid() && layout_)
                                    ? layout_->topLevelBlockIdFor(selection_.focus.blockId)
                                    : NodeId();
  if (activeTopLevel == lastFocusActiveBlock_ && focusMode_ == lastFocusModeEnabled_) {
    return;
  }
  const NodeId prevActive = lastFocusActiveBlock_;
  const bool prevEnabled = lastFocusModeEnabled_;
  lastFocusActiveBlock_ = activeTopLevel;
  lastFocusModeEnabled_ = focusMode_;

  if (!smoothAnimationsEnabled_ || !layout_ || !isVisible()) {
    focusBlockOpacity_.clear();
    if (focusOpacityTimer_) {
      focusOpacityTimer_->stop();
    }
    diag::updateViewport(viewport());
    return;
  }

  const QVector<const BlockLayout*> visible =
      layout_->visibleBlocks(documentViewportRect().adjusted(0, -120, 0, 120), theme_);
  for (const BlockLayout* block : visible) {
    if (!block) {
      continue;
    }
    const NodeId id = block->nodeId();
    const qreal prevOpacity = focusBlockOpacity_.contains(id)
                                  ? focusBlockOpacity_.value(id)
                                  : ((prevEnabled && prevActive.isValid() && id != prevActive) ? kDimmedOpacity : 1.0);
    const qreal targetOpacity = (focusMode_ && activeTopLevel.isValid() && id != activeTopLevel) ? kDimmedOpacity : 1.0;
    if (std::abs(prevOpacity - targetOpacity) > 0.005) {
      focusBlockOpacity_.insert(id, prevOpacity);
    } else {
      focusBlockOpacity_.remove(id);
    }
  }

  if (!focusBlockOpacity_.isEmpty() && focusOpacityTimer_) {
    focusOpacityClock_.start();
    focusOpacityTimer_->setInterval(screenAnimationIntervalMs(this));
    if (!focusOpacityTimer_->isActive()) {
      focusOpacityTimer_->start();
    }
  } else if (focusOpacityTimer_) {
    focusOpacityTimer_->stop();
  }
  diag::updateViewport(viewport());
}

void EditorView::onFocusOpacityTick() {
  constexpr qreal kDimmedOpacity = 0.35;
  if (!layout_ || !isVisible() || focusBlockOpacity_.isEmpty()) {
    focusBlockOpacity_.clear();
    if (focusOpacityTimer_) {
      focusOpacityTimer_->stop();
    }
    return;
  }
  const qreal dtMs = qBound<qreal>(1.0, static_cast<qreal>(focusOpacityClock_.restart()), 50.0);
  constexpr qreal kFocusTauMs = 55.0;
  const qreal alpha = 1.0 - std::exp(-dtMs / kFocusTauMs);
  const NodeId activeTopLevel =
      (focusMode_ && selection_.focus.isValid()) ? layout_->topLevelBlockIdFor(selection_.focus.blockId) : NodeId();

  QRect dirty;
  for (auto it = focusBlockOpacity_.begin(); it != focusBlockOpacity_.end();) {
    const qreal target = (focusMode_ && activeTopLevel.isValid() && it.key() != activeTopLevel) ? kDimmedOpacity : 1.0;
    const qreal next = it.value() + (target - it.value()) * alpha;
    if (const BlockLayout* block = layout_->blockIfPromoted(it.key())) {
      const QRect viewRect =
          block->rect().translated(0, -scrollY()).adjusted(-4, -4, 4, 4).toAlignedRect() & viewport()->rect();
      if (!viewRect.isEmpty()) {
        dirty = dirty.united(viewRect);
      }
    }
    if (std::abs(target - next) < 0.006) {
      it = focusBlockOpacity_.erase(it);
    } else {
      it.value() = next;
      ++it;
    }
  }
  if (!dirty.isEmpty()) {
    diag::updateViewport(viewport(), dirty);
  }
  if (focusBlockOpacity_.isEmpty() && focusOpacityTimer_) {
    focusOpacityTimer_->stop();
  }
}

void EditorView::retranslateAccessibility() {
  // Explicit contexts keep lupdate independent of the namespace wrapper.
  setAccessibleName(QCoreApplication::translate("muffin::EditorView", "Markdown editor"));
  setAccessibleDescription(QCoreApplication::translate("muffin::EditorView", "Rendered Markdown document"));
  const auto copy = QCoreApplication::translate("muffin::MainWindow", "Copy Code Block Content");
  codeCopyButton_->setAccessibleName(copy);
  codeCopyButton_->setToolTip(copy);
}

void EditorView::changeEvent(QEvent* event) {
  QAbstractScrollArea::changeEvent(event);
  if (event->type() == QEvent::LanguageChange) {
    retranslateAccessibility();
    if (tableToolbar_)
      tableToolbar_->retranslateUi();
  }
}

bool EditorView::event(QEvent* event) {
  if (event->type() == QEvent::Show)
    scheduleResourceRefresh();
  if (event->type() == QEvent::Hide && cssPaintTimer_)
    cssPaintTimer_->stop();
  if (event->type() == QEvent::Hide && focusOpacityTimer_) {
    focusOpacityTimer_->stop();
    focusBlockOpacity_.clear();
  }
  if (event->type() == QEvent::Hide)
    stopScrollAnimation();
  if (event->type() == QEvent::Hide && viewportPrefetchTimer_)
    viewportPrefetchTimer_->stop();
  if (event->type() == QEvent::Hide)
    previewFrame_ = {}; // Inactive tabs retain their reading anchor, not a screen-sized bitmap.
  if (event->type() == QEvent::Hide || event->type() == QEvent::WindowDeactivate) {
    finishSelectionDrag();
    cancelBlockInteraction();
    cssPaintContext_.pointer.reset();
    codeCopyButton_->hide();
  }
  if (event->type() == QEvent::Leave) {
    codeCopyButton_->hide();
    cssPaintContext_.pointer.reset();
    cssPaintContext_.pressed = false;
    diag::updateViewport(viewport());
    clearHtmlHover();
    viewport()->setToolTip(QString());
  }
  if (event->type() == QEvent::KeyPress || event->type() == QEvent::ShortcutOverride) {
    auto* keyEvent = static_cast<QKeyEvent*>(event);
    if (ShortcutSettings::instance().matches(*keyEvent, QStringLiteral("edit.select_all"), QKeySequence::SelectAll)) {
      if (event->type() == QEvent::ShortcutOverride) {
        event->accept();
        return true;
      }
      return QAbstractScrollArea::event(event);
    }
    if (keyEvent->modifiers().testFlag(Qt::ControlModifier) && !keyEvent->modifiers().testFlag(Qt::AltModifier) &&
        editor_keys::isEditorOwnedCtrlKey(keyEvent->key(), keyEvent->modifiers().testFlag(Qt::ShiftModifier))) {
      if (event->type() == QEvent::ShortcutOverride) {
        event->accept();
        return true;
      }
      return QAbstractScrollArea::event(event);
    }
    if ((keyEvent->key() == Qt::Key_Tab || keyEvent->key() == Qt::Key_Backtab) &&
        keyEvent->modifiers().testFlag(Qt::ControlModifier)) {
      // Ctrl+Tab / Ctrl+Shift+Tab: the keyboard escape hatch — leave the editor for the
      // next/previous widget in the focus chain instead of editing content.
      if (event->type() == QEvent::ShortcutOverride) {
        return false;
      }
      return focusNextPrevChild(keyEvent->key() == Qt::Key_Tab);
    }
    if (keyEvent->key() == Qt::Key_Tab || keyEvent->key() == Qt::Key_Backtab) {
      // Plain Tab/Backtab is editor content (indent, cell navigation).
      event->accept();
      if (event->type() == QEvent::ShortcutOverride) {
        return true;
      }
      return QAbstractScrollArea::event(event);
    }
  }
  return QAbstractScrollArea::event(event);
}

bool EditorView::viewportEvent(QEvent* event) {
  if (event->type() == QEvent::Leave) {
    if (codeCopyButton_)
      codeCopyButton_->hide();
    if (!blockInteractionActive())
      cancelBlockInteraction();
    cssPaintContext_.pointer.reset();
    cssPaintContext_.pressed = false;
    diag::updateViewport(viewport());
  }
  return QAbstractScrollArea::viewportEvent(event);
}

void EditorView::resizeEvent(QResizeEvent* event) {
  PerfTimer perf("view.resize");
  const auto reading = livePreview_ && !layoutReadingPosition_ ? viewportPosition() : ViewportPosition{};
  QAbstractScrollArea::resizeEvent(event);
  if (livePreview_ && document_) {
    // Reflow follows the reading row, including deep inside an HTML container.
    // Its top-level container's origin and the editing caret are not anchors.
    setDocument(*document_, documentPath_, true);
    if (reading.sourceOffset >= 0)
      restoreViewportPosition(reading, {});
    return;
  }
  if (isLayoutPending() && document_) {
    setDocument(*document_, documentPath_, true);
    return;
  }
  bool stylesChanged;
  {
    PerfTimer step("view.resize.theme");
    const auto cssViewport = themeViewportSize();
    stylesChanged = theme_.updateForViewport(cssViewport.width(), cssViewport.height());
    if (stylesChanged)
      syncViewportBackground();
  }
  bool relayouted = false;
  if (layout_ && document_) {
    ScopedViewportPin pin(*this);
    layout_->setEditingHtmlBlock(editingHtmlBlockId_);
    {
      PerfTimer step("view.resize.relayout");
      relayouted = layout_->relayoutForViewportWidth(theme_, viewport()->width(), stylesChanged);
    }
    if (relayouted) {
      // Measure the screen, retaining the document's stable slot/index tree.
      // Offscreen measurements from the old width remain temporary estimates.
      const auto range = layout_->slotRangeOverlappingY(scrollY(), scrollY() + viewport()->height());
      {
        PerfTimer step("view.resize.visible");
        if (range.first >= 0)
          layout_->ensureBuilt(range.first, range.second, theme_);
      }
      {
        PerfTimer step("view.resize.cursor");
        updateCursorHitFromPosition();
      }
      diag::updateViewport(viewport());
    }
  }
  if (!relayouted) {
    rebuildLayout(true);
  }
  // New resize events supersede unfinished estimate work. No full-document pass
  // runs in the native resize handler, or in one long pause after mouse release.
  if (layout_ && layout_->hasPendingViewportEstimates())
    viewportEstimateTimer_->start(80);
  updateCodeControls();
  updateTableToolbar();
  if (typewriterMode_ && cursorHit_.isValid()) {
    scrollToCursorCentered();
  }
}

void EditorView::refreshViewportEstimates() {
  if (!document_ || loading_ || !layout_ || !layout_->hasPendingViewportEstimates())
    return;
  {
    ScopedViewportPin pin(*this);
    layout_->refreshViewportEstimates(theme_);
  }
  ensureVisibleBuilt();
  updateCursorHitFromPosition();
  updateCodeControls();
  updateTableToolbar();
  diag::updateViewport(viewport());
  if (layout_->hasPendingViewportEstimates())
    viewportEstimateTimer_->start(8);
}

void EditorView::wheelEvent(QWheelEvent* event) {
  const QPoint delta = event->pixelDelta().isNull() ? event->angleDelta() : event->pixelDelta();
  const bool horizontal = qAbs(delta.x()) > qAbs(delta.y());
  if ((event->modifiers().testFlag(Qt::ShiftModifier) || horizontal) && scrollBlockHorizontally(event, horizontal)) {
    stopScrollAnimation();
    event->accept();
    updateCodeControls();
    updateTableToolbar();
    return;
  }
  smoothScrollIsTypewriter_ = false;
  if (smoothScroll_.handleWheel(event)) {
    event->accept();
    return;
  }
  stopScrollAnimation();
  QAbstractScrollArea::wheelEvent(event);
  updateCodeControls();
  updateTableToolbar();
}

void EditorView::mousePressEvent(QMouseEvent* event) {
  if (blockHandlePress(event))
    return;
  if (event->button() == Qt::BackButton || event->button() == Qt::ForwardButton) {
    emit historyNavigationRequested(event->button() == Qt::ForwardButton);
    event->accept();
    return;
  }
  cssPaintContext_.pointer = event->position();
  cssPaintContext_.pressed = event->buttons().testFlag(Qt::LeftButton);
  diag::updateViewport(viewport());
  PerfTimer perf("view.mousePress");
  if (event->button() == Qt::LeftButton) {
    setFocus(Qt::MouseFocusReason);
    const NodeId htmlToggleBlockId = editingHtmlBlockId_.isValid() ? editingHtmlBlockId_ : htmlHover_.visibleBlockId();
    if (!editingLocked_ && htmlHoverButtonViewportRect().contains(event->position()) && htmlToggleBlockId.isValid()) {
      emit htmlEditToggleRequested(htmlToggleBlockId);
      event->accept();
      return;
    }
    const HitTestResult hit = hitTest(event->position());
    // Click anywhere on a rendered HTML block to enter source editing mode.
    // When already editing this block, fall through to normal cursor placement.
    if (!editingLocked_ && hit.isValid() && hit.zone == HitTestResult::Zone::Html &&
        editingHtmlBlockId_ != hit.blockId) {
      emit htmlEditToggleRequested(hit.blockId);
      event->accept();
      return;
    }
    const auto* definition =
        hit.linkHref.startsWith(QLatin1String("#fnref:")) && document_ ? document_->node(hit.blockId) : nullptr;
    const bool backlink = definition && definition->type() == BlockType::FootnoteDefinition;
    if ((backlink || event->modifiers().testFlag(Qt::ControlModifier)) && hit.isValid() && !hit.linkHref.isEmpty()) {
      if (hit.linkHref.startsWith(QLatin1String("#fn:")))
        footnoteOrigin_ = hit.cursorPosition();
      emit linkActivated(hit.linkHref);
      event->accept();
      return;
    }
    if (event->modifiers().testFlag(Qt::ControlModifier) && hit.isValid() && !hit.imageSrc.isEmpty()) {
      QDesktopServices::openUrl(resolvedUrlForDocumentResource(hit.imageSrc, documentPath_));
      event->accept();
      return;
    }
    if (hit.isValid() && !hit.mermaidMenuActorId.isEmpty()) {
      const NodeId hostId = layout_ ? layout_->topLevelBlockIdFor(hit.blockId) : hit.blockId;
      QSet<QString>& openMenus = openSequenceMenus_[hostId];
      if (openMenus.contains(hit.mermaidMenuActorId))
        openMenus.remove(hit.mermaidMenuActorId);
      else
        openMenus.insert(hit.mermaidMenuActorId);
      if (openMenus.isEmpty())
        openSequenceMenus_.remove(hostId);
      if (layout_) {
        if (const BlockLayout* block = layout_->blockIfPromoted(hostId)) {
          diag::updateViewport(viewport(), block->rect().translated(0, -scrollY()).toAlignedRect());
        }
      }
      event->accept();
      return;
    }
    if (!editingLocked_ && hit.isValid() && hit.taskCheckboxHit) {
      stopScrollAnimation();
      const QScopedValueRollback<bool> toggling(togglingTaskCheckbox_, true);
      const ScopedViewportPin pin(*this);
      emit taskCheckboxToggled(hit.blockId);
      event->accept();
      return;
    }
    if (hit.isValid() &&
        (hit.zone == HitTestResult::Zone::CodeHorizontalBar || hit.zone == HitTestResult::Zone::TableHorizontalBar)) {
      horizontalScrollDragId_ = hit.blockId;
      dragHorizontalScrollBarTo(hit.blockId, event->position());
      event->accept();
      return;
    }
    if (event->modifiers().testFlag(Qt::ShiftModifier) && hit.isValid() && isDragSelectableZone(hit.zone) &&
        selection_.focus.isValid()) {
      SelectionRange range;
      range.anchor = selection_.anchor.isValid() ? selection_.anchor : selection_.focus;
      range.focus = hit.cursorPosition();
      setSelectionRange(range);
      emit selectionChanged(range, hit);
      event->accept();
      return;
    }
    const int clickCount = registerClick(event->position());
    if (clickCount == 3 && hit.isValid() && isSelectableZone(hit.zone)) {
      // Triple click: select the whole block's text (a table cell's content for cell hits).
      selectBlockForTripleClick(hit);
      resetSelectionDrag();
      event->accept();
      return;
    }
    setCursorHit(hit);
    emit blockClicked(hit);
    updateCodeControls();
    if (hit.isValid() && isDragSelectableZone(hit.zone)) {
      preDragSelection_ = selection_;
      dragState_ = DragState::Pending;
      dragStartViewportPos_ = event->position();
      dragAnchorHit_ = hit;
      dragFromWord_ = false; // a plain press anchors the drag at the press point
    }
  }
  QAbstractScrollArea::mousePressEvent(event);
}

void EditorView::mouseMoveEvent(QMouseEvent* event) {
  if (blockHandleMove(event))
    return;
  cssPaintContext_.pointer = event->position();
  cssPaintContext_.pressed = event->buttons().testFlag(Qt::LeftButton);
  updateCodeCopyButton();
  diag::updateViewport(viewport());
  PerfTimer perf("view.mouseMove");
  if (horizontalScrollDragId_.isValid() && (event->buttons() & Qt::LeftButton)) {
    dragHorizontalScrollBarTo(horizontalScrollDragId_, event->position());
    event->accept();
    return;
  }
  if (dragState_ != DragState::Idle && !(event->buttons() & Qt::LeftButton))
    finishSelectionDrag();
  if (dragState_ != DragState::Idle) {
    if (dragState_ == DragState::Pending) {
      // Small drag threshold: a sloppy click that jitters a pixel or two stays a click (no
      // accidental one-character selection).
      if ((event->position() - dragStartViewportPos_).manhattanLength() < 3.0) {
        event->accept();
        return;
      }
      stopScrollAnimation();
      dragState_ = DragState::Dragging;
    }
    selectionScroll_.track(event->position());
    updateDragSelection(event->position());
    event->accept();
    return;
  }
  updateHtmlHover(event->position());
  updateMouseCursor(event->position());
  updateBlockHandleHover(event->position());
  QAbstractScrollArea::mouseMoveEvent(event);
}

void EditorView::mouseReleaseEvent(QMouseEvent* event) {
  if (blockHandleRelease(event))
    return;
  cssPaintContext_.pointer = event->position();
  cssPaintContext_.pressed = false;
  updateCodeCopyButton();
  diag::updateViewport(viewport());
  if (event->button() == Qt::LeftButton && horizontalScrollDragId_.isValid()) {
    horizontalScrollDragId_ = NodeId();
    event->accept();
    return;
  }
  if (event->button() == Qt::LeftButton && dragState_ != DragState::Idle) {
    if (dragState_ == DragState::Dragging)
      updateDragSelection(event->position());
    finishSelectionDrag();
    event->accept();
    return;
  }
  QAbstractScrollArea::mouseReleaseEvent(event);
}

void EditorView::mouseDoubleClickEvent(QMouseEvent* event) {
  if (event->button() != Qt::LeftButton) {
    QAbstractScrollArea::mouseDoubleClickEvent(event);
    return;
  }

  setFocus(Qt::MouseFocusReason);
  const HitTestResult hit = hitTest(event->position());
  registerClick(event->position()); // press(1) → dblclick(2): the third press makes 3
  if (!hit.isValid() || !isSelectableZone(hit.zone)) {
    QAbstractScrollArea::mouseDoubleClickEvent(event);
    return;
  }

  // Find the block layout to get the text for word boundary detection.
  const BlockLayout* block = layout_ ? layout_->block(hit.blockId, theme_) : nullptr;
  if (!block) {
    QAbstractScrollArea::mouseDoubleClickEvent(event);
    return;
  }

  QString text;
  if (hit.zone == HitTestResult::Zone::TableCell) {
    const auto& rows = block->tableRows();
    if (hit.tableRow >= 0 && hit.tableRow < static_cast<int>(rows.size()) && hit.tableColumn >= 0 &&
        hit.tableColumn < static_cast<int>(rows[hit.tableRow].cells.size())) {
      const InlineLayout* cellLayout = &rows[hit.tableRow].cells[hit.tableColumn].text;
      text = cellLayout->visibleText();
    }
  } else if (hit.zone == HitTestResult::Zone::Text) {
    if (const InlineLayout* inlineLayout = block->inlineLayout()) {
      text = inlineLayout->visibleText();
    }
  } else {
    // Code, Math, Html, FrontMatter — literal text.
    text = block->literal();
  }

  if (text.isEmpty()) {
    QAbstractScrollArea::mouseDoubleClickEvent(event);
    return;
  }

  const auto [wordStart, wordEnd] = wordRangeAtOffset(text, hit.textOffset);
  if (wordStart >= wordEnd) {
    QAbstractScrollArea::mouseDoubleClickEvent(event);
    return;
  }

  // Build selection from word boundaries.
  CursorPosition anchor = hit.cursorPosition();
  anchor.text.textOffset = wordStart;
  anchor.text.sourceOffset = -1;

  CursorPosition focus = hit.cursorPosition();
  focus.text.textOffset = wordEnd;
  focus.text.sourceOffset = -1;

  SelectionRange range;
  range.anchor = anchor;
  range.focus = focus;

  applySelectionRange(range);
  emit blockClicked(hit);
  emit selectionChanged(range, hit);

  // Arm drag-extend from the word selection (standard editor behavior): dragging past the word
  // grows the selection word-to-drag-point instead of overriding the double-click.
  preDragSelection_ = range;
  dragState_ = DragState::Pending;
  dragStartViewportPos_ = event->position();
  dragAnchorHit_ = hit;
  dragFromWord_ = true;
  dragWordStart_ = anchor;
  dragWordEnd_ = focus;

  event->accept();
}

int EditorView::registerClick(QPointF viewportPos) {
  // Qt delivers press(1) → dblclick(2) → press(3) for a triple click; count in both handlers.
  const bool sameSpot = (viewportPos - lastClickViewportPos_).manhattanLength() < 4.0;
  if (clickCount_ > 0 && sameSpot && clickClock_.elapsed() < QApplication::doubleClickInterval()) {
    ++clickCount_;
  } else {
    clickCount_ = 1;
  }
  clickClock_.restart();
  lastClickViewportPos_ = viewportPos;
  return clickCount_;
}

void EditorView::selectBlockForTripleClick(const HitTestResult& hit) {
  const BlockLayout* block = layout_ ? layout_->blockIfPromoted(hit.blockId) : nullptr;
  if (!block) {
    return;
  }
  CursorPosition anchor;
  anchor.blockId = hit.blockId;
  anchor.text.nodeId = hit.textNodeId.isValid() ? hit.textNodeId : hit.blockId;
  anchor.text.textOffset = 0;
  anchor.text.sourceOffset = -1;

  qsizetype length = editor_geometry::selectableLength(block);
  if (hit.zone == HitTestResult::Zone::TableCell && hit.tableRow >= 0 &&
      hit.tableRow < static_cast<int>(block->tableRows().size())) {
    const auto& row = block->tableRows().at(static_cast<size_t>(hit.tableRow));
    if (hit.tableColumn >= 0 && hit.tableColumn < static_cast<int>(row.cells.size())) {
      const auto& cell = row.cells.at(static_cast<size_t>(hit.tableColumn));
      anchor.text.nodeId = cell.nodeId;
      length = cell.text.plainText().size();
    }
  }

  CursorPosition focus = anchor;
  focus.text.textOffset = length;
  SelectionRange range;
  range.anchor = anchor;
  range.focus = focus;
  applySelectionRange(range);
  emit selectionChanged(range, hit);
}

void EditorView::focusInEvent(QFocusEvent* event) {
  QAbstractScrollArea::focusInEvent(event);
  // A composition abandoned mid-focus-change may not receive the platform's reset; make sure no
  // stale preedit survives (the caret repaint below covers the composition area).
  if (!preedit_.isEmpty()) {
    resetComposition();
  }
  requestInitialCursor();
  resetCaretBlink();
  diag::updateViewport(viewport());
}

void EditorView::focusOutEvent(QFocusEvent* event) {
  finishSelectionDrag();
  QAbstractScrollArea::focusOutEvent(event);
  if (!preedit_.isEmpty()) {
    // Reset the composition on focus loss instead of waiting for the platform's reset event —
    // a stale preedit splice at a caret that has since moved is worse than dropping it here.
    resetComposition();
  }
  cursorTimer_->stop();
  caretBlinkOn_ = true; // unfocused: steady caret, no blink
  caretOpacity_ = 1.0;
  caretGliding_ = false;
}

void EditorView::resetComposition() {
  if (layout_) {
    layout_->setPreedit({}, {}, -1);
  }
  preedit_.clear();
  preeditFormats_.clear();
  preeditCursor_ = -1;
  if (document_ && selection_.focus.blockId.isValid()) {
    blockBuiltAt_.remove(selection_.focus.blockId);
    refreshBlocks({selection_.focus.blockId}, *document_);
  }
}

void EditorView::contextMenuEvent(QContextMenuEvent* event) {
  const HitTestResult hit = hitTest(QPointF(event->pos()));

  // Standard editor behavior: move the caret to the click so caret-based commands
  // (format / paragraph / table / image) target the clicked location. A click on
  // a link / image / table cell always repositions (the intent is to act on that
  // object); a plain-text click leaves an existing selection intact when it lands
  // on it, so Cut/Copy still act on the selection. The menu itself (spell
  // suggestions + command sections) is assembled by MainWindow from the registry.
  const bool onObject =
      !hit.linkHref.isEmpty() || !hit.imageSrc.isEmpty() || hit.zone == HitTestResult::Zone::TableCell;
  const bool placeable = hit.isValid() && isSelectableZone(hit.zone);
  if (placeable && (onObject || !selectionContainsViewportPoint(hit, QPointF(event->pos())))) {
    setCursorHit(hit);
    emit blockClicked(hit);
  }

  emit contextMenuRequested(hit, event->globalPos());
}

bool EditorView::selectionContainsViewportPoint(const HitTestResult& hit, QPointF viewportPos) const {
  if (!layout_ || !hit.isValid() || selection_.isCollapsed()) {
    return false;
  }
  const NodeId clickTop = layout_->topLevelBlockIdFor(hit.blockId);
  const BlockLayout* block = layout_->block(clickTop, theme_);
  if (!block) {
    return false;
  }

  QVector<QRectF> rects;
  if (selection_.isSingleBlock()) {
    // Compare TOP-LEVEL blocks: a selection inside a nested block (a list item, a quoted
    // paragraph) has focus.blockId = the nested node, which never equals the click's top-level
    // block — the historical direct comparison rejected every nested selection, so a right-click
    // inside it collapsed the selection instead of opening Copy/Cut on it.
    if (clickTop != layout_->topLevelBlockIdFor(selection_.focus.blockId)) {
      return false; // click is in a different top-level block than the (single) selected one
    }
    rects = block->selectionRects(selection_, theme_);
  } else {
    // Multi-block: the per-block [start, end] ranges are shared with paintSelection via
    // editor_geometry::forEachMultiBlockSelectionBlock — the two paths cannot drift. The click
    // must land in one of the covered blocks AND inside that block's selected rects.
    bool found = false;
    editor_geometry::forEachMultiBlockSelectionBlock(
        *layout_, selection_, [&](const BlockLayout* covered, qsizetype start, qsizetype end) {
          if (found || covered == nullptr || covered->nodeId() != clickTop) {
            return;
          }
          found = true;
          rects = covered->selectionRectsForOffsets(start, end, theme_);
        });
    if (!found) {
      return false;
    }
  }

  QPointF documentPos(viewportPos.x(), viewportPos.y() + scrollY());
  if (selection_.isSingleBlock() && codeFenceScroll_ && !block->horizontalScrollRect(theme_).isEmpty())
    documentPos.rx() += codeFenceScroll_->offsetFor(block->nodeId());
  for (const QRectF& r : rects) {
    if (r.contains(documentPos)) {
      return true;
    }
  }
  return false;
}

void EditorView::inputMethodEvent(QInputMethodEvent* event) {
  if (editingLocked_) {
    event->ignore(); // 锁定编辑: no IME composition, no commit
    return;
  }
  // Composition is a temporary display splice in the caret block's layout.
  // Only the eventual commitString changes the document.
  const QString previousPreedit = preedit_;
  const int previousPreeditCursor = preeditCursor_;
  const auto previousPreeditFormats = preeditFormats_;
  preedit_ = event->preeditString();
  preeditCursor_ = -1;
  preeditFormats_.clear();
  if (!preedit_.isEmpty()) {
    // Default underline so a composition is visible even when the platform IME sends no TextFormat
    // attributes; the IME's own ranges (typed highlight, active segment) then override sub-ranges.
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

  if (!event->commitString().isEmpty()) {
    // Clear the splice then commit: the edit-driven refresh rebuilds the caret block without a
    // preedit, so the old composition is erased and the committed text lands at the caret.
    if (layout_) {
      layout_->setPreedit({}, {}, -1);
    }
    emit textCommitted(event->commitString());
  }
  if (preedit_ != previousPreedit || preeditCursor_ != previousPreeditCursor ||
      preeditFormats_ != previousPreeditFormats || !event->commitString().isEmpty()) {
    // Push the preedit to the layout and rebuild the caret block so its
    // text layout re-splices the preedit (following text shifts/wraps) and repaints. The block's
    // BuiltStamp is dropped so the cached build is discarded; refreshBlocks resolves a nested caret
    // (list item / quote paragraph) up to its top-level block. configureBuilder forwards the preedit.
    resetCaretBlink(); // a composition replaces the caret — stop blinking while composing
    if (layout_ && document_ && selection_.focus.blockId.isValid()) {
      layout_->setPreedit(preedit_, preeditFormats_, preeditCursor_);
      blockBuiltAt_.remove(selection_.focus.blockId);
      refreshBlocks({selection_.focus.blockId}, *document_);
      ensureHorizontalCursorVisible();
    } else {
      QRect dirty = uniteDocumentRectDirty({}, lastPaintedCaretDocumentRect_, scrollY(), viewport()->size());
      dirty = uniteDocumentRectDirty(dirty, effectiveCursorRect(), scrollY(), viewport()->size());
      diag::updateViewport(viewport(), dirty.isEmpty() ? viewport()->rect() : dirty);
    }
  }
  event->accept();
}

QVariant EditorView::inputMethodQuery(Qt::InputMethodQuery query) const {
  switch (query) {
  case Qt::ImCursorRectangle: {
    // effectiveCursorRect matches where the caret is painted (offset-adjusted for a scrolled code
    // fence); without it the IME panel anchored at the natural advance, far from the visible caret.
    if (isLayoutPending())
      return QRectF();
    QRectF cursor = effectiveCursorRect();
    cursor.translate(QPointF(viewport()->pos()) - QPointF(0, scrollY()));
    return cursor;
  }
  case Qt::ImInputItemClipRectangle:
    return QRectF(viewport()->geometry());
  case Qt::ImEnabled:
    return !editingLocked_;
  case Qt::ImFont:
    return preeditFont();
  case Qt::ImSurroundingText: {
    // The caret block's visible text — the paragraph around the cursor, which is what conversion
    // IMEs consume for context/reconversion. Folded inline syntax reports the VISIBLE projection.
    const BlockLayout* block = layout_ ? layout_->blockIfPromoted(selection_.focus.blockId) : nullptr;
    if (!block) {
      return QString();
    }
    if (cursorHit_.zone == HitTestResult::Zone::TableCell && cursorHit_.tableRow >= 0 &&
        cursorHit_.tableRow < static_cast<int>(block->tableRows().size())) {
      const auto& row = block->tableRows().at(static_cast<size_t>(cursorHit_.tableRow));
      if (cursorHit_.tableColumn >= 0 && cursorHit_.tableColumn < static_cast<int>(row.cells.size())) {
        return row.cells.at(static_cast<size_t>(cursorHit_.tableColumn)).text.visibleText();
      }
      return QString();
    }
    if (block->inlineLayout() != nullptr) {
      return block->inlineLayout()->visibleText();
    }
    return block->literal();
  }
  case Qt::ImCursorPosition: {
    const QString surrounding = inputMethodQuery(Qt::ImSurroundingText).toString();
    return static_cast<int>(qBound<qsizetype>(0, selection_.focus.text.textOffset, surrounding.size()));
  }
  case Qt::ImAnchorPosition: {
    const QString surrounding = inputMethodQuery(Qt::ImSurroundingText).toString();
    const auto offset =
        selection_.isSingleTextNode() ? selection_.anchor.text.textOffset : selection_.focus.text.textOffset;
    return static_cast<int>(qBound<qsizetype>(0, offset, surrounding.size()));
  }
  case Qt::ImAbsolutePosition:
    return selection_.focus.text.sourceOffset;
  case Qt::ImCurrentSelection: {
    // Only a same-text-node selection maps into the surrounding text; cross-block/cross-cell
    // selections have no single surrounding string.
    if (selection_.isCollapsed() || !selection_.isSingleTextNode()) {
      return QString();
    }
    const QString surrounding = inputMethodQuery(Qt::ImSurroundingText).toString();
    const qsizetype start = qBound<qsizetype>(0, selection_.startOffset(), surrounding.size());
    const qsizetype end = qBound<qsizetype>(start, selection_.endOffset(), surrounding.size());
    return surrounding.mid(start, end - start);
  }
  default:
    return QAbstractScrollArea::inputMethodQuery(query);
  }
}

void EditorView::rebuildLayout(bool preserveViewport) {
  if (layoutBuild_ && document_) {
    setDocument(*document_, documentPath_, true);
    return;
  }
  // A full theme/document rebuild consumes the current resource versions. Any
  // notification raised during the rebuild marks the new layout dirty again.
  resourcesDirty_ = false;
  blockBuiltAt_.clear();
  const auto cssViewport = themeViewportSize();
  theme_.updateForViewport(cssViewport.width(), cssViewport.height());
  syncViewportBackground();
  PerfTimer perf("view.rebuildLayout");
  if (!layout_) {
    layout_ = std::make_unique<DocumentLayout>();
  }
  // (Re)wire the code-fence scroll controller. The no-document branch below hands back a fresh
  // layout_, which drops the controller attach() set on the previous one. With a null controller,
  // DocumentLayout::hitTest maps clicks at offset 0 while the paint path (which reads the view's
  // codeFenceScroll_ directly) scrolls the text — so drag selections desynchronized from the text,
  // the shift growing with the horizontal scroll offset.
  layout_->setCodeFenceScroll(codeFenceScroll_);
  layout_->setMermaidRenderCache(&mermaidCache_);

  if (document_) {
    layout_->setEditingHtmlBlock(editingHtmlBlockId_);
    // Lazy layout builds only cheap height estimates up front; visible and caret blocks are
    // promoted to full detail on demand. Fall back to Eager under the offscreen test platform
    // (no real paint/scroll cycle drives ensureVisibleBuilt), keeping render/view tests unchanged.
    const bool lazy = QApplication::platformName() != QLatin1String("offscreen");
    const std::optional<TypewriterCaretRow> caretRow = typewriterCaretRow();
    {
      // Pin by node id: a full Lazy rebuild re-estimates every slot then re-promotes the visible
      // ones, churning totalHeight twice. The captured block's new slotTop re-derives a value that
      // keeps it on screen — pinning the old integer value (the prior approach) was meaningless
      // once every height re-estimated.
      ScopedViewportPin pin(*this);
      layout_->rebuild(*document_, theme_, viewport()->width(), selection_, documentPath_,
                       lazy ? DocumentLayout::BuildPolicy::Lazy : DocumentLayout::BuildPolicy::Eager);
      if (selection_.focus.isValid()) {
        const qsizetype caretIdx = layout_->topLevelIndexFor(selection_.focus.blockId);
        if (caretIdx >= 0) {
          layout_->ensureBuilt(caretIdx, caretIdx, theme_); // caret block needed for hit resolution
        }
      }
    }
    ensureVisibleBuilt(); // promote the visible window; self-pinned so the promotion snap is invisible
    if (selection_.focus.isValid()) {
      // Like ensureCursorVisible below, the typewriter follow stays out of a preserved viewport.
      updateCursorHitFromPosition(preserveViewport ? std::nullopt : caretRow);
      ensureHorizontalCursorVisible();
    }
  } else {
    layout_ = std::make_unique<DocumentLayout>();
    layout_->setCodeFenceScroll(codeFenceScroll_);
    layout_->setMermaidRenderCache(&mermaidCache_);
    updateScrollBars();
  }
  updateCodeControls();
  updateTableToolbar();
  if (selection_.focus.isValid() && !preserveViewport) {
    ensureCursorVisible();
  }
  inputMethodState_.schedule();
  diag::updateViewport(viewport());
}

bool EditorView::refreshVisibleBlocks(const MarkdownDocument& document) {
  if (!layout_) {
    return false;
  }
  layout_->invalidateRenderState();
  return refreshBlocksInternal(layout_->promotedTopLevelIds(), document, /*forceRebuild=*/true);
}

void EditorView::updateCodeControls() {
  if (!codeLanguageEditor_)
    return;
  if (editingLocked_ || layoutBuild_)
    codeLanguageEditor_->forceHide();
  else
    codeLanguageEditor_->update(selection_.focus, cursorHit_, layout_.get(), document_.data(), scrollY(),
                                viewport()->height());
  updateCodeCopyButton();
}

void EditorView::updateCodeCopyButton() {
  const auto& pointer = cssPaintContext_.pointer;
  if (document_ && !loading_ && pointer && !cssPaintContext_.pressed && !blockInteractionActive()) {
    const auto* block = blockAtViewportPos(*pointer);
    if (block && block->type() == BlockType::CodeFence && !block->isMermaidRendered() && !block->literal().isEmpty()) {
      const QRect bounds = block->rect().translated(0, -scrollY()).toAlignedRect().intersected(viewport()->rect());
      if (bounds.contains(pointer->toPoint())) {
        codeCopyButton_->showFor(block->nodeId(), bounds, codeLanguageEditor_->visibleGeometry(), theme_);
        return;
      }
    }
  }
  codeCopyButton_->hide();
}

void EditorView::updateTableToolbar() {
  if (!tableToolbar_) {
    return;
  }
  if (editingLocked_ || layoutBuild_) {
    tableToolbar_->forceHide(); // 锁定编辑: no “调整表格大小” toolbar over a table cell
    return;
  }
  tableToolbar_->update(cursorHit_, layout_.get(), scrollY(), viewport()->rect());
}

void EditorView::updateCursorHitFromPosition(std::optional<TypewriterCaretRow> caretBeforeLayout) {
  inputMethodState_.schedule();
  cursorHit_ = editor_geometry::hitForCursorPosition(*layout_, theme_, selection_.focus);
  cursorVisible_ = cursorHit_.isValid();
  updateVisualCaretTarget();
  syncFocusOpacityTransitions();
  if (cursorHit_.zone == HitTestResult::Zone::TableCell)
    ensureHorizontalCursorVisible();
  updateCodeControls();
  updateTableToolbar();
  // A new paragraph, a line that wrapped or a relayout gives the caret its place only once the
  // layout change calling here has run, and a paragraph that did not exist yet had none. When
  // that moved the caret on screen or gave it a row, follow it again.
  const std::optional<TypewriterCaretRow> caret = typewriterCaretRow();
  if (caretBeforeLayout && caret && (!caretBeforeLayout->placed || qAbs(caretBeforeLayout->row - caret->row) > 1.0)) {
    scrollToCursorCenteredAnimated();
  }
}

std::optional<EditorView::TypewriterCaretRow> EditorView::typewriterCaretRow() const {
  if (!typewriterMode_ || !selection_.focus.isValid()) {
    return std::nullopt;
  }
  const QRectF cursor = effectiveCursorRect();
  if (cursor.isEmpty()) {
    return TypewriterCaretRow{}; // the layout has no place for the caret yet
  }
  return TypewriterCaretRow{true, cursor.center().y() - scrollY()};
}

void EditorView::refreshInlineProjectionForSelectionChange(SelectionRange previousSelection) {
  QVector<NodeId> blockIds;
  addSelectionBlocks(blockIds, previousSelection);
  addSelectionBlocks(blockIds, selection_);

  // Revealing/hiding inline markdown markers reflows lines and changes block heights. Pin the
  // focus block (by node id) so the line the user clicked stays put instead of drifting when a
  // rebuilt block above it (e.g. the block the cursor just left) resizes. Captured before the
  // rebuild and restored after; a no-op when nothing above the focus block moved. refreshBlocks
  // also pins internally on the topmost visible block — this explicit focus pin is applied last, so
  // it governs the final position.
  const ViewportAnchor anchor = captureViewportAnchor(selection_.focus.blockId);

  bool refreshed = false;
  if (document_ && layout_ && !blockIds.isEmpty()) {
    refreshed = refreshBlocksInternal(blockIds, *document_, false, DocumentLayout::BlockUpdateReason::Selection);
  }
  const bool scrolled = refreshed && restoreViewportAnchor(anchor);

  // The selection overlay (paintSelection) spans every block between anchor and focus,
  // but refreshBlocks only rebuilds — and dirties — the anchor/focus endpoint blocks.
  // Without this, a programmatic multi-block change (Ctrl+A, click-to-deselect) left
  // the covered blocks showing stale pixels until an unrelated repaint (hover) ran.
  // Invalidate the overlay region of BOTH the old and the new selection; Qt unions
  // this with whatever update refreshBlocks already scheduled, so it is a no-op when
  // a full repaint is pending.
  const QRectF overlayDirty =
      selectionOverlayDocumentRect(previousSelection).united(selectionOverlayDocumentRect(selection_));
  if (!overlayDirty.isEmpty()) {
    const QRect viewportRect =
        overlayDirty.translated(0.0, -scrollY()).adjusted(-3.0, -3.0, 3.0, 3.0).toAlignedRect() & viewport()->rect();
    if (!viewportRect.isEmpty()) {
      diag::updateViewport(viewport(), viewportRect);
    }
  }

  if (!refreshed) {
    updateCursorHitFromPosition();
    cursorVisible_ = selection_.isCollapsed() && cursorHit_.isValid();
    diag::updateViewport(viewport());
  } else {
    cursorVisible_ = selection_.isCollapsed() && cursorHit_.isValid();
    if (scrolled) {
      diag::updateViewport(viewport()); // content shifted under a new scroll offset — repaint coherently
    }
    // Erase old heading badge if cursor moved away from a heading block
    if (previousSelection.focus.blockId != selection_.focus.blockId) {
      const QRectF oldBadge = headingBadgeViewportRectForBlock(previousSelection.focus.blockId);
      if (!oldBadge.isEmpty()) {
        diag::updateViewport(viewport(), oldBadge.adjusted(-2, -2, 2, 2).toAlignedRect());
      }
    }
  }
}

void EditorView::addSelectionBlocks(QVector<NodeId>& blockIds, const SelectionRange& selection) const {
  auto add = [&blockIds](NodeId id) {
    if (id.isValid() && !blockIds.contains(id)) {
      blockIds.push_back(id);
    }
  };
  add(selection.anchor.blockId);
  add(selection.focus.blockId);
}

QRectF EditorView::selectionOverlayDocumentRect(const SelectionRange& selection) const {
  if (!layout_ || selection.isCollapsed()) {
    return {};
  }
  // paintSelection draws its bands inside the flow rects of the blocks between anchor
  // and focus (scrollable code fences clip their shifted rects to the block's text
  // window), so uniting those rects is a safe superset of what it actually paints.
  QRectF bounds;
  const QVector<const BlockLayout*> covered =
      blocksBetween(*layout_, selection.anchor.blockId, selection.focus.blockId);
  for (const BlockLayout* block : covered) {
    if (block) {
      bounds = bounds.united(block->rect());
    }
  }
  return bounds;
}

QRectF EditorView::headingBadgeViewportRectForBlock(NodeId blockId) const {
  return headingBadgeForBlock(blockId).viewportRect;
}

EditorView::HeadingBadge EditorView::headingBadgeForBlock(NodeId blockId) const {
  if (!layout_ || !blockId.isValid()) {
    return {};
  }

  const NodeId topId = layout_->topLevelBlockIdFor(blockId);
  if (!topId.isValid()) {
    return {};
  }

  const BlockLayout* block = layout_->blockIfPromoted(topId);
  if (!block || block->type() != BlockType::Heading || block->headingLevel() < 3 || block->headingLevel() > 6) {
    return {};
  }

  const int level = block->headingLevel();
  QFont badgeFont = theme_.paragraphFont();
  badgeFont.setPointSizeF(badgeFont.pointSizeF() * 0.8);
  const TextFontMetrics metrics(badgeFont);
  const qreal badgeWidth = metrics.horizontalAdvance(QStringLiteral("H%1").arg(level)) + 6.0;
  const qreal badgeHeight = metrics.height() + 2.0;
  const QRectF blockRect = block->rect();
  const TextFontMetrics headingMetrics(theme_.headingFont(level));
  const qreal lineCenterY = blockRect.top() + headingMetrics.height() / 2.0;
  const qreal badgeY = lineCenterY - badgeHeight / 2.0 - scrollY();
  const QRectF badgeRect(blockRect.left() - badgeWidth - 4.0, badgeY, badgeWidth, badgeHeight);
  // The gutter is shared by contextual annotations and block controls. Hover
  // gives the handle priority; all badge consumers (paint and dirty regions)
  // use this same visibility rule, rather than painting both into one slot.
  const auto handle = blockHandleRect();
  if (!handle.isEmpty() && (blockHandleTarget_.id == topId || handle.intersects(badgeRect)))
    return {};
  return HeadingBadge{topId, badgeRect, level};
}

HtmlBlockHoverController::Inputs EditorView::htmlHoverInputs() const {
  return {layout_.get(), &theme_, editingHtmlBlockId_, scrollY()};
}

QRectF EditorView::htmlHoverButtonViewportRect() const {
  return htmlHover_.buttonViewportRect(htmlHoverInputs());
}

void EditorView::updateHtmlHover(QPointF viewportPos) {
  const HitTestResult hit = hitTest(viewportPos);
  NodeId next = hit.isValid() && hit.zone == HitTestResult::Zone::Html ? hit.blockId : NodeId();
  if (document_ && layout_ && hit.isValid()) {
    const auto flow = theme_.markdownFlow(document_->root());
    const auto point = QPointF(viewportPos.x(), viewportPos.y() + scrollY());
    for (const auto* node = document_->node(hit.blockId); node; node = flow->parent(*node)) {
      const auto* container = flow->container(*node);
      const auto* block = container ? layout_->blockIfPromoted(node->id()) : nullptr;
      if (!block || point.x() < block->rect().right() - 76 || point.x() > block->rect().right())
        continue;
      if (point.y() >= block->rect().top() && point.y() <= block->rect().top() + 20) {
        next = node->id();
        break;
      }
      if (point.y() >= block->rect().bottom() - 20 && point.y() <= block->rect().bottom()) {
        next = container->closing->id();
        break;
      }
    }
  }
  const HtmlBlockHoverController::Dirty dirty = htmlHover_.setHoveredBlock(next, htmlHoverInputs());
  if (!dirty.oldRect.isEmpty()) {
    diag::updateViewport(viewport(), dirty.oldRect);
  }
  if (!dirty.newRect.isEmpty()) {
    diag::updateViewport(viewport(), dirty.newRect);
  }
}

void EditorView::clearHtmlHover() {
  const HtmlBlockHoverController::Dirty dirty = htmlHover_.clear(htmlHoverInputs());
  if (!dirty.oldRect.isEmpty()) {
    diag::updateViewport(viewport(), dirty.oldRect);
  }
}

void EditorView::repaintAnimatedMermaidBlocks() {
  PerfTimer perf("view.repaintMermaidAnim");
  if (!layout_ || loading_ || !mermaidAnimationTimer_ || !mermaidAnimationTimer_->isActive())
    return;
  const auto blocks = layout_->visibleBlocks(documentViewportRect().adjusted(0, -40, 0, 40), theme_);
  QRectF dirty;
  for (const auto* block : blocks) {
    if (!block || !block->hasAnimatedMermaid())
      continue;
    dirty = dirty.isNull() ? block->rect() : dirty.united(block->rect());
  }
  if (!dirty.isNull())
    diag::updateViewport(viewport(), dirty.translated(0, -scrollY()).adjusted(-2, -2, 2, 2).toAlignedRect());
}

void EditorView::updateMermaidAnimationDriver(bool hasVisibleAnimation) {
  if (!mermaidAnimationTimer_)
    return;
  if (hasVisibleAnimation) {
    if (!mermaidAnimationClock_.isValid())
      mermaidAnimationClock_.start();
    if (!mermaidAnimationTimer_->isActive()) {
      mermaidAnimationTimer_->setInterval(screenAnimationIntervalMs(this));
      mermaidAnimationTimer_->start();
    }
  } else if (mermaidAnimationTimer_->isActive()) {
    // Keep the elapsed clock so scrolling away and back matches CSS animation
    // time; only the repaint wakeups are idle-gated.
    mermaidAnimationTimer_->stop();
  }
}

void EditorView::resetSelectionDrag() {
  selectionScroll_.stop();
  dragState_ = DragState::Idle;
}

void EditorView::finishSelectionDrag() {
  // Rebuilding inline markers resolves the final caret and can itself request
  // scrolling. Keep the mouse in control until that rebuild is complete.
  if (dragState_ == DragState::Dragging) {
    refreshInlineProjectionForSelectionChange(preDragSelection_);
    if (selection_.isCollapsed()) {
      resetCaretBlink();
      updateVisualCaretTarget();
    }
  }
  resetSelectionDrag();
}

void EditorView::updateDragSelection(QPointF viewportPos) {
  PerfTimer perf("view.dragSel");
  if (!dragAnchorHit_.isValid()) {
    return;
  }

  const auto point = selectionScroll_.clamped(viewportPos);
  HitTestResult focusHit = hitTest(point);
  if (!document_ || !layout_ || isLayoutPending() || !layout_->slotCount())
    return;

  // A click in page padding snaps to the nearest block. For a drag that
  // would jump back into the middle of a wrapped first or last paragraph.
  const qreal y = scrollY() + qBound(-1.0, viewportPos.y(), qreal(viewport()->height()));
  const auto last = layout_->slotCount() - 1;
  const bool before = y < layout_->slotTop(0);
  if (before || y >= layout_->slotTop(last) + layout_->slotHeight(last)) {
    if (selection_.focus.text.sourceOffset == (before ? 0 : document_->markdownText().size()))
      return;
    focusHit = hitForCursorPosition(documentSelectionBoundary(*document_, before));
  } else if (!isDragSelectableZone(focusHit.zone)) {
    return;
  } else if (!dragFromWord_ && focusHit.zone == HitTestResult::Zone::Text && focusHit.textOffset == 0 &&
             focusHit.sourceOffset > 0) {
    // Margin hit testing clamps x to the first caret, which may be inside a
    // folded opening delimiter. A drag reaching the left edge includes that
    // delimiter, without changing click placement or including block prefixes.
    const auto* block = blockLayoutForNode(focusHit.blockId);
    if (block && block->inlineLayout() && block->contentSourceStart() >= 0 &&
        focusHit.sourceOffset > block->contentSourceStart() &&
        viewportPos.x() <= block->inlineTextOrigin().x() + block->inlineLayout()->firstLineX())
      focusHit.sourceOffset = block->contentSourceStart();
  }
  if (!focusHit.isValid())
    return;

  SelectionRange range;
  range.anchor = dragAnchorHit_.cursorPosition();
  range.focus = focusHit.cursorPosition();
  if (dragFromWord_) {
    // Dragging off a double-click word selection: the anchor flips to the FAR end of the word —
    // drag right of the word and the selection starts at the word start; drag left and it starts
    // at the drag point (anchored at the word end). Standard editor word-drag semantics.
    const CursorPosition focusPos = focusHit.cursorPosition();
    const auto focusBeforeWordStart = [&]() {
      if (focusPos.blockId == dragWordStart_.blockId) {
        // A table shares one block ID, but offsets are local to each cell.
        if (focusHit.zone == HitTestResult::Zone::TableCell && dragAnchorHit_.zone == HitTestResult::Zone::TableCell) {
          if (focusHit.tableRow != dragAnchorHit_.tableRow)
            return focusHit.tableRow < dragAnchorHit_.tableRow;
          if (focusHit.tableColumn != dragAnchorHit_.tableColumn)
            return focusHit.tableColumn < dragAnchorHit_.tableColumn;
        }
        return focusPos.text.textOffset < dragWordStart_.text.textOffset;
      }
      return editor_geometry::blockComesBefore(*layout_, focusPos.blockId, dragWordStart_.blockId) &&
             focusPos.blockId != dragWordStart_.blockId;
    }();
    range.anchor = focusBeforeWordStart ? dragWordEnd_ : dragWordStart_;
    range.focus = focusPos;
  }
  if (sameSelectionRange(range, selection_)) {
    return;
  }
  applySelectionRange(range);
  emit selectionChanged(range, focusHit);
}

void EditorView::updateMouseCursor(QPointF viewportPos) {
  if (htmlHoverButtonViewportRect().contains(viewportPos)) {
    viewport()->setToolTip(QString());
    viewport()->setCursor(Qt::PointingHandCursor);
    return;
  }
  const HitTestResult hit = hitTest(viewportPos);
  const QString toolTip =
      hit.toolTip.isEmpty() ? QString() : Qt::convertFromPlainText(hit.toolTip, Qt::WhiteSpaceNormal);
  if (viewport()->toolTip() != toolTip)
    viewport()->setToolTip(toolTip);
  if (hit.isValid() && !hit.linkHref.isEmpty()) {
    viewport()->setCursor(Qt::PointingHandCursor);
  } else if (hit.isValid() && !hit.imageSrc.isEmpty()) {
    viewport()->setCursor(Qt::PointingHandCursor);
  } else if (hit.isValid() && !hit.mermaidMenuActorId.isEmpty()) {
    viewport()->setCursor(Qt::PointingHandCursor);
  } else if (hit.isValid() &&
             (hit.zone == HitTestResult::Zone::Text || hit.zone == HitTestResult::Zone::Code ||
              hit.zone == HitTestResult::Zone::Math || hit.zone == HitTestResult::Zone::Html ||
              hit.zone == HitTestResult::Zone::FrontMatter || hit.zone == HitTestResult::Zone::TableCell ||
              hit.zone == HitTestResult::Zone::BlockAfter)) {
    viewport()->setCursor(Qt::IBeamCursor);
  } else {
    viewport()->unsetCursor();
  }
}

void EditorView::dragEnterEvent(QDragEnterEvent* event) {
  if (editingLocked_) {
    event->ignore(); // 锁定编辑: no file/image drops inserted into the document
    return;
  }
  // Accept any local file/folder; dropEvent routes by type. Only image drops are
  // inserted inline — everything else is handed to the main window.
  if (event->mimeData()->hasUrls()) {
    for (const QUrl& url : event->mimeData()->urls()) {
      if (url.isLocalFile()) {
        event->acceptProposedAction();
        return;
      }
    }
  }
  event->ignore();
}

void EditorView::dragMoveEvent(QDragMoveEvent* event) {
  if (event->mimeData()->hasUrls()) {
    event->acceptProposedAction();
  } else {
    event->ignore();
  }
}

void EditorView::moveCaretToViewportPos(QPointF viewportPos) {
  // Mirror mousePressEvent: resolve the hit under the point and drive the selection
  // controller through blockClicked so the caret lands where the user dropped. setCursorHit
  // is non-emitting; the caret move only propagates via the explicit blockClicked signal.
  const HitTestResult hit = hitTest(viewportPos);
  if (!hit.isValid()) {
    return; // dropped on empty space — keep the existing caret and insert there.
  }
  setCursorHit(hit);
  emit blockClicked(hit);
}

void EditorView::dropEvent(QDropEvent* event) {
  if (editingLocked_) {
    event->ignore(); // 锁定编辑 (defence in depth; dragEnterEvent already refuses)
    return;
  }
  if (!event->mimeData()->hasUrls()) {
    event->ignore();
    return;
  }
  const auto urls = event->mimeData()->urls();
  if (urls.isEmpty()) {
    event->ignore();
    return;
  }
  const QUrl url = urls.first();
  if (!url.isLocalFile()) {
    event->ignore();
    return;
  }
  event->acceptProposedAction();
  const QString filePath = url.toLocalFile();
  const QFileInfo info(filePath);
  const QString suffix = info.suffix();

  // Folders always go to the main window (open as sidebar root), whether the drag came from
  // the file tree or an external source.
  if (info.isDir()) {
    emit folderDropped(filePath);
    return;
  }

  // A drag that originated in Muffin's sidebar file tree carries the kMuffinFileTreeDragMime
  // marker. Route it as "insert at the drop position": a markdown link for any file, or an
  // inline image for image files. The path is resolved relative to the current document dir
  // when the file lives inside it (portable), otherwise absolute. External file:// drops
  // keep their existing open-as-document / open-as-folder behaviour.
  if (event->mimeData()->hasFormat(kMuffinFileTreeDragMime)) {
    moveCaretToViewportPos(event->position());
    const QString alt = info.baseName();
    if (isImageSuffix(suffix)) {
      const QString target = link_syntax::localPathHref(FilePathOps::linkTargetForPath(filePath, documentPath_));
      emit textCommitted(image_syntax::markdownImage(alt, target));
    } else {
      emit textCommitted(FilePathOps::markdownLinkForFile(filePath, documentPath_));
    }
    return;
  }

  // External drop of an image file: insert inline at the drop position. (Pre-move-caret fix:
  // this used to land at the stale caret because the drop position was never resolved.)
  if (isImageSuffix(suffix)) {
    moveCaretToViewportPos(event->position());
    const QString alt = info.baseName();
    emit textCommitted(image_syntax::markdownImage(alt, link_syntax::localPathHref(filePath)));
    return;
  }
  // Markdown is Muffin's native format, so a dropped .md/.txt opens. Other files are routed
  // through the importable-file preference.
  if (suffix.compare(QStringLiteral("md"), Qt::CaseInsensitive) == 0 ||
      suffix.compare(QStringLiteral("markdown"), Qt::CaseInsensitive) == 0 ||
      suffix.compare(QStringLiteral("mdown"), Qt::CaseInsensitive) == 0 ||
      suffix.compare(QStringLiteral("txt"), Qt::CaseInsensitive) == 0) {
    emit markdownFileDropped(filePath);
    return;
  }
  emit importableFileDropped(filePath);
}

CursorPosition EditorView::specialAnchorTarget(const QString& href) const {
  CursorPosition target;
  if (href.startsWith(QLatin1String("#toc:")))
    target.blockId = NodeId::fromString(href.mid(5));
  if (layout_ && href.startsWith(QLatin1String("#fn:")))
    target.blockId = layout_->footnoteDefinitionIdForLabel(href.mid(4));
  if (layout_ && href.startsWith(QLatin1String("#fnref:")))
    return layout_->footnoteReferenceForLabel(href.mid(7), footnoteOrigin_);
  return target;
}

} // namespace muffin
