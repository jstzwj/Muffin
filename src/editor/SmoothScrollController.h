#pragma once

#include <QAbstractScrollArea>
#include <QApplication>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QScreen>
#include <QScopedValueRollback>
#include <QScrollBar>
#include <QTimer>
#include <QWheelEvent>
#include <QWindow>

#include <cmath>
#include <functional>
#include <optional>
#include <utility>

namespace muffin {

// Returns a frame interval matched to the widget's current screen refresh rate
// (e.g. 16ms at 60Hz, 8ms at 120Hz, 7ms at 144Hz, 4ms at 240Hz).
inline int screenAnimationIntervalMs(const QWidget* widget) {
  QScreen* screen = nullptr;
  if (widget) {
    if (const QWidget* top = widget->window(); top && top->windowHandle()) {
      screen = top->windowHandle()->screen();
    }
    if (!screen) {
      screen = widget->screen();
    }
  }
  if (!screen) {
    screen = QGuiApplication::primaryScreen();
  }
  const qreal hz = screen ? qBound<qreal>(30.0, screen->refreshRate(), 240.0) : 60.0;
  return qBound(4, qRound(1000.0 / hz), 16);
}

// Frame-rate-independent smooth vertical scrolling for QAbstractScrollArea views.
// - Discrete mouse wheel notches use exponential damping so consecutive ticks
//   blend into continuous momentum with immediate initial response.
// - High-precision trackpad/touch events (non-null pixelDelta) bypass animation
//   so OS native 1:1 tracking and inertia stay untouched.
// - Programmatic jumps (outline, find, typewriter) use a smooth OutQuint curve
//   and optionally re-sample a dynamic target while lazy layout measures blocks.
class SmoothScrollController final {
public:
  enum class Mode { Idle, Wheel, Jump };

  explicit SmoothScrollController(QAbstractScrollArea* view) : view_(view) {
    timer_.setObjectName(QStringLiteral("smoothScroll"));
    timer_.setTimerType(Qt::PreciseTimer);
    QObject::connect(&timer_, &QTimer::timeout, view_, [this] { onTick(); });
    if (QScrollBar* bar = view_ ? view_->verticalScrollBar() : nullptr) {
      QObject::connect(bar, &QScrollBar::sliderPressed, view_, [this] { stop(); });
    }
  }

  void setEnabled(bool enabled) {
    enabled_ = enabled;
    if (!enabled_) {
      stop();
    }
  }

  bool isEnabled() const { return enabled_; }
  bool isAnimating() const { return timer_.isActive(); }
  Mode mode() const { return mode_; }
  bool isApplyingValue() const { return applying_; }
  qreal targetValue() const { return target_; }

  void setAfterStepCallback(std::function<void()> callback) { afterStep_ = std::move(callback); }

  void stop() {
    timer_.stop();
    mode_ = Mode::Idle;
    targetResolver_ = {};
  }

  // Compensates in-flight scroll state when lazy layout promotion shifts the
  // scrollbar value to keep the visible anchor pinned.
  void adjustForLayoutShift(qreal delta) {
    if (!timer_.isActive() || delta == 0.0) {
      return;
    }
    start_ += delta;
    current_ += delta;
    target_ += delta;
  }

  // Handles a wheel event when smooth scrolling is enabled and the event comes
  // from a discrete mouse wheel. Returns true when consumed.
  bool handleWheel(const QWheelEvent* event) {
    if (!enabled_ || !view_ || !event || !view_->isVisible()) {
      return false;
    }
    if (event->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier)) {
      return false;
    }
    // Native pixel-level trackpads already provide smooth motion and inertia.
    if (!event->pixelDelta().isNull()) {
      stop();
      return false;
    }
    const int angleY = event->angleDelta().y();
    if (angleY == 0) {
      return false;
    }
    QScrollBar* bar = view_->verticalScrollBar();
    if (!bar || bar->maximum() <= bar->minimum()) {
      return false;
    }

    const int lines = qMax(1, QApplication::wheelScrollLines());
    const qreal steps = static_cast<qreal>(angleY) / 120.0;
    const qreal delta = -steps * static_cast<qreal>(lines) * static_cast<qreal>(qMax(1, bar->singleStep()));
    if (qFuzzyIsNull(delta)) {
      return false;
    }

    const bool activeWheel = timer_.isActive() && mode_ == Mode::Wheel;
    const qreal basePos = activeWheel ? current_ : static_cast<qreal>(bar->value());
    const bool reversing = activeWheel && ((target_ - current_) * delta < 0.0);
    const qreal baseTarget = (!activeWheel || reversing) ? basePos : target_;
    const qreal nextTarget =
        qBound<qreal>(static_cast<qreal>(bar->minimum()), baseTarget + delta, static_cast<qreal>(bar->maximum()));

