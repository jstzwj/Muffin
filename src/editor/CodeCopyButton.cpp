#include "editor/CodeCopyButton.h"
#include "editor/SmoothScrollController.h"

#include "theme/RenderTheme.h"

#include <QEnterEvent>
#include <QPainter>
#include <QPainterPath>
#include <cmath>

namespace muffin {

CodeCopyButton::CodeCopyButton(QWidget* viewport) : QToolButton(viewport) {
  setObjectName(QStringLiteral("codeCopyButton"));
  setFocusPolicy(Qt::NoFocus);
  setCursor(Qt::PointingHandCursor);
  setFixedSize(26, 26);
  hide();
  feedback_.setSingleShot(true);
  connect(&feedback_, &QTimer::timeout, this, [this] {
    animatingCheck_ = false;
    update();
  });
  animTimer_.setTimerType(Qt::PreciseTimer);
  connect(&animTimer_, &QTimer::timeout, this, [this] { onAnimTick(); });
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
    animatingCheck_ = false;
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
  checkProgress_ = 0.0;
  animatingCheck_ = true;
  copyClock_.start();
  startAnim();
  update();
}

void CodeCopyButton::hideEvent(QHideEvent* event) {
  feedback_.stop();
  animTimer_.stop();
  animatingCheck_ = false;
  hoverProgress_ = 0.0;
  hoverTarget_ = 0.0;
  blockId_ = {};
  QToolButton::hideEvent(event);
}

void CodeCopyButton::enterEvent(QEnterEvent* event) {
  QToolButton::enterEvent(event);
  hoverTarget_ = 1.0;
  startAnim();
}

void CodeCopyButton::leaveEvent(QEvent* event) {
  QToolButton::leaveEvent(event);
  hoverTarget_ = 0.0;
  startAnim();
}

void CodeCopyButton::startAnim() {
  animClock_.start();
  animTimer_.setInterval(screenAnimationIntervalMs(this));
  if (!animTimer_.isActive()) {
    animTimer_.start();
  }
}

void CodeCopyButton::onAnimTick() {
  const qreal dt = qBound<qreal>(1.0, static_cast<qreal>(animClock_.restart()), 50.0);
  const qreal tau = hoverTarget_ > hoverProgress_ ? 34.0 : 46.0;
  hoverProgress_ += (hoverTarget_ - hoverProgress_) * (1.0 - std::exp(-dt / tau));
  if (std::abs(hoverTarget_ - hoverProgress_) < 0.01) {
    hoverProgress_ = hoverTarget_;
  }
  if (animatingCheck_) {
    checkProgress_ = qBound<qreal>(0.0, static_cast<qreal>(copyClock_.elapsed()) / 220.0, 1.0);
    if (checkProgress_ >= 1.0) {
      animatingCheck_ = false;
    }
  }
  if (hoverProgress_ == hoverTarget_ && !animatingCheck_) {
    animTimer_.stop();
  }
  update();
}

void CodeCopyButton::paintEvent(QPaintEvent*) {
  QPainter painter(this);
  painter.setRenderHint(QPainter::Antialiasing);
  const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
  const bool copied = feedback_.isActive();
  const QColor successColor(22, 163, 74); // crisp emerald confirmation cue

  QColor border = copied ? successColor : foreground_;
  border.setAlpha(copied ? 130 : qRound(38.0 + 34.0 * hoverProgress_));
  painter.setPen(border);
  painter.setBrush(background_);
  painter.drawRoundedRect(box, 5, 5);

  if (hoverProgress_ > 0.005 || isDown() || copied) {
    QColor fill = copied ? successColor : foreground_;
    const qreal alpha = copied ? (isDown() ? 42.0 : 28.0) : (isDown() ? 36.0 : 20.0 * hoverProgress_);
    fill.setAlpha(qRound(alpha));
    painter.setPen(Qt::NoPen);
    painter.setBrush(fill);
    painter.drawRoundedRect(box, 5, 5);
  }

  painter.translate(rect().center() + QPoint(1, 1));
  if (copied) {
    // OutBack pop scale on the checkmark confirmation glyph.
    const qreal t = checkProgress_;
    constexpr qreal c1 = 1.70158;
    constexpr qreal c3 = c1 + 1.0;
    const qreal tm1 = t - 1.0;
    const qreal scale = 1.0 + c3 * tm1 * tm1 * tm1 + c1 * tm1 * tm1;
    const qreal clampedScale = qBound<qreal>(0.6, 0.65 + 0.35 * scale, 1.18);
    painter.scale(clampedScale, clampedScale);
  }
  painter.setBrush(Qt::NoBrush);
  painter.setPen(QPen(copied ? successColor : foreground_, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
  QPainterPath path;
  if (copied) {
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
