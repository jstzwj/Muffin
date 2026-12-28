#include "editor/EditorView.h"
#include "diagnostics/ViewportUpdate.h"

#include "diagnostics/ScopedPerfProbe.h"

#include "blocks/code/CodeFenceScrollController.h"
#include "editor/EditorViewGeometry.h"
#include "editor/TypewriterScroll.h"
#include "render/BlockLayout.h"
#include "render/DocumentLayout.h"
#include "render/RenderMetrics.h"
#include "theme/ChromeStyleSheet.h"

#include "render/TextLayout.h"
#include <QLoggingCategory>
#include <QPair>
#include <QScrollBar>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace muffin {

// Pull the stateless geometry/hit-test helpers into scope so call sites read as
// before (selectableLength, …). The moved logic lives in editor_geometry.
using namespace editor_geometry;

namespace {

Q_LOGGING_CATEGORY(viewPerf, "muffin.perf", QtWarningMsg)

struct PerfTimer : diag::ScopedPerfProbe {
  explicit PerfTimer(const char* label) : diag::ScopedPerfProbe(label, viewPerf()) {}
};

constexpr int kViewportIdleMs = 120;

// One line of body text, resolved like the estimate of a paragraph's line height
// (BlockHeightEstimator).
int bodyLineHeight(const RenderTheme& theme) {
  const QFont font = theme.paragraphFont();
  const qreal multiplier = theme.lineHeightMultiplierForElement(QStringLiteral("p"));
  const qreal lineHeight = multiplier > 0.0 ? cssLineHeightPx(font.pointSizeF(), multiplier)
                                            : std::ceil(TextFontMetrics(font).height() * kLineHeightFactor);
  return qMax(1, qRound(lineHeight));
}

} // namespace

// ─── coordinate / hit-test queries ───────────────────────────────────────────

QRectF EditorView::nodeRect(NodeId id) const {
  if (!layout_ || isLayoutPending()) {
    return {};
  }
  const BlockLayout* block = layout_->block(id, theme_);
  return block ? block->rect() : QRectF();
}

void EditorView::scrollToNode(NodeId id) {
  if (!layout_ || isLayoutPending()) {
    return;
  }
  // One-shot promote the target block so its top Y is accurate, then scroll to it. Blocks above
  // the target may still be estimated, so the landing is approximate until the surrounding window
  // is promoted by the ensuing scrollContentsBy -> ensureVisibleBuilt (anchor-corrected).
  const qsizetype idx = layout_->topLevelIndexFor(id);
  if (idx < 0) {
    return;
  }
  stopScrollAnimation();
  viewportScrollRemainder_ = 0.0;
  layout_->ensureBuilt(idx, idx, theme_);
  const qreal targetTop = layout_->slotTop(idx);
  QScrollBar* scrollBar = verticalScrollBar();
  const int target = qBound(scrollBar->minimum(), qRound(targetTop - 24.0), scrollBar->maximum());
  scrollBar->setValue(target);
  resolveCaretAfterPromotion();
}

void EditorView::scrollToNodeAnimated(NodeId id) {
  if (!smoothAnimationsEnabled_) {
    scrollToNode(id);
    return;
  }
  if (!layout_ || isLayoutPending()) {
    return;
  }
  const qsizetype idx = layout_->topLevelIndexFor(id);
  if (idx < 0) {
    return;
  }
  stopScrollAnimation();
  viewportScrollRemainder_ = 0.0;
  layout_->ensureBuilt(idx, idx, theme_);
  const qreal targetTop = layout_->slotTop(idx);
  QScrollBar* scrollBar = verticalScrollBar();
  const int target = qBound(scrollBar->minimum(), qRound(targetTop - 24.0), scrollBar->maximum());
  smoothScrollIsTypewriter_ = false;
  smoothScroll_.scrollTo(
      target,
      [this, id]() -> std::optional<int> {
        if (!layout_ || isLayoutPending()) {
          return std::nullopt;
        }
        const qsizetype slot = layout_->topLevelIndexFor(id);
        if (slot < 0) {
          return std::nullopt;
        }
        return qRound(layout_->slotTop(slot) - 24.0);
      },
      140, 280);
  resolveCaretAfterPromotion();
}