    if (!activeWheel && qRound(nextTarget) == bar->value()) {
      return false;
    }

    mode_ = Mode::Wheel;
    targetResolver_ = {};
    if (!activeWheel) {
      current_ = static_cast<qreal>(bar->value());
      clock_.start();
    }
    target_ = nextTarget;
    startTimer();
    return true;
  }

  // Smoothly scrolls to `target` using an OutQuint easing curve. When smooth
  // scrolling is disabled, jumps immediately.
  void scrollTo(int target, std::function<std::optional<int>()> targetResolver = {}, int minDurationMs = 140,
                int maxDurationMs = 280) {
    if (!view_) {
      return;
    }
    QScrollBar* bar = view_->verticalScrollBar();
    if (!bar) {
      return;
    }
    const int clampedTarget = qBound(bar->minimum(), target, bar->maximum());
    if (!enabled_ || !view_->isVisible() || clampedTarget == bar->value()) {
      stop();
      applyValue(clampedTarget);
      return;
    }

    const qreal currentVal = timer_.isActive() ? current_ : static_cast<qreal>(bar->value());
    const qreal distance = std::abs(static_cast<qreal>(clampedTarget) - currentVal);
    mode_ = Mode::Jump;
    start_ = currentVal;
    current_ = currentVal;
    target_ = static_cast<qreal>(clampedTarget);
    targetResolver_ = std::move(targetResolver);
    durationMs_ = static_cast<qreal>(qBound(minDurationMs, qRound(110.0 + distance * 0.09), maxDurationMs));
    jumpElapsedMs_ = 0.0;
    clock_.start();
    startTimer();
  }

private:
  void startTimer() {
    timer_.setInterval(screenAnimationIntervalMs(view_));
    if (!timer_.isActive()) {
      timer_.start();
    }
  }

  void applyValue(int value) {
    QScrollBar* bar = view_ ? view_->verticalScrollBar() : nullptr;
    if (!bar) {
      return;
    }
    const int clamped = qBound(bar->minimum(), value, bar->maximum());
    if (bar->value() == clamped) {
      return;
    }
    const QScopedValueRollback<bool> guard(applying_, true);
    bar->setValue(clamped);
    if (afterStep_) {
      afterStep_();
    }
  }

  void onTick() {
    QScrollBar* bar = view_ ? view_->verticalScrollBar() : nullptr;
    if (!bar || !view_->isVisible()) {
      stop();
      return;
    }
    const qreal elapsedMs = qBound<qreal>(1.0, static_cast<qreal>(clock_.restart()), 50.0);

    if (mode_ == Mode::Wheel) {
      target_ = qBound<qreal>(static_cast<qreal>(bar->minimum()), target_, static_cast<qreal>(bar->maximum()));
      const qreal diff = target_ - current_;
      if (std::abs(diff) < 0.45) {
        current_ = target_;
        applyValue(qRound(target_));
        stop();
        return;
      }
      // 58ms exponential time constant: instant launch, silky deceleration.
      constexpr qreal kTauMs = 58.0;
      const qreal alpha = 1.0 - std::exp(-elapsedMs / kTauMs);
      current_ += diff * alpha;
      applyValue(qRound(current_));
      return;
    }

    if (mode_ == Mode::Jump) {
      if (targetResolver_) {
        if (const std::optional<int> updated = targetResolver_()) {
          target_ = qBound<qreal>(static_cast<qreal>(bar->minimum()), static_cast<qreal>(*updated),
                                  static_cast<qreal>(bar->maximum()));
        }
      }
      jumpElapsedMs_ += elapsedMs;
      const qreal progress = durationMs_ > 0.0 ? qBound<qreal>(0.0, jumpElapsedMs_ / durationMs_, 1.0) : 1.0;
      // OutQuint easing: decisive start, velvet settle.
      const qreal inv = 1.0 - progress;
      const qreal eased = 1.0 - inv * inv * inv * inv * inv;
      current_ = start_ + (target_ - start_) * eased;
      applyValue(qRound(current_));
      if (progress >= 1.0) {
        current_ = target_;
        applyValue(qRound(target_));
        stop();
      }
      return;
    }

    stop();
  }

  QAbstractScrollArea* view_ = nullptr;
  QTimer timer_;
  QElapsedTimer clock_;
  std::function<void()> afterStep_;
  std::function<std::optional<int>()> targetResolver_;
  Mode mode_ = Mode::Idle;
  bool enabled_ = false;
  bool applying_ = false;
  qreal start_ = 0.0;
  qreal current_ = 0.0;
  qreal target_ = 0.0;
  qreal durationMs_ = 180.0;
  qreal jumpElapsedMs_ = 0.0;
};

} // namespace muffin
