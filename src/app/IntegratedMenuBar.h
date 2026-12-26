#pragma once

#include "editor/SmoothScrollController.h"

#include <QColor>
#include <QElapsedTimer>
#include <QEnterEvent>
#include <QEvent>
#include <QHBoxLayout>
#include <QIcon>
#include <QMenuBar>
#include <QPainter>
#include <QPainterPath>
#include <QTimer>
#include <QWidget>

#include <cmath>

namespace muffin {

// Crisp vector caption button (Minimize / Maximize / Restore / Close) with smooth
// OutCubic hover fades matching Windows 11 native titlebar ergonomics.
class WindowCaptionButton final : public QWidget {
public:
  enum class Kind { Minimize, Maximize, Close };

  explicit WindowCaptionButton(Kind kind, QWidget* parent = nullptr) : QWidget(parent), kind_(kind) {
    setFixedSize(46, 32);
    setCursor(Qt::ArrowCursor);
    setAttribute(Qt::WA_Hover, true);
    hoverTimer_.setTimerType(Qt::PreciseTimer);
    QObject::connect(&hoverTimer_, &QTimer::timeout, this, [this] { onTick(); });
  }

  void setMaximized(bool maximized) {
    if (maximized_ != maximized) {
      maximized_ = maximized;
      update();
    }
  }

  void setColors(const QColor& ink, const QColor& hoverBg) {
    ink_ = ink;
    hoverBg_ = hoverBg;
    update();
  }

  std::function<void()> onClicked;

protected:
  void enterEvent(QEnterEvent* event) override {
    QWidget::enterEvent(event);
    hovered_ = true;
    startAnim(1.0);
  }

  void leaveEvent(QEvent* event) override {
    QWidget::leaveEvent(event);
    hovered_ = false;
    pressed_ = false;
    startAnim(0.0);
  }

  void mousePressEvent(QMouseEvent* event) override {
    if (event->button() == Qt::LeftButton) {
      pressed_ = true;
      update();
      event->accept();
      return;
    }
    QWidget::mousePressEvent(event);
  }

  void mouseReleaseEvent(QMouseEvent* event) override {
    if (event->button() == Qt::LeftButton) {
      const bool fire = pressed_ && rect().contains(event->pos());
      pressed_ = false;
      update();
      if (fire && onClicked) {
        onClicked();
      }
      event->accept();
      return;
    }
    QWidget::mouseReleaseEvent(event);
  }