ViewportPosition EditorView::viewportPosition() const {
  if (isLayoutPending())
    return layoutReadingPosition_ ? layoutReadingPosition_->first : ViewportPosition{};
  ViewportPosition position;
  position.atStart = qFuzzyIsNull(scrollY());
  const auto anchor = captureViewportAnchor();
  if (!anchor.valid || !document_)
    return position;
  const auto* node = document_->node(anchor.nodeId);
  if (!node)
    return position;
  position.sourceOffset = node->sourceRange().byteStart;
  position.screenOffset = anchor.screenOffset;
  // A source position on the first visible text row is more stable than a
  // pixel offset deep inside a long paragraph, table, list, or code fence.
  const auto hit = hitTest(QPointF(layout_->pageLeft() + 1, 0));
  if (hit.sourceOffset >= 0 && !hit.cursorRect.isEmpty() && hit.zone != HitTestResult::Zone::BlockAfter) {
    position.sourceOffset = hit.sourceOffset;
    position.screenOffset = hit.cursorRect.top() - scrollY();
    position.textAnchor = true;
  }
  return position;
}

void EditorView::restoreViewportPosition(const ViewportPosition& position, CursorPosition textPosition) {
  if (isLayoutPending()) {
    layoutReadingPosition_ = qMakePair(position, textPosition);
    return;
  }
  if (!layout_ || !document_ || position.sourceOffset < 0)
    return;
  if (position.textAnchor && readingPositionResolver_)
    textPosition = readingPositionResolver_(position.sourceOffset);
  stopScrollAnimation();
  viewportScrollRemainder_ = 0.0;
  if (position.atStart) {
    verticalScrollBar()->setValue(0);
    return;
  }
  const auto& blocks = document_->root().children();
  if (blocks.empty())
    return;
  // A source row can lie in whitespace with no AST node. The editing resolver
  // deliberately falls back to the last block there (for trailing carets).
  // Reading instead follows the next block, or the last one only past EOF.
  const auto offset = qBound<qsizetype>(0, position.sourceOffset, document_->markdownText().size());
  const auto next = std::lower_bound(blocks.begin(), blocks.end(), offset, [](const auto& block, qsizetype value) {
    return block->sourceRange().byteEnd < value;
  });
  const auto* node = (next == blocks.end() ? blocks.back() : *next).get();
  const auto slot = layout_->topLevelIndexFor(node->id());
  if (slot < 0)
    return;
  {
    ScopedViewportPin pin(*this);
    layout_->ensureBuilt(slot, slot, theme_);
  }
  const auto* cursorHost = document_->node(textPosition.blockId);
  if (cursorHost) {
    cursorHost = cursorHost->topLevelBlock();
  }
  const auto anchorY = [&] {
    // A caret resolved through a gap may belong to a completely different
    // block. Block-after carets also express editing intent, not a reading row.
    if (position.textAnchor && textPosition.isValid() && !textPosition.afterBlock && cursorHost == node &&
        node->sourceRange().containsByte(offset)) {
      const auto hit = hitForCursorPosition(textPosition);
      if (!hit.cursorRect.isEmpty())
        return hit.cursorRect.top();
    }
    // HTML flow can group many AST siblings in one rendering slot. Anchor to
    // this node's geometry, rather than the opening container's top edge.
    const auto* block = layout_->block(node->id(), theme_);
    return block ? block->rect().top() : layout_->slotTop(slot);
  };
  verticalScrollBar()->setValue(qRound(anchorY() - position.screenOffset));
  // Visible lazy promotions can shift slots above the text row; re-pin once
  // using the newly measured geometry, without changing the actual caret.
  ensureVisibleBuilt();
  verticalScrollBar()->setValue(qRound(anchorY() - position.screenOffset));
  viewport()->update();
}

