#include "editor/HtmlBlockHoverController.h"

#include "render/BlockLayout.h"
#include "render/DocumentLayout.h"
#include "theme/RenderTheme.h"

#include <QFont>
#include <QPainter>

namespace muffin {

QRectF HtmlBlockHoverController::overlayViewportRect(const Inputs& inputs) const {
  if (!inputs.layout) {
    return {};
  }
  const NodeId id = inputs.editingHtmlBlockId.isValid() ? inputs.editingHtmlBlockId : visibleHtmlHoverBlockId_;
  const BlockLayout* block = inputs.layout->blockIfPromoted(id);
  if (!block || block->type() != BlockType::HtmlBlock) {
    return {};
  }
  auto rect = block->rect().translated(0, -inputs.scrollY);
  if (block->htmlContainer() && !block->literalEditing()) {
    if (rect.height() == 0)
      rect.setTop(rect.bottom() - 20);
    else
      rect.setHeight(20);
  }
  return rect;
}

QRectF HtmlBlockHoverController::buttonViewportRect(const Inputs& inputs) const {
  const QRectF overlay = overlayViewportRect(inputs);
  if (overlay.isEmpty()) {
    return {};
  }
  return QRectF(overlay.right() - 30.0, overlay.top(), 24.0, 20.0);
}

void HtmlBlockHoverController::paint(QPainter& painter, const Inputs& inputs, const QRect& viewportRect) const {
  const QRectF overlay = overlayViewportRect(inputs);
  if (overlay.isEmpty() || !viewportRect.intersects(overlay.toAlignedRect())) {
    return;
  }

  const QRectF buttonRect = buttonViewportRect(inputs);

  painter.save();
  painter.setRenderHint(QPainter::Antialiasing, true);

  const QColor bg = inputs.theme && inputs.theme->backgroundColor().isValid() ? inputs.theme->backgroundColor()
                                                                              : QColor(Qt::white);
  const QColor text =
      inputs.theme && inputs.theme->textColor().isValid() ? inputs.theme->textColor() : QColor(87, 96, 110);
  const QColor muted =
      inputs.theme && inputs.theme->mutedTextColor().isValid() ? inputs.theme->mutedTextColor() : QColor(132, 138, 148);
  const bool isDark = bg.lightness() < 128;

  // Only paint the subtle wash and "HTML" badge in rendered (non-editing) mode.
  // In editing mode, the overlay would obscure the syntax-highlighted source.
  if (!inputs.editingHtmlBlockId.isValid()) {
    const QRectF labelRect(overlay.right() - 76.0, overlay.top(), 70.0, 20.0);

    QColor wash = text;
    wash.setAlpha(isDark ? 20 : 14);
    painter.setPen(Qt::NoPen);
    painter.setBrush(wash);
    painter.drawRoundedRect(overlay, 3.0, 3.0);

    const qreal lift = isDark ? 0.08 : 0.04;
    const QColor pillBg = QColor::fromRgbF(bg.redF() * (1.0 - lift) + text.redF() * lift,
                                           bg.greenF() * (1.0 - lift) + text.greenF() * lift,
                                           bg.blueF() * (1.0 - lift) + text.blueF() * lift);
    QColor pillBorder = text;
    pillBorder.setAlpha(isDark ? 48 : 34);
    painter.setPen(QPen(pillBorder, 1.0));
    painter.setBrush(pillBg);
    painter.drawRoundedRect(labelRect.adjusted(-2.0, 0.5, 2.0, -0.5), 4.0, 4.0);

    QFont badgeFont = inputs.theme ? inputs.theme->paragraphFont() : QFont();
    badgeFont.setPointSizeF(qMax<qreal>(8.0, badgeFont.pointSizeF() * 0.75));
    painter.setFont(badgeFont);
    painter.setPen(muted);
    painter.drawText(labelRect.adjusted(4, 0, -28, 0), Qt::AlignVCenter | Qt::AlignRight, QStringLiteral("HTML"));
  }

  QColor buttonInk = text;
  buttonInk.setAlpha(210);
  painter.setPen(buttonInk);
  painter.drawText(buttonRect, Qt::AlignCenter, QStringLiteral("</>"));
  painter.restore();
}

HtmlBlockHoverController::Dirty HtmlBlockHoverController::setHoveredBlock(NodeId blockId, const Inputs& inputs) {
  if (blockId == visibleHtmlHoverBlockId_) {
    return {};
  }
  const QRect oldRect = overlayViewportRect(inputs).adjusted(-2, -2, 2, 2).toAlignedRect();
  if (!inputs.editingHtmlBlockId.isValid()) {
    visibleHtmlHoverBlockId_ = blockId;
  }
  // Only the new position is repainted when something is actually hovered —
  // moving the mouse off every block (blockId cleared) repaints just the old
  // overlay to erase it.
  const QRect newRect =
      visibleHtmlHoverBlockId_.isValid() ? overlayViewportRect(inputs).adjusted(-2, -2, 2, 2).toAlignedRect() : QRect();
  return {oldRect, newRect};
}

HtmlBlockHoverController::Dirty HtmlBlockHoverController::clear(const Inputs& inputs) {
  const QRect oldRect = overlayViewportRect(inputs).adjusted(-2, -2, 2, 2).toAlignedRect();
  if (!inputs.editingHtmlBlockId.isValid()) {
    visibleHtmlHoverBlockId_ = {};
  }
  return {oldRect, {}};
}

} // namespace muffin
