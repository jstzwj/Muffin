#include "editor/FocusAnimator.h"
#include "editor/SmoothScrollController.h"

#include <QElapsedTimer>
#include <QTimer>
#include <QWidget>

namespace muffin {

FocusAnimator::FocusAnimator(QObject* parent) : QObject(parent) {
  clock_.start();
  timer_ = new QTimer(this);
  timer_->setTimerType(Qt::PreciseTimer);
  timer_->setInterval(screenAnimationIntervalMs(qobject_cast<const QWidget*>(parent)));
  connect(timer_, &QTimer::timeout, this, &FocusAnimator::onTick);
}

bool FocusAnimator::isAnimating() const {
  return timer_ != nullptr && timer_->isActive();
}

void FocusAnimator::setFocused(NodeId blockId, qreal durationMs) {
  if (blockId.isValid()) {
    // Already fully focused on this block (or fading it in) — nothing to do.
    if (blockId == blockId_ && target_ == 1.0) {
      return;
    }
    if (blockId != blockId_) {
      // Erase the previously-animated block's focus effect when focus moves elsewhere.
      if (repaintBlock && blockId_.isValid()) {
        repaintBlock(blockId_);
      }
      blockId_ = blockId;
      phase_ = 0.0; // fade in from cold on the new block
    }
    target_ = 1.0;
  } else {
    // End focus: fade the currently focused block back down to 0.
    if (!blockId_.isValid() || target_ == 0.0) {
      return;
    }
    target_ = 0.0;
  }

  durationMs_ = durationMs;
  startPhase_ = phase_;
  progress_ = 0.0;

  if (durationMs_ <= 0.0 || qFuzzyCompare(startPhase_, target_)) {
    phase_ = target_; // snap
    progress_ = 1.0;
    timer_->stop();
    const NodeId finished = blockId_;
    if (target_ == 0.0) {
      blockId_ = NodeId();
    }
    if (repaintBlock && finished.isValid()) {
      repaintBlock(finished);
    }
    return;
  }
  lastTickMs_ = clock_.elapsed();
  timer_->setInterval(screenAnimationIntervalMs(qobject_cast<const QWidget*>(parent())));
  if (!timer_->isActive()) {
    timer_->start();
  }
  if (repaintBlock && blockId_.isValid()) {
    repaintBlock(blockId_);
  }
}

void FocusAnimator::onTick() {
  if (!blockId_.isValid()) {
    timer_->stop();
    return;
  }
  const qint64 now = clock_.elapsed();
  const qreal dt = qMax<qreal>(0.0, static_cast<qreal>(now - lastTickMs_));
  lastTickMs_ = now;
  const qreal step = durationMs_ > 0.0 ? dt / durationMs_ : 1.0;
  progress_ = qMin(qreal(1.0), progress_ + step);
  // OutCubic easing: immediate visual response with a soft settle.
  const qreal inv = 1.0 - progress_;
  const qreal eased = 1.0 - inv * inv * inv;
  phase_ = startPhase_ + (target_ - startPhase_) * eased;
  if (progress_ >= 1.0) {
    phase_ = target_;
  }
  const NodeId repainted = blockId_;
  if (progress_ >= 1.0) {
    if (target_ == 0.0) {
      blockId_ = NodeId();
    }
    timer_->stop();
  }
  if (repaintBlock && repainted.isValid()) {
    repaintBlock(repainted);
  }
}

} // namespace muffin