QRectF EditorView::effectiveCursorRect() const {
  if (!cursorHit_.isValid()) {
    return QRectF();
  }
  QRectF cursor = cursorHit_.cursorRect;
  // The hit was resolved where its block lay at the time. Lazy layout moves a built block without
  // rebuilding it, when the block itself or one above it is measured, and the caret moves with it.
  QPointF moved;
  if (layout_) {
    if (const auto* block = layout_->blockIfPromoted(cursorHit_.blockId))
      moved = block->rect().topLeft() - cursorHit_.blockRect.topLeft();
  }
  cursor.translate(moved);
  if (!preedit_.isEmpty() && layout_ &&
      (cursorHit_.zone == HitTestResult::Zone::Code || cursorHit_.zone == HitTestResult::Zone::Math ||
       cursorHit_.zone == HitTestResult::Zone::Html || cursorHit_.zone == HitTestResult::Zone::FrontMatter)) {
    if (const auto* block = layout_->blockIfPromoted(cursorHit_.blockId)) {
      const QRectF compositionCursor = block->literalPreeditCursorRect(theme_);
      if (!compositionCursor.isEmpty())
        cursor = compositionCursor;
    }
  } else if (!preedit_.isEmpty() && layout_) {
    const auto* block = layout_->blockIfPromoted(cursorHit_.blockId);
    const InlineLayout* text = nullptr;
    QPointF origin;
    if (block && cursorHit_.zone == HitTestResult::Zone::Text) {
      text = block->inlineLayout();
      origin = block->inlineTextOrigin();
    } else if (block && cursorHit_.zone == HitTestResult::Zone::TableCell && cursorHit_.tableRow >= 0 &&
               cursorHit_.tableRow < static_cast<int>(block->tableRows().size())) {
      const auto& cells = block->tableRows()[size_t(cursorHit_.tableRow)].cells;
      if (cursorHit_.tableColumn >= 0 && cursorHit_.tableColumn < static_cast<int>(cells.size())) {
        const auto& cell = cells[size_t(cursorHit_.tableColumn)];
        text = &cell.text;
        origin = cell.textOrigin();
      }
    }
    if (text && text->hasPreedit()) {
      const auto compositionCursor = text->preeditCursorRect(origin);
      if (!compositionCursor.isEmpty())
        cursor = compositionCursor;
    }
  }
  if (cursor.isEmpty()) {
    const QRectF blockRect = cursorHit_.blockRect.translated(moved);
    cursor = QRectF(blockRect.left(), blockRect.top(), 1.0, blockRect.height());
  }
  // Cursor hits use unscrolled block coordinates, including IME composition.
  if (codeFenceScroll_ && layout_ &&
      (cursorHit_.zone == HitTestResult::Zone::Code || cursorHit_.zone == HitTestResult::Zone::TableCell)) {
    const auto* block = layout_->blockIfPromoted(cursorHit_.blockId);
    if (block && !block->horizontalScrollRect(theme_).isEmpty())
      cursor.translate(-codeFenceScroll_->offsetFor(cursorHit_.blockId), 0);
  }
  return cursor;
}

TypewriterBand EditorView::typewriterBand() const {
  const qreal height = viewport()->height();
  return typewriterCursorMiddle_ ? TypewriterBand::centered(height) : TypewriterBand::comfort(height);
}

std::optional<int> EditorView::typewriterScrollTarget(const QRectF& cursor) const {
  // During a mouse selection the cached caret still describes the press. The
  // pointer owns the viewport until the release has resolved the new caret.
  if (dragState_ == DragState::Dragging)
    return std::nullopt;
  QScrollBar* scrollBar = verticalScrollBar();
  // The target is negative while the caret rests less than half a viewport below the document
  // start. That is a scroll position like any other, not a request to leave the view alone.
  return typewriterBand().scrollTarget(cursor.center().y(), scrollY(), scrollBar->minimum(), scrollBar->maximum());
}

void EditorView::ensureCursorVisible() {
  // The preview's reading position is independent of document commands and
  // history selection restoration. Explicit navigation uses scrollToNode /
  // scrollToCursorCentered; following the source is owned by DocumentTab.
  if (livePreview_ || togglingTaskCheckbox_ || dragState_ == DragState::Dragging) {
    return;
  }
  const QRectF cursor = effectiveCursorRect();
  if (cursor.isEmpty() || viewport()->height() <= 0) {
    return;
  }
  if (typewriterMode_) {
    return;
  }

  QScrollBar* bar = verticalScrollBar();
  const qreal top = scrollY();
  const qreal bottom = top + viewport()->height();
  const qreal margin = qMin<qreal>(24.0, viewport()->height() / 4.0);
  // A mouse click on a visible line must leave it under the pointer. Apply the comfort
  // margin only after the caret actually leaves the viewport, as with code-fence scrolling.
  if (cursor.top() < top) {
    bar->setValue(qRound(cursor.top() - margin));
  } else if (cursor.bottom() > bottom) {
    bar->setValue(qRound(cursor.bottom() + margin - viewport()->height()));
  }
}