  void paintEvent(QPaintEvent*) override {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    if (hoverProgress_ > 0.005 || pressed_) {
      QColor bg;
      if (kind_ == Kind::Close) {
        bg = pressed_ ? QColor(196, 43, 28) : QColor(232, 17, 35);
        bg.setAlpha(qRound((pressed_ ? 255.0 : 235.0) * qMax(hoverProgress_, pressed_ ? 1.0 : 0.0)));
      } else {
        bg = hoverBg_.isValid() ? hoverBg_ : ink_;
        const qreal baseAlpha = pressed_ ? 42.0 : 24.0;
        bg.setAlpha(qRound(baseAlpha * qMax(hoverProgress_, pressed_ ? 1.0 : 0.0)));
      }
      p.fillRect(rect(), bg);
    }

    QColor glyph = ink_;
    if (kind_ == Kind::Close && hoverProgress_ > 0.35) {
      const qreal t = qBound<qreal>(0.0, (hoverProgress_ - 0.35) / 0.65, 1.0);
      glyph = QColor::fromRgbF(ink_.redF() + (1.0 - ink_.redF()) * t, ink_.greenF() + (1.0 - ink_.greenF()) * t,
                               ink_.blueF() + (1.0 - ink_.blueF()) * t, 1.0);
    }
    p.setPen(QPen(glyph, 1.05, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);

    const qreal cx = width() / 2.0;
    const qreal cy = height() / 2.0;
    switch (kind_) {
    case Kind::Minimize:
      p.drawLine(QPointF(cx - 5.0, cy + 0.5), QPointF(cx + 5.0, cy + 0.5));
      break;
    case Kind::Maximize:
      if (maximized_) {
        // Two overlapping rectangles for Restore state.
        p.drawRect(QRectF(cx - 4.5, cy - 2.5, 7.0, 7.0));
        QPainterPath back;
        back.moveTo(cx - 2.5, cy - 2.5);
        back.lineTo(cx - 2.5, cy - 4.5);
        back.lineTo(cx + 4.5, cy - 4.5);
        back.lineTo(cx + 4.5, cy + 2.5);
        back.lineTo(cx + 2.5, cy + 2.5);
        p.drawPath(back);
      } else {
        p.drawRect(QRectF(cx - 4.5, cy - 4.5, 9.0, 9.0));
      }
      break;
    case Kind::Close:
      p.drawLine(QPointF(cx - 4.5, cy - 4.5), QPointF(cx + 4.5, cy + 4.5));
      p.drawLine(QPointF(cx + 4.5, cy - 4.5), QPointF(cx - 4.5, cy + 4.5));
      break;
    }
  }

private:
  void startAnim(qreal target) {
    start_ = hoverProgress_;
    target_ = target;
    elapsed_ = 0.0;
    clock_.start();
    hoverTimer_.setInterval(screenAnimationIntervalMs(this));
    if (!hoverTimer_.isActive()) {
      hoverTimer_.start();
    }
  }

  void onTick() {
    elapsed_ += qBound<qreal>(1.0, static_cast<qreal>(clock_.restart()), 50.0);
    const qreal dur = target_ > start_ ? 95.0 : 120.0;
    const qreal t = qBound<qreal>(0.0, elapsed_ / dur, 1.0);
    const qreal inv = 1.0 - t;
    hoverProgress_ = start_ + (target_ - start_) * (1.0 - inv * inv * inv);
    if (t >= 1.0) {
      hoverProgress_ = target_;
      hoverTimer_.stop();
    }
    update();
  }

  Kind kind_;
  bool maximized_ = false;
  bool hovered_ = false;
  bool pressed_ = false;
  QColor ink_{40, 40, 40};
  QColor hoverBg_{40, 40, 40, 24};
  QTimer hoverTimer_;
  QElapsedTimer clock_;
  qreal hoverProgress_ = 0.0;
  qreal start_ = 0.0;
  qreal target_ = 0.0;
  qreal elapsed_ = 0.0;
};

// Sleek integrated menu bar + titlebar. Installed via QMainWindow::setMenuBar()
// so MainWindow::menuBar() keeps returning the real QMenuBar (preserving all
// existing menu lookups, Alt-key handling, and tests).
class IntegratedMenuBar final : public QMenuBar {
public:
  explicit IntegratedMenuBar(QWidget* parent = nullptr) : QMenuBar(parent) {
    setObjectName(QStringLiteral("IntegratedTitleBar"));
    setNativeMenuBar(false);
    setMinimumHeight(32);

    // Subtle Muffin logo mark in the leading corner.
    logoWidget_ = new QWidget(this);
    logoWidget_->setObjectName(QStringLiteral("TitleBarLogo"));
    logoWidget_->setFixedSize(34, 32);
    logoWidget_->installEventFilter(this);

    // Caption controls in the trailing corner (shown when integrated frameless frame is active).
    controlsHost_ = new QWidget(this);
    controlsHost_->setObjectName(QStringLiteral("WindowCaptionControls"));
    auto* controlsLayout = new QHBoxLayout(controlsHost_);
    controlsLayout->setContentsMargins(0, 0, 0, 0);
    controlsLayout->setSpacing(0);
    minBtn_ = new WindowCaptionButton(WindowCaptionButton::Kind::Minimize, controlsHost_);
    maxBtn_ = new WindowCaptionButton(WindowCaptionButton::Kind::Maximize, controlsHost_);
    closeBtn_ = new WindowCaptionButton(WindowCaptionButton::Kind::Close, controlsHost_);
    minBtn_->setObjectName(QStringLiteral("WindowMinimizeButton"));
    maxBtn_->setObjectName(QStringLiteral("WindowMaximizeButton"));
    closeBtn_->setObjectName(QStringLiteral("WindowCloseButton"));
    minBtn_->setAccessibleName(QStringLiteral("Minimize"));
    maxBtn_->setAccessibleName(QStringLiteral("Maximize"));
    closeBtn_->setAccessibleName(QStringLiteral("Close"));
    controlsLayout->addWidget(minBtn_);
    controlsLayout->addWidget(maxBtn_);
    controlsLayout->addWidget(closeBtn_);

    minBtn_->onClicked = [this] {
      if (QWidget* w = window()) {
        w->showMinimized();
      }
    };
    maxBtn_->onClicked = [this] {
      if (QWidget* w = window()) {
        if (w->isMaximized()) {
          w->showNormal();
        } else {
          w->showMaximized();
        }
      }
    };
    closeBtn_->onClicked = [this] {
      if (QWidget* w = window()) {
        w->close();
      }
    };

    logoWidget_->hide();
    controlsHost_->hide();
  }

  void setIntegratedChromeEnabled(bool enabled) {
    if (integratedEnabled_ == enabled) {
      return;
    }
    integratedEnabled_ = enabled;
    if (enabled) {
      setCornerWidget(logoWidget_, Qt::TopLeftCorner);
      setCornerWidget(controlsHost_, Qt::TopRightCorner);
      logoWidget_->show();
      controlsHost_->show();
    } else {
      setCornerWidget(nullptr, Qt::TopLeftCorner);
      setCornerWidget(nullptr, Qt::TopRightCorner);
      logoWidget_->hide();
      controlsHost_->hide();
    }
    updateGeometry();
    update();
  }

