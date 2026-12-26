#pragma once

#include "editor/SmoothScrollController.h"

#include <QElapsedTimer>
#include <QEnterEvent>
#include <QEvent>
#include <QFile>
#include <QPainter>
#include <QStyleOptionToolButton>
#include <QStylePainter>
#include <QSvgRenderer>
#include <QTimer>
#include <QToolButton>

namespace muffin {

// Native tool-button labels can shift their icon by a pixel when checked or
// pressed. Paint the panel with the active style, center the artwork in a
// stable rectangle for every state, font and display scale, and animate a
// subtle OutCubic hover background fade (~110ms) instead of a sharp on/off snap.
class ChromeIconButton : public QToolButton {
public:
  explicit ChromeIconButton(QWidget* parent = nullptr, int extent = 24) : QToolButton(parent), extent_(extent) {
    setFixedSize(extent, extent);
    hoverTimer_.setTimerType(Qt::PreciseTimer);
    QObject::connect(&hoverTimer_, &QTimer::timeout, this, [this] { onHoverTick(); });
  }

  // QSS min-width/min-height can replace QWidget's fixed minimum during polish.
  // Keep the layout's preferred target square even after a theme/style change.
  QSize sizeHint() const override { return QSize(extent_, extent_); }
  QSize minimumSizeHint() const override { return sizeHint(); }

  void setSvgIcon(const QString& path) {
    QFile file(path);
    svg_ = file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    setIcon(QIcon(path));
    update();
  }

protected:
  void enterEvent(QEnterEvent* event) override {
    QToolButton::enterEvent(event);
    if (isEnabled()) {
      startHoverTransition(1.0);
    }
  }

  void leaveEvent(QEvent* event) override {
    QToolButton::leaveEvent(event);
    startHoverTransition(0.0);
  }

  void changeEvent(QEvent* event) override {
    QToolButton::changeEvent(event);
    if (event->type() == QEvent::EnabledChange && !isEnabled()) {
      hoverTimer_.stop();
      hoverProgress_ = 0.0;
      hoverTarget_ = 0.0;
      update();
    }
  }

  void paintEvent(QPaintEvent*) override {
    QStyleOptionToolButton option;
    initStyleOption(&option);
    const QIcon icon = option.icon;
    option.icon = QIcon();
    option.text.clear();
    // Suppress instant binary QSS :hover fill so our smooth hover fade drives the pill.
    option.state &= ~QStyle::State_MouseOver;

    QStylePainter painter(this);
    painter.drawComplexControl(QStyle::CC_ToolButton, option);

    if (hoverProgress_ > 0.005 && isEnabled() && !isDown()) {
      painter.save();
      painter.setRenderHint(QPainter::Antialiasing, true);
      QColor tint = option.palette.color(QPalette::ButtonText);
      if (!tint.isValid()) {
        tint = palette().color(QPalette::WindowText);
      }
      tint.setAlpha(qRound(20.0 * hoverProgress_));
      painter.setPen(Qt::NoPen);
      painter.setBrush(tint);
      const QString name = objectName();
      const qreal radius = (name == QLatin1String("statusSidebarToggle")) ? (width() / 2.0)
                           : (name == QLatin1String("CloseTabButton") || name == QLatin1String("PinTabButton")) ? 10.0
                                                                                                                : 5.0;
      painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);
      painter.restore();
    }

    const QSize size = iconSize().boundedTo(this->size());
    const QRectF target((width() - size.width()) / 2.0, (height() - size.height()) / 2.0, size.width(), size.height());
    if (!svg_.isEmpty()) {
      QByteArray svg = svg_;
      svg.replace("#000000", palette().color(QPalette::ButtonText).name(QColor::HexRgb).toUtf8());
      QSvgRenderer renderer(svg);
      painter.setRenderHint(QPainter::Antialiasing);
      renderer.render(&painter, target);
    } else {
      const QIcon::Mode mode = !isEnabled() ? QIcon::Disabled : underMouse() ? QIcon::Active : QIcon::Normal;
      icon.paint(&painter, target.toRect(), Qt::AlignCenter, mode, isChecked() ? QIcon::On : QIcon::Off);
    }
  }

private:
  void startHoverTransition(qreal target) {
    if (qFuzzyCompare(hoverTarget_, target)) {
      return;
    }
    hoverStart_ = hoverProgress_;
    hoverTarget_ = target;
    hoverElapsed_ = 0.0;
    hoverDurationMs_ = target > hoverStart_ ? 105.0 : 130.0;
    hoverClock_.start();
    hoverTimer_.setInterval(screenAnimationIntervalMs(this));
    if (!hoverTimer_.isActive()) {
      hoverTimer_.start();
    }
  }

  void onHoverTick() {
    hoverElapsed_ += qBound<qreal>(1.0, static_cast<qreal>(hoverClock_.restart()), 50.0);
    const qreal t = hoverDurationMs_ > 0.0 ? qBound<qreal>(0.0, hoverElapsed_ / hoverDurationMs_, 1.0) : 1.0;
    const qreal inv = 1.0 - t;
    const qreal eased = 1.0 - inv * inv * inv;
    hoverProgress_ = hoverStart_ + (hoverTarget_ - hoverStart_) * eased;
    if (t >= 1.0) {
      hoverProgress_ = hoverTarget_;
      hoverTimer_.stop();
    }
    update();
  }

  QByteArray svg_;
  int extent_;
  QTimer hoverTimer_;
  QElapsedTimer hoverClock_;
  qreal hoverProgress_ = 0.0;
  qreal hoverStart_ = 0.0;
  qreal hoverTarget_ = 0.0;
  qreal hoverElapsed_ = 0.0;
  qreal hoverDurationMs_ = 110.0;
};

} // namespace muffin