void EditorView::scrollToCursorCentered() {
  if (togglingTaskCheckbox_) {
    return;
  }
  // An explicit jump supersedes any in-flight typewriter scrolling.
  stopScrollAnimation();
  const QRectF cursor = effectiveCursorRect();
  if (cursor.isEmpty()) {
    return;
  }
  const std::optional<int> target = typewriterScrollTarget(cursor);
  if (!target) {
    return;
  }
  verticalScrollBar()->setValue(*target);
}

void EditorView::setTypewriterMode(bool enabled) {
  if (typewriterMode_ == enabled)
    return;
  stopScrollAnimation();
  typewriterMode_ = enabled;
  updateScrollBars();
  if (enabled && cursorHit_.isValid()) {
    scrollToCursorCentered();
  } else if (!enabled) {
    // Clamp scroll back to normal range [0, normalMax].
    QScrollBar* sb = verticalScrollBar();
    sb->setValue(qBound(sb->minimum(), sb->value(), sb->maximum()));
  }
}

void EditorView::setTypewriterCursorMiddle(bool enabled) {
  if (typewriterCursorMiddle_ == enabled)
    return;
  typewriterCursorMiddle_ = enabled;
  updateScrollBars();
  if (typewriterMode_ && cursorHit_.isValid()) {
    scrollToCursorCentered();
  } else if (typewriterMode_) {
    // Both bands overscroll, by different amounts: re-clamp any overshoot of the previous band.
    QScrollBar* sb = verticalScrollBar();
    sb->setValue(qBound(sb->minimum(), sb->value(), sb->maximum()));
  }
}

void EditorView::stopScrollAnimation() {
  smoothScroll_.stop();
  smoothScrollIsTypewriter_ = false;
}

void EditorView::scrollToCursorCenteredAnimated() {
  if (togglingTaskCheckbox_) {
    return;
  }
  const QRectF cursor = effectiveCursorRect();
  if (cursor.isEmpty()) {
    return;
  }

  QScrollBar* scrollBar = verticalScrollBar();
  const std::optional<int> target = typewriterScrollTarget(cursor);
  if (!target) {
    return;
  }

  const int current = scrollBar->value();
  if (current == *target) {
    return;
  }

  stopScrollAnimation();
  if (!smoothAnimationsEnabled_) {
    scrollBar->setValue(*target);
    return;
  }

  smoothScrollIsTypewriter_ = typewriterMode_;
  smoothScroll_.scrollTo(
      *target,
      [this]() -> std::optional<int> {
        const QRectF c = effectiveCursorRect();
        return c.isEmpty() ? std::nullopt : typewriterScrollTarget(c);
      },
      110, 280);
}

const BlockLayout* EditorView::blockAtViewportPos(QPointF viewportPos) const {
  if (!layout_ || isLayoutPending()) {
    return nullptr;
  }
  return layout_->blockAt(QPointF(viewportPos.x(), viewportPos.y() + scrollY()), theme_);
}

const BlockLayout* EditorView::blockLayoutForNode(NodeId id) const {
  if (!layout_ || isLayoutPending()) {
    return nullptr;
  }
  return layout_->block(id, theme_);
}

HitTestResult EditorView::hitForCursorPosition(CursorPosition position) const {
  if (!layout_ || isLayoutPending()) {
    return {};
  }
  return editor_geometry::hitForCursorPosition(*layout_, theme_, position);
}

