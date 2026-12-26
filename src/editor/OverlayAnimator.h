#pragma once

#include <QEasingCurve>
#include <QPoint>
#include <QPropertyAnimation>
#include <QSettings>
#include <QWidget>

namespace muffin {

// Lightweight unified entrance micro-animation helpers for floating overlays.
// Respects the user's appearance/reducedMotion setting automatically.
inline bool overlayMotionEnabled() {
  return !QSettings().value(QStringLiteral("appearance/reducedMotion"), false).toBool();
}

// Stops and clears any in-flight overlay slide animation before direct repositioning.
inline void stopOverlaySlide(QWidget* widget) {
  if (!widget) {
    return;
  }
  constexpr auto kProp = "muffinOverlaySlideAnim";
  if (auto* existing = widget->property(kProp).value<QPropertyAnimation*>()) {
    existing->stop();
    existing->deleteLater();
    widget->setProperty(kProp, QVariant());
  }
}

// Slides an overlay widget smoothly from (target + offset) into `target` using OutCubic.
// Safe on widgets that already carry a QGraphicsDropShadowEffect (does not replace effects).
inline void animateOverlaySlideIn(QWidget* widget, const QPoint& target, const QPoint& offset = QPoint(0, 5),
                                  int durationMs = 120) {
  if (!widget) {
    return;
  }
  constexpr auto kProp = "muffinOverlaySlideAnim";
  stopOverlaySlide(widget);
  if (!overlayMotionEnabled() || offset.isNull()) {
    widget->move(target);
    return;
  }
  const QPoint start = target + offset;
  widget->move(start);
  auto* anim = new QPropertyAnimation(widget, "pos", widget);
  anim->setDuration(durationMs);
  anim->setEasingCurve(QEasingCurve::OutCubic);
  anim->setStartValue(start);
  anim->setEndValue(target);
  widget->setProperty(kProp, QVariant::fromValue(anim));
  QObject::connect(anim, &QPropertyAnimation::finished, widget, [widget, anim] {
    if (widget->property(kProp).value<QPropertyAnimation*>() == anim) {
      widget->setProperty(kProp, QVariant());
    }
    anim->deleteLater();
  });
  anim->start();
}

// Fades and glides a top-level popup window (e.g. StatsPopup, TableResizePopup).
inline void animatePopupWindowIn(QWidget* popup, const QPoint& target, int dy = 6, int durationMs = 125) {
  if (!popup) {
    return;
  }
  if (!overlayMotionEnabled()) {
    popup->setWindowOpacity(1.0);
    popup->move(target);
    return;
  }
  popup->setWindowOpacity(0.0);
  popup->move(target.x(), target.y() + dy);

  auto* fade = new QPropertyAnimation(popup, "windowOpacity", popup);
  fade->setDuration(durationMs);
  fade->setEasingCurve(QEasingCurve::OutCubic);
  fade->setStartValue(0.0);
  fade->setEndValue(1.0);
  fade->start(QAbstractAnimation::DeleteWhenStopped);

  auto* slide = new QPropertyAnimation(popup, "pos", popup);
  slide->setDuration(durationMs);
  slide->setEasingCurve(QEasingCurve::OutCubic);
  slide->setStartValue(QPoint(target.x(), target.y() + dy));
  slide->setEndValue(target);
  slide->start(QAbstractAnimation::DeleteWhenStopped);
}

} // namespace muffin
