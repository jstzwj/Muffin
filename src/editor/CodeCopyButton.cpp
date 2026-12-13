#include "editor/CodeCopyButton.h"

#include "theme/RenderTheme.h"

#include <QPainter>
#include <QPainterPath>

namespace muffin {

CodeCopyButton::CodeCopyButton(QWidget* viewport) : QToolButton(viewport) {
  setObjectName(QStringLiteral("codeCopyButton"));
  setFocusPolicy(Qt::NoFocus);
  setCursor(Qt::PointingHandCursor);
  setFixedSize(26, 26);
  hide();
  feedback_.setSingleShot(true);
  connect(&feedback_, &QTimer::timeout, this, [this] { update(); });
}

void CodeCopyButton::showFor(NodeId block, const QRect& bounds, const QRect& languageEditor, const RenderTheme& theme) {
  QRect target(QPoint(), size());
  target.moveTopRight(bounds.topRight() + QPoint(-8, 6));
  if (target.intersects(languageEditor))
    target.moveRight(languageEditor.left() - 6);
  if (!bounds.contains(target)) {
    hide();
    return;
  }
  if (blockId_ != block) {
    feedback_.stop();
    blockId_ = block;
    update();
  }
  if (background_ != theme.codeBlockBackgroundColor() || foreground_ != theme.textColor()) {
    background_ = theme.codeBlockBackgroundColor();
    foreground_ = theme.textColor();
    update();
  }
  move(target.topLeft());
  show();
}

void CodeCopyButton::showCopied() {
  feedback_.start(1500);
  update();
}

void CodeCopyButton::hideEvent(QHideEvent* event) {
  feedback_.stop();
  blockId_ = {};
  QToolButton::hideEvent(event);
}

void CodeCopyButton::paintEvent(QPaintEvent*) {
  QPainter painter(this);
  painter.setRenderHint(QPainter::Antialiasing);
  const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
  QColor border = foreground_;
  border.setAlpha(38);
  painter.setPen(border);
  painter.setBrush(background_);
  painter.drawRoundedRect(box, 5, 5);
  if (underMouse() || isDown()) {
    QColor hover = foreground_;
    hover.setAlpha(isDown() ? 36 : 18);
    painter.setPen(Qt::NoPen);
    painter.setBrush(hover);
    painter.drawRoundedRect(box, 5, 5);
  }
  painter.translate(rect().center() + QPoint(1, 1));
  painter.setBrush(Qt::NoBrush);
  painter.setPen(QPen(foreground_, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
  QPainterPath path;
  if (feedback_.isActive()) {
    path.moveTo(-6, 0);
    path.lineTo(-2, 4);
    path.lineTo(6, -5);
  } else {
    painter.drawRoundedRect(QRectF(-2.5, -2.5, 9, 9), 1.5, 1.5);
    path.moveTo(-5.5, 2);
    path.quadTo(-6.5, 2, -6.5, 0.5);
    path.lineTo(-6.5, -5);
    path.quadTo(-6.5, -6.5, -5, -6.5);
    path.lineTo(0.5, -6.5);
    path.quadTo(2, -6.5, 2, -5.5);
  }
  painter.drawPath(path);
}

} // namespace muffin
