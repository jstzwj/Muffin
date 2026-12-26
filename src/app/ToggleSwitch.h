#pragma once

#include "editor/SmoothScrollController.h"

#include <QCheckBox>
#include <QEasingCurve>
#include <QElapsedTimer>
#include <QPainter>
#include <QStyleOptionButton>
#include <QTimer>

#include <cmath>

namespace muffin {

// Smooth animated pill toggle switch that subclasses QCheckBox so every
// existing findChild<QCheckBox*>(), accessibility role, signal (toggled/clicked),
// keyboard Space toggle, and QSettings helper continues to work seamlessly.
class ToggleSwitch final : public QCheckBox {
public:
  explicit ToggleSwitch(QWidget* parent = nullptr) : QCheckBox(parent) {
    setCursor(Qt::PointingHandCursor);
    setMinimumHeight(24);
    timer_.setTimerType(Qt::PreciseTimer);
    QObject::connect(&timer_, &QTimer::timeout, this, [this] { onTick(); });
    QObject::connect(this, &QCheckBox::toggled, this, [this](bool checked) { animateTo(checked ? 1.0 : 0.0); });
  }

  void setAccentColor(const QColor& accent) {
    if (accent_ != accent) {
      accent_ = accent;
      update();
    }
  }

  QSize sizeHint() const override {
    const QFontMetrics fm(font());
    const int textW = text().isEmpty() ? 0 : (kTrackGap + fm.horizontalAdvance(text()));
    return QSize(kTrackWidth + textW + 4, qMax(kTrackHeight + 6, fm.height() + 8));
  }

  QSize minimumSizeHint() const override { return sizeHint(); }

protected:
  void nextCheckState() override { QCheckBox::nextCheckState(); }

  bool hitButton(const QPoint& pos) const override { return rect().contains(pos); }

  void showEvent(QShowEvent* event) override {
    QCheckBox::showEvent(event);
    // Sync immediately on first show so restored preferences never play a spurious toggle.
    if (!initialized_) {
      initialized_ = true;
      timer_.stop();
      progress_ = isChecked() ? 1.0 : 0.0;
      target_ = progress_;
    }
  }

  void paintEvent(QPaintEvent*) override {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);

    const bool enabled = isEnabled();
    const QColor onTrack = accent_.isValid() ? accent_ : palette().color(QPalette::Link);
    const QColor textInk = palette().color(enabled ? QPalette::WindowText : QPalette::PlaceholderText);
    const bool isDark = palette().color(QPalette::Window).lightnessF() < 0.5;
    QColor offTrack = isDark ? QColor(255, 255, 255, 48) : QColor(15, 23, 42, 46);
    if (!enabled) {
      offTrack.setAlpha(isDark ? 24 : 26);
    }

    QColor track = lerpColor(offTrack, onTrack, progress_);
    if (!enabled && isChecked()) {
      track.setAlphaF(0.45f);
    }

    const qreal trackY = (height() - kTrackHeight) / 2.0;
    const QRectF trackRect(1.0, trackY, kTrackWidth, kTrackHeight);
    p.setPen(Qt::NoPen);
    p.setBrush(track);
    p.drawRoundedRect(trackRect, kTrackHeight / 2.0, kTrackHeight / 2.0);

    // Subtle focus ring when focused via keyboard Tab.
    if (hasFocus()) {
      QColor ring = onTrack;
      ring.setAlpha(140);
      p.setPen(QPen(ring, 1.5));
      p.setBrush(Qt::NoBrush);
      p.drawRoundedRect(trackRect.adjusted(-2.0, -2.0, 2.0, 2.0), (kTrackHeight + 4.0) / 2.0,
                        (kTrackHeight + 4.0) / 2.0);
    }

    // Sliding white circular knob with subtle drop shadow.
    const qreal pad = 2.5;
    const qreal knobSize = kTrackHeight - pad * 2.0;
    const qreal knobMinX = trackRect.left() + pad;
    const qreal knobMaxX = trackRect.right() - pad - knobSize;
    const qreal knobX = knobMinX + (knobMaxX - knobMinX) * progress_;
    const QRectF knobRect(knobX, trackY + pad, knobSize, knobSize);

    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0, 0, 0, isDark ? 90 : 34));
    p.drawEllipse(knobRect.translated(0.0, 1.0));
    p.setBrush(enabled ? QColor(Qt::white) : QColor(245, 245, 245, 210));
    p.drawEllipse(knobRect);

    if (!text().isEmpty()) {
      p.setPen(textInk);
      p.setFont(font());
      const QRect textRect(kTrackWidth + kTrackGap, 0, qMax(0, width() - kTrackWidth - kTrackGap), height());
      p.drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft, text());
    }
  }

private:
  static QColor lerpColor(const QColor& a, const QColor& b, qreal t) {
    const qreal inv = 1.0 - t;
    return QColor::fromRgbF(a.redF() * inv + b.redF() * t, a.greenF() * inv + b.greenF() * t,
                            a.blueF() * inv + b.blueF() * t, a.alphaF() * inv + b.alphaF() * t);
  }

  void animateTo(qreal target) {
    target_ = target;
    if (!initialized_ || !isVisible()) {
      timer_.stop();
      progress_ = target;
      update();
      return;
    }
    start_ = progress_;
    elapsed_ = 0.0;
    clock_.start();
    timer_.setInterval(screenAnimationIntervalMs(this));
    if (!timer_.isActive()) {
      timer_.start();
    }
  }

  void onTick() {
    elapsed_ += qBound<qreal>(1.0, static_cast<qreal>(clock_.restart()), 50.0);
    constexpr qreal kDurationMs = 135.0;
    const qreal t = qBound<qreal>(0.0, elapsed_ / kDurationMs, 1.0);
    const qreal inv = 1.0 - t;
    const qreal eased = 1.0 - inv * inv * inv;
    progress_ = start_ + (target_ - start_) * eased;
    if (t >= 1.0) {
      progress_ = target_;
      timer_.stop();
    }
    update();
  }

  static constexpr int kTrackWidth = 36;
  static constexpr int kTrackHeight = 20;
  static constexpr int kTrackGap = 10;

  QColor accent_;
  QTimer timer_;
  QElapsedTimer clock_;
  qreal progress_ = 0.0;
  qreal start_ = 0.0;
  qreal target_ = 0.0;
  qreal elapsed_ = 0.0;
  bool initialized_ = false;
};

} // namespace muffin