HitTestResult EditorView::hitTest(QPointF viewportPos) const {
  PerfTimer perf("view.hitTest");
  emit hitTestAboutToStart();
  if (!layout_ || isLayoutPending()) {
    return {};
  }
  const QPointF documentPos(viewportPos.x(), viewportPos.y() + scrollY());
  HitTestResult hit = layout_->hitTest(documentPos, theme_);
  if (hit.isValid()) {
    const NodeId hostId = layout_->topLevelBlockIdFor(hit.blockId);
    const auto openIt = openSequenceMenus_.constFind(hostId);
    if (openIt != openSequenceMenus_.cend() && !openIt->isEmpty()) {
      if (const BlockLayout* block = layout_->blockIfPromoted(hostId)) {
        const HitTestResult interactive = block->hitTest(documentPos, theme_, codeFenceScroll_, &openIt.value());
        if (interactive.isValid() && (!interactive.linkHref.isEmpty() || !interactive.toolTip.isEmpty() ||
                                      !interactive.mermaidMenuActorId.isEmpty())) {
          hit = interactive;
        }
      }
    }
  }
  // The virtual trailing paragraph sits after the last block's content, so as a
  // selection endpoint it is the END of that block — not offset 0. Resolve it
  // here so drag/shift-click selection from the document end selects back
  // through the block content, and serialization copies it, with no special
  // casing downstream.
  if (hit.zone == HitTestResult::Zone::BlockAfter) {
    if (const BlockLayout* block = layout_->block(hit.blockId, theme_)) {
      hit.textOffset = selectableLength(block);
    }
  }
  return hit;
}

// ─── scroll-bar / lazy-promotion / viewport anchor + pin ─────────────────────

void EditorView::scrollContentsBy(int dx, int dy) {
  // Wheel/slider/navigation changes establish a new reading position. Clear
  // before ensureVisibleBuilt captures its anchor, rather than after promotion.
  if (dy != 0 && !inScrollBuild_)
    viewportScrollRemainder_ = 0.0;
  QAbstractScrollArea::scrollContentsBy(dx, dy);
  if (layout_ && document_) {
    ensureVisibleBuilt();
    if (!inScrollBuild_ && isVisible()) {
      // Postpone speculative layout, but let the scheduled trim run even during a long scroll.
      viewportPrefetchDeadline_.setRemainingTime(kViewportIdleMs);
      if (!viewportPrefetchTimer_->isActive())
        viewportPrefetchTimer_->start(kViewportIdleMs);
    }
  }
  updateCodeControls();
  updateTableToolbar();
  if (!inScrollBuild_ && !publishingLayout_ && !isLayoutPending())
    emit viewportPositionChanged();
}

void EditorView::ensureVisibleBuilt() {
  if (isLayoutPending() || !layout_ || !document_ || inScrollBuild_ || viewport()->height() <= 0) {
    return;
  }
  const QRectF vis = documentViewportRect();
  // Geometry needed by painting/hit-testing stays synchronous. Overscan is
  // promoted separately, after scrolling settles, with a bounded idle budget.
  const qreal buffer = 80.0;
  const QPair<qsizetype, qsizetype> range = layout_->slotRangeOverlappingY(vis.top() - buffer, vis.bottom() + buffer);
  if (range.first < 0) {
    return;
  }
  // A typewriter follow that is still scrolling aims at where the estimates put the caret. Once the
  // caret has been resolved against the measured blocks, it is aimed again.
  const bool following = typewriterMode_ && smoothScroll_.isAnimating() && smoothScrollIsTypewriter_;
  bool moved = false;
  {
    // Promoting estimated slots to measured ones changes totalHeight; pin the topmost visible block
    // so the snap is absorbed entirely into the scrollbar range/value and never moves the content.
    ScopedViewportPin pin(*this);
    layout_->ensureBuilt(range.first, range.second, theme_);
    moved = resolveCaretAfterPromotion();
  }
  if (following && moved) {
    stopScrollAnimation();
    scrollToCursorCenteredAnimated();
  }
  if (isVisible() && viewportPrefetchTimer_ && !viewportPrefetchTimer_->isActive())
    viewportPrefetchTimer_->start(kViewportIdleMs);
}

bool EditorView::resolveCaretAfterPromotion() {
  // A drag keeps its caret hidden and resolves it when the button is released.
  if (!cursorHit_.isValid() || dragState_ == DragState::Dragging || !layout_) {
    return false;
  }
  // A hit is as old as the place its block had when it was resolved.
  const auto* block = layout_->blockIfPromoted(cursorHit_.blockId);
  if (!block || block->rect() == cursorHit_.blockRect) {
    return false;
  }
  QRect dirty = uniteDocumentRectDirty({}, effectiveCursorRect(), scrollY(), viewport()->size());
  const QPointF blockShift = block->rect().topLeft() - cursorHit_.blockRect.topLeft();
  if (hasVisualCaret_ && !blockShift.isNull()) {
    visualCaretDocumentRect_.translate(blockShift);
  }
  updateCursorHitFromPosition();
  dirty = uniteDocumentRectDirty(dirty, effectiveCursorRect(), scrollY(), viewport()->size());
  diag::updateViewport(viewport(), dirty.isEmpty() ? viewport()->rect() : dirty);
  return true;
}

