#include "editor/EditorView.h"
#include "editor/SmoothScrollController.h"
#include "document/MarkdownDocument.h"
#include "render/BlockLayout.h"
#include <QApplication>
#include <QGuiApplication>
#include <QInputMethod>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>
#include <QTimer>
#include <QCoreApplication>

namespace muffin {
namespace {
const BlockLayout* nestedBlockAt(const BlockLayout* block, QPointF point) {
  if (!block)
    return nullptr;
  // Use the actual child rectangles, not text hit-testing: a handle also owns
  // code, images, empty items and the whitespace inside its list item.
  for (const auto& child : block->children()) {
    const auto rect = child->rect();
    if (point.y() >= rect.top() && point.y() < rect.bottom() && point.x() >= rect.left())
      return nestedBlockAt(child.get(), point);
  }
  return block;
}
}
void EditorView::setBlockHandlesEnabled(bool enabled) {
  blockHandlesEnabled_ = enabled;
  cancelBlockInteraction();
}
bool EditorView::blockHandlesAvailable() const {
  return blockHandlesEnabled_ && !editingLocked_ && !livePreview_ && !loading_ && !isLayoutPending() && document_ &&
         layout_;
}
void EditorView::cancelBlockInteraction() {
  if (!blockHandleTarget_.isValid() && !blockHandlePressed_ && !blockHandleDragging_)
    return;
  blockHandleTarget_ = {};
  blockDragSource_ = {};
  blockDropTarget_ = {};
  blockHandlePressed_ = blockHandleDragging_ = false;
  if (blockDragScrollTimer_)
    blockDragScrollTimer_->stop();
  if (blockHandleFadeTimer_)
    blockHandleFadeTimer_->stop();
  blockHandleOpacity_ = smoothAnimationsEnabled_ ? 0.0 : 1.0;
  blockHandleFadeTarget_ = blockHandleOpacity_;
  viewport()->setToolTip({});
  viewport()->unsetCursor();
  viewport()->update();
}

void EditorView::startBlockHandleFade(qreal target) {
  if (!smoothAnimationsEnabled_) {
    if (blockHandleFadeTimer_) {
      blockHandleFadeTimer_->stop();
    }
    blockHandleOpacity_ = target;
    blockHandleFadeTarget_ = target;
    return;
  }
  if (!blockHandleFadeTimer_) {
    blockHandleFadeTimer_ = new QTimer(this);
    blockHandleFadeTimer_->setTimerType(Qt::PreciseTimer);
    connect(blockHandleFadeTimer_, &QTimer::timeout, this, [this] {
      blockHandleFadeElapsed_ += qBound<qreal>(1.0, static_cast<qreal>(blockHandleFadeClock_.restart()), 50.0);
      constexpr qreal kDurationMs = 120.0;
      const qreal t = qBound<qreal>(0.0, blockHandleFadeElapsed_ / kDurationMs, 1.0);
      const qreal inv = 1.0 - t;
      const qreal eased = 1.0 - inv * inv * inv;
      blockHandleOpacity_ = blockHandleFadeStart_ + (blockHandleFadeTarget_ - blockHandleFadeStart_) * eased;
      if (t >= 1.0) {
        blockHandleOpacity_ = blockHandleFadeTarget_;
        blockHandleFadeTimer_->stop();
      }
      viewport()->update();
    });
  }
  blockHandleFadeStart_ = blockHandleOpacity_;
  blockHandleFadeTarget_ = target;
  blockHandleFadeElapsed_ = 0.0;
  blockHandleFadeClock_.start();
  blockHandleFadeTimer_->setInterval(screenAnimationIntervalMs(this));
  if (!blockHandleFadeTimer_->isActive()) {
    blockHandleFadeTimer_->start();
  }
}
BlockTarget EditorView::blockTargetAt(QPointF point) const {
  if (!blockHandlesAvailable())
    return {};
  const qreal y = qBound<qreal>(0, point.y(), viewport()->height() - 1) + scrollY();
  const auto range = layout_->slotRangeOverlappingY(y, y + 1);
  if (range.first < 0 || range.first >= layout_->slotCount())
    return {};
  const auto& structure = document_->blockStructure();
  const auto top = layout_->slotNodeId(range.first);
  const auto* block = nestedBlockAt(layout_->blockIfPromoted(top), {point.x(), y});
  const auto id = block ? block->nodeId() : top;
  return blockHandleDragging_ ? structure.targetInScope(id, blockDragSource_) : structure.targetFor(id);
}
QRectF EditorView::blockHandleRect() const {
  if (!blockHandlesAvailable() || !document_->blockStructure().resolve(blockHandleTarget_))
    return {};
  const auto* block = layout_->blockIfPromoted(blockHandleTarget_.id);
  if (!block)
    return {};
  const auto top = mapDocumentToViewport(block->rect().topLeft()).y();
  const qreal left = block->rect().left() - 26;
  return left >= 0 ? QRectF(left, qMax<qreal>(3, top), 22, 24) : QRectF{};
}
void EditorView::updateBlockHandleHover(QPointF point) {
  if (blockHandlePressed_)
    return;
  if (!blockHandlesAvailable()) {
    if (blockHandleTarget_.isValid())
      cancelBlockInteraction();
    return;
  }
  const auto handle = blockHandleRect();
  if (!handle.isEmpty() && handle.adjusted(-3, -4, 8, 4).contains(point)) {
    blockDragPosition_ = point;
    viewport()->setCursor(Qt::OpenHandCursor);
    viewport()->setToolTip(QCoreApplication::translate(
        "muffin::PrefsEditorPage", "Hover to open a block menu or drag to move the complete block."));
    viewport()->update();
    return;
  }
  const auto target = blockTargetAt(point);
  const auto* unit = document_->blockStructure().resolve(target);
  const auto next = unit && unit->movable && unit->contentEnd > unit->start ? target : BlockTarget{};
  if (next.id != blockHandleTarget_.id || next.revision != blockHandleTarget_.revision) {
    const bool appeared = !blockHandleTarget_.isValid() && next.isValid();
    blockHandleTarget_ = next;
    if (appeared) {
      blockHandleOpacity_ = smoothAnimationsEnabled_ ? 0.0 : 1.0;
      startBlockHandleFade(1.0);
    } else if (!next.isValid()) {
      startBlockHandleFade(0.0);
    }
    viewport()->update();
  }
  blockDragPosition_ = point;
  viewport()->setToolTip({});
  if (blockHandleRect().contains(point))
    viewport()->setCursor(Qt::OpenHandCursor);
}
bool EditorView::blockHandlePress(QMouseEvent* event) {
  if (event->button() != Qt::LeftButton || !blockHandleRect().contains(event->position()))
    return false;
  // Commit an IME before capturing the revision. A changed AST invalidates the
  // old target rather than letting a menu or drag mutate a different block.
  QGuiApplication::inputMethod()->commit();
  if (!document_->blockStructure().resolve(blockHandleTarget_)) {
    cancelBlockInteraction();
    return true;
  }
  stopScrollAnimation();
  blockDragSource_ = blockHandleTarget_;
  blockHandlePressPosition_ = blockDragPosition_ = event->position();
  blockHandlePressed_ = true;
  viewport()->setCursor(Qt::ClosedHandCursor);
  event->accept();
  return true;
}
void EditorView::updateBlockDrop(QPointF point) {
  blockDropTarget_ = {};
  if (!blockHandlesAvailable() || !document_->blockStructure().resolve(blockDragSource_)) {
    cancelBlockInteraction();
    return;
  }
  const auto target = blockTargetAt(point);
  const auto* block = layout_->blockIfPromoted(target.id);
  const auto* unit = document_->blockStructure().resolve(target);
  if (block && unit) {
    const bool after = point.y() + scrollY() > block->rect().center().y();
    if (document_->blockStructure().canMove(blockDragSource_, target, after)) {
      blockDropTarget_ = target;
      blockDropAfter_ = after;
    }
  }
  viewport()->update();
}
bool EditorView::blockHandleMove(QMouseEvent* event) {
  if (!blockHandlePressed_)
    return false;
  if (!(event->buttons() & Qt::LeftButton)) {
    cancelBlockInteraction();
    return false;
  }
  blockDragPosition_ = event->position();
  if (!blockHandleDragging_ &&
      (blockDragPosition_ - blockHandlePressPosition_).manhattanLength() >= QApplication::startDragDistance())
    blockHandleDragging_ = true;
  if (blockHandleDragging_) {
    updateBlockDrop(blockDragPosition_);
    if (!blockDragScrollTimer_) {
      blockDragScrollTimer_ = new QTimer(this);
      blockDragScrollTimer_->setInterval(30);
      connect(blockDragScrollTimer_, &QTimer::timeout, this, [this] {
        if (!blockHandleDragging_)
          return;
        const qreal y = blockDragPosition_.y();
        const int direction = y < 24 ? -1 : y > viewport()->height() - 24 ? 1 : 0;
        if (direction) {
          // The auto-scroll keeps its own speed, a twelfth of the viewport per tick: singleStep is one
          // line of text, the unit of the wheel, and says nothing about how fast a drag follows.
          const int step = qMax(16, viewport()->height() / 12);
          verticalScrollBar()->setValue(verticalScrollBar()->value() + direction * step);
          updateBlockDrop(blockDragPosition_);
        }
      });
    }
    if (blockHandleDragging_ && (blockDragPosition_.y() < 24 || blockDragPosition_.y() > viewport()->height() - 24))
      blockDragScrollTimer_->start();
    else
      blockDragScrollTimer_->stop();
  }
  event->accept();
  return true;
}
bool EditorView::blockHandleRelease(QMouseEvent* event) {
  if (!blockHandlePressed_ || event->button() != Qt::LeftButton)
    return false;
  if (blockHandleDragging_)
    updateBlockDrop(event->position());
  const auto source = blockDragSource_, destination = blockDropTarget_;
  const bool dragging = blockHandleDragging_, after = blockDropAfter_;
  const auto global = event->globalPosition().toPoint();
  cancelBlockInteraction();
  if (dragging) {
    if (source.isValid() && destination.isValid())
      emit blockMoveRequested(source, destination, after);
  } else if (source.isValid()) {
    emit blockMenuRequested(source, global);
  }
  event->accept();
  return true;
}
void EditorView::paintBlockHandle(QPainter& painter) const {
  const auto handle = blockHandleRect();
  if (handle.isEmpty())
    return;
  painter.save();
  painter.setRenderHint(QPainter::Antialiasing);
  const qreal handleAlpha = smoothAnimationsEnabled_ ? qBound<qreal>(0.0, blockHandleOpacity_, 1.0) : 1.0;
  QColor muted = theme_.textColor();
  muted.setAlphaF(0.55 * handleAlpha);
  if (blockHandleDragging_) {
    if (const auto* block = layout_->blockIfPromoted(blockDragSource_.id)) {
      const QRectF srcRect = block->rect().translated(0, -scrollY());
      auto tint = theme_.selectionColor();
      tint.setAlphaF(0.14);
      painter.fillRect(srcRect, tint);

      // Subtle rounded outline on the source block slot being lifted.
      QColor srcBorder = theme_.linkColor();
      srcBorder.setAlphaF(0.32);
      painter.setPen(QPen(srcBorder, 1.0, Qt::DashLine));
      painter.setBrush(Qt::NoBrush);
      painter.drawRoundedRect(srcRect.adjusted(0.5, 0.5, -0.5, -0.5), 4.0, 4.0);
    }
  }
  if (handle.contains(blockDragPosition_) || blockHandlePressed_) {
    auto color = muted;
    color.setAlphaF(0.12 * handleAlpha);
    painter.setPen(Qt::NoPen);
    painter.setBrush(color);
    painter.drawRoundedRect(handle, 4, 4);
  }
  painter.setPen(Qt::NoPen);
  painter.setBrush(muted);
  for (int row = 0; row < 3; ++row)
    for (int col = 0; col < 2; ++col)
      painter.drawEllipse(handle.center() + QPointF(col * 5 - 2.5, row * 5 - 5), 1.25, 1.25);

  if (blockHandleDragging_) {
    // Sleek accent drop-indicator line with leading dot at insertion point.
    if (blockDropTarget_.isValid()) {
      if (const auto* block = layout_->blockIfPromoted(blockDropTarget_.id)) {
        const auto rect = block->rect().translated(0, -scrollY());
        const auto y = blockDropAfter_ ? rect.bottom() : rect.top();
        const QColor accent = theme_.linkColor();
        painter.setPen(QPen(accent, 2.0, Qt::SolidLine, Qt::RoundCap));
        painter.drawLine(QPointF(rect.left() + 3.0, y), QPointF(rect.right(), y));
        painter.setPen(Qt::NoPen);
        painter.setBrush(accent);
        painter.drawEllipse(QPointF(rect.left(), y), 3.5, 3.5);
      }
    }

    // Floating semi-transparent ghost card tracking the pointer while dragging.
    const QSizeF ghostSize(qBound<qreal>(140.0, viewport()->width() * 0.34, 260.0), 38.0);
    const QRectF ghostRect(qBound<qreal>(8.0, blockDragPosition_.x() + 14.0,
                                         qMax<qreal>(8.0, viewport()->width() - ghostSize.width() - 8.0)),
                           qBound<qreal>(8.0, blockDragPosition_.y() - ghostSize.height() / 2.0,
                                         qMax<qreal>(8.0, viewport()->height() - ghostSize.height() - 8.0)),
                           ghostSize.width(), ghostSize.height());

    const QColor baseBg =
        theme_.pageBackgroundColor().isValid() ? theme_.pageBackgroundColor() : theme_.backgroundColor();
    const bool isDark = baseBg.lightness() < 128;
    QColor ghostBg = baseBg;
    ghostBg.setAlpha(isDark ? 215 : 228);
    QColor ghostShadow(0, 0, 0, isDark ? 92 : 34);
    QColor ghostBorder = theme_.linkColor();
    ghostBorder.setAlpha(isDark ? 120 : 100);

    painter.setPen(Qt::NoPen);
    painter.setBrush(ghostShadow);
    painter.drawRoundedRect(ghostRect.translated(0.0, 4.0), 8.0, 8.0);
    painter.setPen(QPen(ghostBorder, 1.0));
    painter.setBrush(ghostBg);
    painter.drawRoundedRect(ghostRect, 8.0, 8.0);

    // 6-dot handle + miniature placeholder bars inside ghost card.
    QColor ghostInk = theme_.textColor();
    ghostInk.setAlphaF(0.45);
    painter.setPen(Qt::NoPen);
    painter.setBrush(ghostInk);
    const QPointF gripCenter(ghostRect.left() + 15.0, ghostRect.center().y());
    for (int row = 0; row < 3; ++row)
      for (int col = 0; col < 2; ++col)
        painter.drawEllipse(gripCenter + QPointF(col * 4.5 - 2.25, row * 4.5 - 4.5), 1.1, 1.1);

    ghostInk.setAlphaF(0.32);
    painter.setBrush(ghostInk);
    painter.drawRoundedRect(QRectF(ghostRect.left() + 28.0, ghostRect.top() + 11.0, ghostRect.width() - 48.0, 4.5), 2.2,
                            2.2);
    ghostInk.setAlphaF(0.18);
    painter.setBrush(ghostInk);
    painter.drawRoundedRect(QRectF(ghostRect.left() + 28.0, ghostRect.top() + 21.0, ghostRect.width() * 0.52, 4.0), 2.0,
                            2.0);
  }
  painter.restore();
}
} // namespace muffin
