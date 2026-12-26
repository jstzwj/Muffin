#include "editor/TableToolbar.h"
#include "editor/OverlayAnimator.h"

#include "editor/CursorPosition.h"
#include "render/BlockLayout.h"
#include "render/DocumentLayout.h"
#include "theme/RenderTheme.h"

#include <QBoxLayout>
#include <QCoreApplication>
#include <QFrame>
#include <QGraphicsDropShadowEffect>
#include <QHBoxLayout>
#include <QIcon>
#include <QPainter>
#include <QPixmap>
#include <QGuiApplication>
#include <QToolButton>

#include <functional>

namespace muffin {
namespace {

enum class IconKind {
  Resize,
  AlignLeft,
  AlignCenter,
  AlignRight,
  More,
  Delete,
};

QColor blendColor(const QColor& from, const QColor& to, qreal amount) {
  if (!from.isValid())
    return to;
  if (!to.isValid())
    return from;
  const qreal t = qBound<qreal>(0.0, amount, 1.0);
  const qreal inv = 1.0 - t;
  return QColor::fromRgbF(from.redF() * inv + to.redF() * t, from.greenF() * inv + to.greenF() * t,
                          from.blueF() * inv + to.blueF() * t, from.alphaF() * inv + to.alphaF() * t);
}

QIcon toolbarIcon(IconKind kind, const QColor& ink, const QColor& mutedInk) {
  constexpr int iconSize = 16;
  // DPR-aware backing store: a bare QPixmap(16,16) rasterizes at 1× and is upscaled (blurry) on
  // HiDPI. Render at physical pixels (iconSize*dpr) and tag the devicePixelRatio so Qt composites
  // it at the right logical size — the painter coordinates below stay in logical space.
  const qreal dpr = qApp ? qApp->devicePixelRatio() : qreal(1.0);
  QPixmap pixmap(static_cast<int>(iconSize * dpr), static_cast<int>(iconSize * dpr));
  pixmap.setDevicePixelRatio(dpr);
  pixmap.fill(Qt::transparent);

  QPainter painter(&pixmap);
  painter.setRenderHint(QPainter::Antialiasing, true);
  painter.setPen(QPen(ink, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));

  auto drawAlignmentLines = [&](const QVector<QLineF>& lines) {
    for (const QLineF& line : lines) {
      painter.drawLine(line);
    }
  };

  switch (kind) {
  case IconKind::Resize:
    painter.drawRoundedRect(QRectF(2.5, 2.5, 11.0, 11.0), 1.2, 1.2);
    painter.setPen(QPen(mutedInk, 1.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.drawLine(QLineF(6.0, 2.7, 6.0, 13.3));
    painter.drawLine(QLineF(10.0, 2.7, 10.0, 13.3));
    painter.drawLine(QLineF(2.7, 6.0, 13.3, 6.0));
    painter.drawLine(QLineF(2.7, 10.0, 13.3, 10.0));
    painter.setPen(QPen(ink, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.drawLine(QLineF(5.2, 5.2, 3.8, 3.8));
    painter.drawLine(QLineF(3.8, 3.8, 3.8, 5.1));
    painter.drawLine(QLineF(3.8, 3.8, 5.1, 3.8));
    painter.drawLine(QLineF(10.8, 10.8, 12.2, 12.2));
    painter.drawLine(QLineF(12.2, 12.2, 12.2, 10.9));
    painter.drawLine(QLineF(12.2, 12.2, 10.9, 12.2));
    break;
  case IconKind::AlignLeft:
    drawAlignmentLines({QLineF(2.5, 3.0, 13.5, 3.0), QLineF(2.5, 6.0, 10.0, 6.0), QLineF(2.5, 9.0, 13.5, 9.0),
                        QLineF(2.5, 12.0, 9.5, 12.0)});
    break;
  case IconKind::AlignCenter:
    drawAlignmentLines({QLineF(2.5, 3.0, 13.5, 3.0), QLineF(4.5, 6.0, 11.5, 6.0), QLineF(2.5, 9.0, 13.5, 9.0),
                        QLineF(5.0, 12.0, 11.0, 12.0)});
    break;
  case IconKind::AlignRight:
    drawAlignmentLines({QLineF(2.5, 3.0, 13.5, 3.0), QLineF(6.0, 6.0, 13.5, 6.0), QLineF(2.5, 9.0, 13.5, 9.0),
                        QLineF(6.5, 12.0, 13.5, 12.0)});
    break;
  case IconKind::More:
    painter.setPen(Qt::NoPen);
    painter.setBrush(ink);
    painter.drawEllipse(QPointF(8.0, 3.5), 1.35, 1.35);
    painter.drawEllipse(QPointF(8.0, 8.0), 1.35, 1.35);
    painter.drawEllipse(QPointF(8.0, 12.5), 1.35, 1.35);
    break;
  case IconKind::Delete:
    painter.drawLine(QLineF(3.0, 4.5, 13.0, 4.5));
    painter.drawLine(QLineF(6.2, 4.5, 6.2, 3.1));
    painter.drawLine(QLineF(6.2, 3.1, 9.8, 3.1));
    painter.drawLine(QLineF(9.8, 3.1, 9.8, 4.5));
    painter.drawLine(QLineF(4.3, 4.5, 4.9, 12.9));
    painter.drawLine(QLineF(11.7, 4.5, 11.1, 12.9));
    painter.drawLine(QLineF(4.9, 12.9, 6.2, 14.0));
    painter.drawLine(QLineF(11.1, 12.9, 9.8, 14.0));
    painter.drawLine(QLineF(6.2, 14.0, 9.8, 14.0));
    painter.drawLine(QLineF(6.8, 7.2, 6.8, 11.4));
    painter.drawLine(QLineF(9.2, 7.2, 9.2, 11.4));
    break;
  }
  painter.end();

  QIcon icon;
  icon.addPixmap(pixmap, QIcon::Normal, QIcon::Off);
  icon.addPixmap(pixmap, QIcon::Active, QIcon::Off);
  icon.addPixmap(pixmap, QIcon::Selected, QIcon::Off);
  icon.addPixmap(pixmap, QIcon::Disabled, QIcon::Off);
  return icon;
}

class TableResizePopup final : public QFrame {
public:
  explicit TableResizePopup(QWidget* parent = nullptr) : QFrame(parent, Qt::Popup) {
    setMouseTracking(true);
    setFrameShape(QFrame::NoFrame);
    setFixedSize(gridColumns_ * cellSize_ + 24, gridRows_ * cellSize_ + 56);
  }

  void setCurrentSize(int rows, int columns) {
    currentRows_ = qMax(1, rows);
    currentColumns_ = qMax(1, columns);
    hoverRows_ = currentRows_;
    hoverColumns_ = currentColumns_;
    gridRows_ = qBound(10, currentRows_ + 3, 20);
    gridColumns_ = qBound(10, currentColumns_ + 3, 20);
    setFixedSize(gridColumns_ * cellSize_ + 24, gridRows_ * cellSize_ + 56);
    update();
  }

  void setResizeCallback(std::function<void(int, int)> callback) { callback_ = std::move(callback); }

  void setThemeColors(const QColor& bg, const QColor& border, const QColor& ink, const QColor& accent, bool isDark) {
    bg_ = bg;
    border_ = border;
    ink_ = ink;
    accent_ = accent;
    isDark_ = isDark;
    update();
  }

protected:
  void paintEvent(QPaintEvent*) override {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.fillRect(rect(), bg_);
    painter.setPen(QPen(border_, 1));
    painter.setBrush(Qt::NoBrush);
    painter.drawRoundedRect(QRectF(0.5, 0.5, width() - 1.0, height() - 1.0), 6.0, 6.0);

    QColor selectedFill = accent_;
    selectedFill.setAlpha(isDark_ ? 96 : 64);
    const QColor cellFill = blendColor(bg_, ink_, isDark_ ? 0.06 : 0.03);
    const QColor cellBorder = blendColor(bg_, ink_, isDark_ ? 0.18 : 0.14);
    const QColor currentBorder = blendColor(bg_, ink_, isDark_ ? 0.50 : 0.42);
    const int left = 12;
    const int top = 12;
    for (int row = 0; row < gridRows_; ++row) {
      for (int column = 0; column < gridColumns_; ++column) {
        const QRectF cell(left + column * cellSize_ + 0.5, top + row * cellSize_ + 0.5, cellSize_ - 3.0,
                          cellSize_ - 3.0);
        const bool selected = row < hoverRows_ && column < hoverColumns_;
        const bool current = row < currentRows_ && column < currentColumns_;
        painter.setPen(selected ? QPen(accent_, 1.0) : current ? QPen(currentBorder, 1.0) : QPen(cellBorder, 1.0));
        painter.setBrush(selected ? selectedFill : cellFill);
        painter.drawRoundedRect(cell, 2.0, 2.0);
      }
    }

    painter.setPen(ink_);
    painter.drawText(QRect(0, height() - 34, width(), 24), Qt::AlignCenter,
                     QStringLiteral("%1 x %2").arg(hoverColumns_).arg(hoverRows_));
  }

  void mouseMoveEvent(QMouseEvent* event) override { updateHover(event->position().toPoint()); }

  void mousePressEvent(QMouseEvent* event) override {
    if (event->button() != Qt::LeftButton) {
      QFrame::mousePressEvent(event);
      return;
    }
    if (updateHover(event->position().toPoint()) && callback_) {
      callback_(hoverRows_, hoverColumns_);
      hide();
      event->accept();
      return;
    }
    QFrame::mousePressEvent(event);
  }

  void leaveEvent(QEvent*) override {
    hoverRows_ = currentRows_;
    hoverColumns_ = currentColumns_;
    update();
  }

private:
  bool updateHover(QPoint pos) {
    const int left = 12;
    const int top = 12;
    const int column = (pos.x() - left) / cellSize_;
    const int row = (pos.y() - top) / cellSize_;
    if (pos.x() < left || pos.y() < top || column < 0 || row < 0 || column >= gridColumns_ || row >= gridRows_) {
      return false;
    }
    hoverRows_ = row + 1;
    hoverColumns_ = column + 1;
    update();
    return true;
  }

  int currentRows_ = 1;
  int currentColumns_ = 1;
  int hoverRows_ = 1;
  int hoverColumns_ = 1;
  int gridRows_ = 10;
  int gridColumns_ = 10;
  const int cellSize_ = 15;
  QColor bg_{255, 255, 255};
  QColor border_{215, 220, 226};
  QColor ink_{68, 68, 68};
  QColor accent_{79, 143, 247};
  bool isDark_ = false;
  std::function<void(int, int)> callback_;
};

} // namespace

TableToolbar::TableToolbar(QWidget* viewport, QObject* parent) : QObject(parent), viewport_(viewport) {
}

void TableToolbar::update(const HitTestResult& hit, const DocumentLayout* layout, qreal scrollY,
                          const QRect& viewportRect) {
  if (updating_) {
    return;
  }
  const BlockLayout* table = activeTableLayout(hit, layout);
  if (!table) {
    forceHide();
    return;
  }
  const auto [rows, cols] = activeTableSize(table);
  cachedRows_ = rows;
  cachedColumns_ = cols;
  show(*table, scrollY, viewportRect);
}

void TableToolbar::setTheme(const RenderTheme& theme) {
  const QColor pageBg = theme.pageBackgroundColor().isValid() ? theme.pageBackgroundColor() : theme.backgroundColor();
  const QColor bg = pageBg.isValid() ? pageBg : QColor(Qt::white);
  const QColor text = theme.textColor().isValid() ? theme.textColor() : QColor(17, 24, 39);
  const bool isDark = bg.lightness() < 128;

  QColor elevated = isDark ? blendColor(bg, QColor(Qt::white), 0.08) : blendColor(bg, text, 0.02);
  elevated.setAlpha(255);
  QColor surface = elevated;
  surface.setAlpha(isDark ? 244 : 248);

  QColor border = theme.tableBorderColor().isValid() ? theme.tableBorderColor() : blendColor(elevated, text, 0.18);
  border.setAlpha(255);
  if (isDark)
    border = blendColor(elevated, text, 0.22);

  const QColor accent = theme.linkColor().isValid() ? theme.linkColor() : QColor(59, 130, 246);
  QColor mutedInk = text;
  mutedInk.setAlpha(155);

  QColor hover = accent;
  hover.setAlpha(isDark ? 56 : 36);
  QColor pressed = accent;
  pressed.setAlpha(isDark ? 88 : 60);
  QColor deleteHover(239, 68, 68, isDark ? 68 : 34);

  palette_.surface = surface;
  palette_.popupBg = elevated;
  palette_.border = border;
  palette_.ink = text;
  palette_.mutedInk = mutedInk;
  palette_.accent = accent;
  palette_.hover = hover;
  palette_.pressed = pressed;
  palette_.deleteHover = deleteHover;
  palette_.shadow = isDark ? QColor(0, 0, 0, 110) : QColor(15, 23, 42, 32);
  palette_.isDark = isDark;
  applyTheme();
}

void TableToolbar::applyTheme() {
  if (toolbar_) {
    resizeButton_->setIcon(toolbarIcon(IconKind::Resize, palette_.ink, palette_.mutedInk));
    alignLeftButton_->setIcon(toolbarIcon(IconKind::AlignLeft, palette_.ink, palette_.mutedInk));
    alignCenterButton_->setIcon(toolbarIcon(IconKind::AlignCenter, palette_.ink, palette_.mutedInk));
    alignRightButton_->setIcon(toolbarIcon(IconKind::AlignRight, palette_.ink, palette_.mutedInk));
    moreButton_->setIcon(toolbarIcon(IconKind::More, palette_.ink, palette_.mutedInk));
    deleteButton_->setIcon(toolbarIcon(IconKind::Delete, palette_.ink, palette_.mutedInk));

    toolbar_->setStyleSheet(QStringLiteral("QWidget#tableFloatingToolbar {"
                                           "  background:%1;"
                                           "  border:1px solid %2;"
                                           "  border-radius:6px;"
                                           "}"
                                           "QToolButton {"
                                           "  background:transparent;"
                                           "  border:0;"
                                           "  border-radius:4px;"
                                           "  color:%3;"
                                           "  font-size:13px;"
                                           "}"
                                           "QToolButton:hover {"
                                           "  background:%4;"
                                           "}"
                                           "QToolButton:pressed {"
                                           "  background:%5;"
                                           "}"
                                           "QToolButton#DeleteTableButton:hover {"
                                           "  background:%6;"
                                           "}")
                                .arg(palette_.surface.name(QColor::HexArgb), palette_.border.name(QColor::HexRgb),
                                     palette_.ink.name(QColor::HexRgb), palette_.hover.name(QColor::HexArgb),
                                     palette_.pressed.name(QColor::HexArgb),
                                     palette_.deleteHover.name(QColor::HexArgb)));
    if (auto* shadow = qobject_cast<QGraphicsDropShadowEffect*>(toolbar_->graphicsEffect())) {
      shadow->setColor(palette_.shadow);
    }
  }
  if (auto* popup = static_cast<TableResizePopup*>(resizePopup_)) {
    popup->setThemeColors(palette_.popupBg, palette_.border, palette_.ink, palette_.accent, palette_.isDark);
  }
}

void TableToolbar::forceHide() {
  if (toolbar_) {
    toolbar_->hide();
  }
  if (resizePopup_) {
    resizePopup_->hide();
  }
}

void TableToolbar::ensureToolbar() {
  if (toolbar_) {
    return;
  }

  toolbar_ = new QWidget(viewport_);
  toolbar_->setObjectName(QStringLiteral("tableFloatingToolbar"));
  toolbar_->setFocusPolicy(Qt::NoFocus);
  toolbar_->hide();
  auto* layout = new QHBoxLayout(toolbar_);
  toolbarLayout_ = layout; // a QHBoxLayout is a QBoxLayout; stored so show() can flip its direction
  layout->setContentsMargins(4, 3, 4, 3);
  layout->setSpacing(1);

  auto makeButton = [this, layout](IconKind iconKind, const char* name) {
    auto* button = new QToolButton(toolbar_);
    button->setObjectName(QString::fromLatin1(name));
    button->setIcon(toolbarIcon(iconKind, palette_.ink, palette_.mutedInk));
    button->setIconSize(QSize(16, 16));
    button->setAutoRaise(true);
    button->setFocusPolicy(Qt::NoFocus);
    button->setCursor(Qt::PointingHandCursor);
    button->setFixedSize(24, 22);
    layout->addWidget(button);
    return button;
  };

  resizeButton_ = makeButton(IconKind::Resize, "ResizeTableButton");
  alignLeftButton_ = makeButton(IconKind::AlignLeft, "TableAlignLeftButton");
  alignCenterButton_ = makeButton(IconKind::AlignCenter, "TableAlignCenterButton");
  alignRightButton_ = makeButton(IconKind::AlignRight, "TableAlignRightButton");
  moreButton_ = makeButton(IconKind::More, "TableMoreActionsButton");
  deleteButton_ = makeButton(IconKind::Delete, "DeleteTableButton");
  retranslateUi();

  auto* shadow = new QGraphicsDropShadowEffect(toolbar_);
  shadow->setBlurRadius(14.0);
  shadow->setOffset(0.0, 2.0);
  shadow->setColor(palette_.shadow);
  toolbar_->setGraphicsEffect(shadow);
  applyTheme();

  connect(resizeButton_, &QToolButton::clicked, this, &TableToolbar::showResizePopup);
  connect(alignLeftButton_, &QToolButton::clicked, this,
          [this] { emit columnAlignmentRequested(TableAlignment::Left); });
  connect(alignCenterButton_, &QToolButton::clicked, this,
          [this] { emit columnAlignmentRequested(TableAlignment::Center); });
  connect(alignRightButton_, &QToolButton::clicked, this,
          [this] { emit columnAlignmentRequested(TableAlignment::Right); });
  connect(moreButton_, &QToolButton::clicked, this,
          [this] { emit moreActionsRequested(moreButton_->mapToGlobal(QPoint(0, moreButton_->height()))); });
  connect(deleteButton_, &QToolButton::clicked, this, [this] { emit deleteRequested(); });
}

void TableToolbar::retranslateUi() {
  if (!toolbar_)
    return;
  const auto setLabel = [](QToolButton* button, const QString& label) {
    button->setToolTip(label);
    button->setAccessibleName(label);
  };
  setLabel(resizeButton_, QCoreApplication::translate("muffin::TableToolbar", "Resize Table"));
  setLabel(alignLeftButton_, QCoreApplication::translate("muffin::TableToolbar", "Align Left"));
  setLabel(alignCenterButton_, QCoreApplication::translate("muffin::TableToolbar", "Align Center"));
  setLabel(alignRightButton_, QCoreApplication::translate("muffin::TableToolbar", "Align Right"));
  setLabel(moreButton_, QCoreApplication::translate("muffin::TableToolbar", "More Actions"));
  setLabel(deleteButton_, QCoreApplication::translate("muffin::TableToolbar", "Delete Table"));
}

void TableToolbar::show(const BlockLayout& table, qreal scrollY, const QRect& viewportRect) {
  ensureToolbar();
  if (!toolbar_ || !toolbarLayout_) {
    return;
  }

  QRectF tableRect = table.rect().translated(0, -scrollY);
  if (!tableRect.intersects(QRectF(viewportRect).adjusted(0, -40, 0, 40))) {
    forceHide();
    return;
  }

  updating_ = true;
  constexpr int gap = 6;
  constexpr int margin = 4;
  const int tableLeft = qRound(tableRect.left());
  const int tableTop = qRound(tableRect.top());

  // Measure the horizontal toolbar to decide whether it fits above the table.
  applyDirection(false);
  const int aboveY = tableTop - toolbar_->height() - gap;

  int x = 0;
  int y = 0;
  if (aboveY >= margin) {
    // Preferred: a horizontal toolbar floating above the table.
    x = tableLeft;
    y = aboveY;
  } else {
    // The table is pinned to the top of the viewport/page, so there is no room above. Float a
    // VERTICAL toolbar in the page's left margin instead — the editor centres the page, so the
    // margin usually has ample room, and the toolbar then never covers the first row.
    applyDirection(true);
    const int leftX = tableLeft - toolbar_->width() - gap;
    if (leftX >= margin) {
      x = leftX;
      y = qBound(margin, tableTop, qMax(margin, viewportRect.height() - toolbar_->height() - margin));
    } else {
      // Very narrow window: no room above or to the left. Fall back to a horizontal toolbar docked
      // at the viewport top (standard sticky behaviour; only the top edge overlaps, never cell text).
      applyDirection(false);
      x = tableLeft;
      y = margin;
    }
  }

  x = qBound(margin, x, qMax(margin, viewportRect.width() - toolbar_->width() - margin));
  y = qBound(margin, y, qMax(margin, viewportRect.height() - toolbar_->height() - margin));
  const bool wasVisible = toolbar_->isVisible();
  if (!wasVisible) {
    toolbar_->show();
    toolbar_->raise();
    if (viewport_ && viewport_->property("muffinSmoothAnimations").toBool()) {
      animateOverlaySlideIn(toolbar_, QPoint(x, y), QPoint(0, 5), 120);
    } else {
      toolbar_->move(x, y);
    }
  } else {
    stopOverlaySlide(toolbar_);
    toolbar_->move(x, y);
    toolbar_->raise();
  }
  updating_ = false;
}

void TableToolbar::applyDirection(bool vertical) {
  // Only the box-direction flip is gated on a change (it triggers a full relayout); adjustSize() is
  // cheap and runs every update so the measured width/height always match the current orientation
  // (and so the toolbar has a valid size on its first show).
  if (toolbarLayout_ && vertical != verticalToolbar_) {
    toolbarLayout_->setDirection(vertical ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
    verticalToolbar_ = vertical;
  }
  toolbar_->adjustSize();
}

void TableToolbar::showResizePopup() {
  ensureToolbar();
  if (!resizeButton_) {
    return;
  }

  if (!resizePopup_) {
    auto* popup = new TableResizePopup(viewport_->parentWidget());
    popup->setThemeColors(palette_.popupBg, palette_.border, palette_.ink, palette_.accent, palette_.isDark);
    popup->setResizeCallback([this](int rows, int columns) { emit resizeRequested(rows, columns); });
    resizePopup_ = popup;
  }

  auto* popup = static_cast<TableResizePopup*>(resizePopup_);
  popup->setCurrentSize(cachedRows_, cachedColumns_);
  const QPoint popupTarget = resizeButton_->mapToGlobal(QPoint(0, resizeButton_->height() + 3));
  popup->show();
  popup->raise();
  animatePopupWindowIn(popup, popupTarget, 6, 125);
}

const BlockLayout* TableToolbar::activeTableLayout(const HitTestResult& hit, const DocumentLayout* layout) const {
  if (!layout || hit.zone != HitTestResult::Zone::TableCell || hit.tableRow < 0 || hit.tableColumn < 0) {
    return nullptr;
  }
  const BlockLayout* table = layout->blockIfPromoted(hit.blockId);
  if (!table || table->type() != BlockType::Table || hit.tableRow >= static_cast<int>(table->tableRows().size())) {
    return nullptr;
  }
  const auto& row = table->tableRows().at(static_cast<size_t>(hit.tableRow));
  if (hit.tableColumn >= static_cast<int>(row.cells.size())) {
    return nullptr;
  }
  return table;
}

QPair<int, int> TableToolbar::activeTableSize(const BlockLayout* table) const {
  if (!table) {
    return {1, 1};
  }
  int rows = static_cast<int>(table->tableRows().size());
  int columns = 1;
  for (const BlockLayout::TableRowLayout& row : table->tableRows()) {
    columns = qMax(columns, static_cast<int>(row.cells.size()));
  }
  return {qMax(1, rows), columns};
}

} // namespace muffin