void EditorView::prefetchViewport() {
  if (!layout_ || !document_ || loading_ || isLayoutPending() || !isVisible() || inScrollBuild_)
    return;
  if (layout_->hasPendingViewportEstimates()) {
    viewportPrefetchTimer_->start(kViewportIdleMs);
    return;
  }
  PerfTimer perf("view.prefetch");
  // Re-read the current viewport on every slice: scrolls, edits, resizes and
  // theme/document changes replace the request rather than leaving old work.
  const auto vis = documentViewportRect();
  const qreal buffer = viewport()->height() * 1.5;
  const auto range = layout_->slotRangeOverlappingY(vis.top() - buffer, vis.bottom() + buffer);
  const auto remaining = viewportPrefetchDeadline_.remainingTime();
  const auto trim = [&] {
    PerfTimer trimPerf("view.prefetch.trim");
    // Allow fast reversals during scrolling. Once idle the overscan already covers
    // nearby blocks, so avoid retaining distant tables just to fill the budget.
    const auto budget = remaining > 0 ? 64 : range.second - range.first + 1;
    layout_->trimDetails(range.first, range.second, theme_,
                         {selection_.anchor.blockId, selection_.focus.blockId, editingHtmlBlockId_}, budget);
  };
  if (remaining > 0) {
    // Eviction preserves measured heights. No viewport pin or caret adjustment is needed.
    trim();
    viewportPrefetchTimer_->start(static_cast<int>(remaining));
    return;
  }
  bool complete = true;
  {
    ScopedViewportPin pin(*this);
    {
      PerfTimer buildPerf("view.prefetch.build");
      complete = layout_->prefetch(range.first, range.second, theme_);
    }
    trim();
  }
  // A block above the viewport that measures taller moves everything below it in the document
  // while the pin keeps it on screen: the text stays, the stored caret rectangle does not.
  resolveCaretAfterPromotion();
  if (!complete)
    viewportPrefetchTimer_->start(16);
}

EditorView::ViewportAnchor EditorView::captureViewportAnchor(NodeId preferNode) const {
  ViewportAnchor anchor;
  if (!layout_ || layout_->slotCount() == 0 || viewport()->height() <= 0) {
    return anchor;
  }
  qsizetype slot = -1;
  if (preferNode.isValid()) {
    slot = layout_->topLevelIndexFor(preferNode); // honor the caller's preferred block (e.g. cursor)
  }
  if (slot < 0) {
    // Default reference: the topmost block visible at the top of the viewport.
    const QRectF vis = documentViewportRect();
    const QPair<qsizetype, qsizetype> visRange = layout_->slotRangeOverlappingY(vis.top(), vis.bottom());
    slot = visRange.first;
  }
  if (slot < 0 || slot >= layout_->slotCount()) {
    return anchor;
  }
  anchor.valid = true;
  anchor.nodeId = layout_->slotNodeId(slot); // node id survives re-parse / reorder / full rebuild
  anchor.screenOffset = layout_->slotTop(slot) - scrollY();
  if (preferNode.isValid() && preferNode != anchor.nodeId) {
    if (const auto* child = layout_->blockIfPromoted(preferNode)) {
      anchor.childId = preferNode;
      anchor.childScreenOffset = child->rect().top() - scrollY();
    }
  }
  return anchor;
}