  bool isIntegratedChromeEnabled() const { return integratedEnabled_; }

  void setTitleText(const QString& title) {
    if (titleText_ != title) {
      titleText_ = title;
      update();
    }
  }

  QString titleText() const { return titleText_; }

  void setMaximizedState(bool maximized) {
    if (maxBtn_) {
      maxBtn_->setMaximized(maximized);
    }
  }

  void setLogoIcon(const QIcon& icon) {
    logoIcon_ = icon;
    if (logoWidget_) {
      logoWidget_->update();
    }
  }

  void setThemeColors(const QColor& bg, const QColor& text, const QColor& muted, const QColor& border) {
    bg_ = bg;
    text_ = text;
    muted_ = muted;
    border_ = border;
    if (minBtn_) {
      minBtn_->setColors(text, text);
    }
    if (maxBtn_) {
      maxBtn_->setColors(text, text);
    }
    if (closeBtn_) {
      closeBtn_->setColors(text, text);
    }
    update();
  }

  // Returns true if `localPos` (in menu bar logical coordinates) lies on draggable
  // empty titlebar space rather than a menu item or caption button.
  bool isCaptionDragPoint(const QPoint& localPos) const {
    if (!integratedEnabled_ || !rect().contains(localPos)) {
      return false;
    }
    if (actionAt(localPos) != nullptr) {
      return false;
    }
    if (logoWidget_ && logoWidget_->isVisible() && logoWidget_->geometry().contains(localPos)) {
      return false;
    }
    if (controlsHost_ && controlsHost_->isVisible() && controlsHost_->geometry().contains(localPos)) {
      return false;
    }
    return true;
  }

protected:
  bool eventFilter(QObject* watched, QEvent* event) override {
    if (watched == logoWidget_ && event->type() == QEvent::Paint) {
      QPainter p(logoWidget_);
      p.setRenderHint(QPainter::Antialiasing, true);
      p.setRenderHint(QPainter::SmoothPixmapTransform, true);
      const QRect target(9, (logoWidget_->height() - 16) / 2, 16, 16);
      if (!logoIcon_.isNull()) {
        logoIcon_.paint(&p, target, Qt::AlignCenter);
      } else {
        // Minimal crisp fallback geometric badge.
        p.setPen(Qt::NoPen);
        p.setBrush(text_.isValid() ? text_ : palette().color(QPalette::WindowText));
        p.drawRoundedRect(target, 4, 4);
      }
      return true;
    }
    return QMenuBar::eventFilter(watched, event);
  }

  void paintEvent(QPaintEvent* event) override {
    QMenuBar::paintEvent(event);
    if (!integratedEnabled_ || titleText_.isEmpty()) {
      return;
    }

    // Compute the open strip between the last menu action and the caption controls.
    int leftEdge = logoWidget_ && logoWidget_->isVisible() ? logoWidget_->geometry().right() + 12 : 12;
    for (QAction* act : actions()) {
      if (act && act->isVisible()) {
        const QRect r = actionGeometry(act);
        if (!r.isEmpty()) {
          leftEdge = qMax(leftEdge, r.right() + 16);
        }
      }
    }
    const int rightEdge =
        controlsHost_ && controlsHost_->isVisible() ? controlsHost_->geometry().left() - 14 : width() - 14;
    const int avail = rightEdge - leftEdge;
    if (avail < 64) {
      return;
    }

    QPainter p(this);
    p.setRenderHint(QPainter::TextAntialiasing, true);
    QFont titleFont = font();
    if (titleFont.pixelSize() > 11) {
      titleFont.setPixelSize(titleFont.pixelSize() - 1);
    }
    p.setFont(titleFont);
    QColor ink = muted_.isValid() ? muted_ : palette().color(QPalette::PlaceholderText);
    p.setPen(ink);
    const QString elided = QFontMetrics(titleFont).elidedText(titleText_, Qt::ElideMiddle, avail);
    p.drawText(QRect(leftEdge, 0, avail, height()), Qt::AlignRight | Qt::AlignVCenter, elided);
  }

private:
  bool integratedEnabled_ = false;
  QString titleText_;
  QIcon logoIcon_;
  QWidget* logoWidget_ = nullptr;
  QWidget* controlsHost_ = nullptr;
  WindowCaptionButton* minBtn_ = nullptr;
  WindowCaptionButton* maxBtn_ = nullptr;
  WindowCaptionButton* closeBtn_ = nullptr;
  QColor bg_;
  QColor text_;
  QColor muted_;
  QColor border_;
};

} // namespace muffin
