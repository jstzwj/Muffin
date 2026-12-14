#pragma once

#include <QAbstractScrollArea>
#include <QScrollBar>
#include <QTimer>

#include <algorithm>
#include <functional>
#include <utility>

namespace muffin {

// Mouse moves supply the speed, but scrolling must keep extending a selection even
// when the pointer stops moving. Hit-test only the visible part of the document.
class SelectionAutoScroll final {
public:
  SelectionAutoScroll(QAbstractScrollArea* view, std::function<void(QPointF)> extend) : view_(view) {
    timer_.setInterval(50);
    QObject::connect(&timer_, &QTimer::timeout, view_, [this, extend = std::move(extend)] {
      const QPoint delta = scrollStep();
      const bool vertical = advance(view_->verticalScrollBar(), delta.y());
      const bool horizontal = advance(view_->horizontalScrollBar(), delta.x());
      if (!vertical && !horizontal) {
        stop();
        return;
      }
      if (timer_.isActive())
        extend(position_);
    });
  }

  // Only unwrapped source text has a horizontal scroll range. Its gutter is fixed.
  void track(QPointF position, int textLeft = -1) {
    position_ = position;
    textLeft_ = textLeft;
    if (scrollStep().isNull())
      stop();
    else if (!timer_.isActive())
      timer_.start();
  }

  void stop() { timer_.stop(); }

  QPointF clamped(QPointF point) const {
    const auto size = view_->viewport()->size();
    return {qBound(0.0, point.x(), qreal(qMax(0, size.width() - 1))),
            qBound(0.0, point.y(), qreal(qMax(0, size.height() - 1)))};
  }

private:
  static int step(qreal position, int start, int end) {
    constexpr int margin = 16;
    const bool before = position < (start + end) / 2.0;
    const qreal distance = before ? start + margin - position : position - (end - margin);
    if (distance <= 0)
      return 0;
    const int pixels = qBound(6, qRound(distance / 4.0), 28);
    return before ? -pixels : pixels;
  }

  QPoint scrollStep() const {
    const auto size = view_->viewport()->size();
    return {textLeft_ < 0 ? 0 : step(position_.x(), textLeft_, size.width()), step(position_.y(), 0, size.height())};
  }

  static bool advance(QScrollBar* bar, int delta) {
    const int old = bar->value();
    if (delta)
      bar->setValue(static_cast<int>(std::clamp<qint64>(qint64(old) + delta, bar->minimum(), bar->maximum())));
    return bar->value() != old;
  }

  QAbstractScrollArea* view_;
  QTimer timer_;
  QPointF position_;
  int textLeft_ = -1;
};

} // namespace muffin