bool EditorView::restoreViewportAnchor(const ViewportAnchor& anchor) {
  if (!anchor.valid || !layout_) {
    viewportScrollRemainder_ = 0.0;
    return false;
  }
  qreal logicalScroll;
  const auto* child = anchor.childId.isValid() ? layout_->blockIfPromoted(anchor.childId) : nullptr;
  if (child) {
    logicalScroll = child->rect().top() - anchor.childScreenOffset;
  } else {
    const qsizetype slot = layout_->topLevelIndexFor(anchor.nodeId);
    if (slot < 0) {
      viewportScrollRemainder_ = 0.0;
      return false; // block removed by the change — leave cursor-follow to decide
    }
    logicalScroll = layout_->slotTop(slot) - anchor.screenOffset;
  }
  QScrollBar* bar = verticalScrollBar();
  const qreal previousScroll = scrollY();
  const int oldBarValue = bar->value();
  const int target = qBound(bar->minimum(), qRound(logicalScroll), bar->maximum());
  // Keep the fraction even if the integer value does not change. A clamped
  // boundary cannot preserve the anchor, so discard its unreachable remainder.
  viewportScrollRemainder_ =
      logicalScroll >= bar->minimum() && logicalScroll <= bar->maximum() ? logicalScroll - target : 0.0;
  // Suppress the valueChanged -> scrollContentsBy -> ensureVisibleBuilt cascade whether or not a
  // ScopedViewportPin already holds the guard.
  const bool prev = inScrollBuild_;
  inScrollBuild_ = true;
  bar->setValue(target);
  smoothScroll_.adjustForLayoutShift(static_cast<qreal>(target - oldBarValue));
  inScrollBuild_ = prev;
  if (scrollY() == previousScroll)
    return false;
  // A fractional-only move emits no scrollbar signal. Paint, hit testing,
  // caret and inline controls must still share the same precise origin.
  updateCodeControls();
  updateTableToolbar();
  diag::updateViewport(viewport());
  return true;
}

EditorView::ScopedViewportPin::ScopedViewportPin(EditorView& view, NodeId preferNode)
    : view_(view), anchor_(view_.captureViewportAnchor(preferNode)), prevGuard_(view_.inScrollBuild_) {
  view_.inScrollBuild_ = true;
}

EditorView::ScopedViewportPin::~ScopedViewportPin() {
  view_.updateScrollBars();             // range may have changed; value clamp is harmless under the guard
  view_.restoreViewportAnchor(anchor_); // re-derive value so the captured block stays on screen
  view_.inScrollBuild_ = prevGuard_;
}

void EditorView::updateScrollBars() {
  const int pageStep = qMax(1, viewport()->height());
  const int vh = viewport()->height();
  const int normalMax = layout_ ? qMax(0, static_cast<int>(std::ceil(layout_->totalHeight() - vh))) : 0;
  verticalScrollBar()->setPageStep(pageStep);
  // singleStep is one line of body text. Qt scrolls QApplication::wheelScrollLines() of them per
  // wheel notch, so a notch covers as many lines as the OS is set to, however tall the window is.
  verticalScrollBar()->setSingleStep(bodyLineHeight(theme_));
  if (typewriterMode_) {
    // Let the caret rest inside its typewriter band on the first and last line as well: the
    // document scrolls past both ends by exactly what the band needs there (half a viewport for
    // the centered band, a third for the comfort band).
    const TypewriterBand band = typewriterBand();
    verticalScrollBar()->setRange(-band.overscrollAbove(), normalMax + band.overscrollBelow(vh));
  } else {
    verticalScrollBar()->setRange(0, normalMax);
  }
}

QRectF EditorView::documentViewportRect() const {
  return QRectF(0, scrollY(), viewport()->width(), viewport()->height());
}

qreal EditorView::scrollY() const {
  return static_cast<qreal>(verticalScrollBar()->value()) + viewportScrollRemainder_;
}

QPointF EditorView::mapDocumentToViewport(const QPointF& documentPos) const {
  return QPointF(documentPos.x(), documentPos.y() - scrollY());
}

void EditorView::applyScrollBarStyle() {
  const QString background = theme_.backgroundColor().name(QColor::HexRgb);
  setStyleSheet(QStringLiteral("EditorView { background:%1; border:0; }").arg(background) +
                scrollBarStyleSheet(theme_.backgroundColor(), theme_.textColor()));
}

// ─── horizontal scrolling within a block ──────────────────────────────────────

void EditorView::setCodeFenceScroll(CodeFenceScrollController* controller) {
  codeFenceScroll_ = controller ? controller : &localScroll_;
  if (layout_) {
    layout_->setCodeFenceScroll(codeFenceScroll_);
  }
}

bool EditorView::scrollBlockHorizontally(QWheelEvent* event, bool horizontal) {
  if (codeFenceScroll_ == nullptr || layout_ == nullptr) {
    return false;
  }
  const HitTestResult hit = hitTest(event->position());
  if (!hit.isValid()) {
    return false;
  }
  const BlockLayout* block = layout_->blockIfPromoted(hit.blockId);
  const auto area = block ? block->horizontalScrollRect(theme_) : QRectF();
  if (area.isEmpty())
    return false;
  const QPoint pixels = event->pixelDelta();
  const QPoint angles = event->angleDelta();
  const qreal step = TextFontMetrics(theme_.codeFont()).horizontalAdvance(QLatin1Char('M')) * 3.0;
  const qreal delta =
      pixels.isNull() ? (horizontal ? angles.x() : angles.y()) * step / 120 : (horizontal ? pixels.x() : pixels.y());
  const qreal current = codeFenceScroll_->offsetFor(hit.blockId);
  codeFenceScroll_->setOffset(hit.blockId,
                              qBound<qreal>(0, current - delta, block->horizontalContentWidth() - area.width()));
  diag::updateViewport(viewport());
  return true;
}

void EditorView::dragHorizontalScrollBarTo(NodeId blockId, QPointF viewportPos) {
  if (codeFenceScroll_ == nullptr || layout_ == nullptr || !blockId.isValid()) {
    return;
  }
  const BlockLayout* block = layout_->blockIfPromoted(blockId);
  if (block == nullptr) {
    return;
  }
  const auto content = block->horizontalScrollRect(theme_);
  if (content.isEmpty())
    return;
  const qreal totalW = block->horizontalContentWidth();
  const qreal visibleW = content.width();
  const qreal stripH = BlockLayout::scrollBarStripHeight(theme_);
  const QRectF strip(content.left(), content.bottom() - stripH, content.width(), stripH);
  const qreal thumbW = qMax<qreal>(24.0, strip.width() * visibleW / totalW);
  const qreal trackRange = qMax<qreal>(1.0, strip.width() - thumbW);
  // Scroll is vertical-only, so a document x equals its viewport x.
  const qreal t = qBound<qreal>(0.0, (viewportPos.x() - strip.left() - thumbW * 0.5) / trackRange, 1.0);
  const qreal maxOffset = totalW - visibleW;
  codeFenceScroll_->setOffset(blockId, t * maxOffset);
  diag::updateViewport(viewport());
}

void EditorView::ensureHorizontalCursorVisible() {
  if (codeFenceScroll_ == nullptr || layout_ == nullptr) {
    return;
  }
  if (!cursorHit_.isValid() ||
      (cursorHit_.zone != HitTestResult::Zone::Code && cursorHit_.zone != HitTestResult::Zone::TableCell))
    return;
  const auto* block = layout_->blockIfPromoted(cursorHit_.blockId);
  const auto content = block ? block->horizontalScrollRect(theme_) : QRectF();
  if (content.isEmpty())
    return;
  const qreal maxW = block->horizontalContentWidth();
  const qreal visibleW = content.width();
  const qreal current = codeFenceScroll_->offsetFor(cursorHit_.blockId);
  const qreal caretX = effectiveCursorRect().left() + current - content.left();
  const auto font = block->type() == BlockType::Table ? theme_.paragraphFont() : block->literalFont();
  const qreal margin = qMin(visibleW / 3, TextFontMetrics(font).horizontalAdvance(QLatin1Char('M')) * 2.0);
  qreal next = current;
  // Only scroll when the caret is genuinely OUTSIDE the visible window. The earlier margin-based
  // test (caretX < current+margin / caretX > current+visibleW-margin) also fired on a click whose
  // caret was already visible but within `margin` of an edge — that shifted the content, which
  // desynchronized a drag's anchor (captured from the pre-scroll hit) from its focus (resolved at
  // the post-scroll offset): the caret then "jumped" sideways by ~margin the moment the drag began.
  // A click places the caret at a visible spot, so it must not move; typing/keyboard nav can push
  // the caret fully off-screen, and those cases still scroll to reveal it (with a small margin).
  if (caretX < current) {
    next = qMax<qreal>(0.0, caretX - margin);
  } else if (caretX > current + visibleW) {
    next = qMin<qreal>(maxW - visibleW, caretX - visibleW + margin);
  }
  if (next != current) {
    codeFenceScroll_->setOffset(cursorHit_.blockId, next);
    diag::updateViewport(viewport());
  }
}

} // namespace muffin
