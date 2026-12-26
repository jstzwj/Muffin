#include "editor/FindBarWidget.h"

#include "theme/RenderTheme.h"

#include <QCheckBox>
#include <QEasingCurve>
#include <QEvent>
#include <QFrame>
#include <QGraphicsDropShadowEffect>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QShowEvent>
#include <QVBoxLayout>

namespace {

QColor blendFindColor(const QColor& from, const QColor& to, qreal amount) {
  if (!from.isValid())
    return to;
  if (!to.isValid())
    return from;
  const qreal t = qBound<qreal>(0.0, amount, 1.0);
  const qreal inv = 1.0 - t;
  return QColor::fromRgbF(from.redF() * inv + to.redF() * t, from.greenF() * inv + to.greenF() * t,
                          from.blueF() * inv + to.blueF() * t, 1.0);
}

// Crisp icon-only QPushButton that keeps its translated text() intact for
// accessibility and test lookups while rendering a centered vector glyph.
class FindIconButton final : public QPushButton {
public:
  enum class Glyph { Up, Down, Close };

  FindIconButton(Glyph glyph, QWidget* parent) : QPushButton(parent), glyph_(glyph) {
    setFixedSize(26, 26);
    setFlat(true);
    setFocusPolicy(Qt::NoFocus);
    setCursor(Qt::PointingHandCursor);
  }

  void setThemeColors(const QColor& ink, const QColor& hover, const QColor& pressed) {
    ink_ = ink;
    hover_ = hover;
    pressed_ = pressed;
    update();
  }

protected:
  void paintEvent(QPaintEvent*) override {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    if (isDown()) {
      p.setPen(Qt::NoPen);
      p.setBrush(pressed_);
      p.drawRoundedRect(rect().adjusted(1, 1, -1, -1), 5, 5);
    } else if (underMouse()) {
      p.setPen(Qt::NoPen);
      p.setBrush(hover_);
      p.drawRoundedRect(rect().adjusted(1, 1, -1, -1), 5, 5);
    }

    QColor stroke = ink_;
    if (!isEnabled()) {
      stroke.setAlpha(90);
    } else if (!underMouse() && !isDown()) {
      stroke.setAlpha(200);
    }
    p.setPen(QPen(stroke, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);

    const QPointF c = QRectF(rect()).center();
    QPainterPath path;
    switch (glyph_) {
    case Glyph::Up:
      path.moveTo(c.x() - 4.0, c.y() + 2.0);
      path.lineTo(c.x(), c.y() - 2.2);
      path.lineTo(c.x() + 4.0, c.y() + 2.0);
      break;
    case Glyph::Down:
      path.moveTo(c.x() - 4.0, c.y() - 2.0);
      path.lineTo(c.x(), c.y() + 2.2);
      path.lineTo(c.x() + 4.0, c.y() - 2.0);
      break;
    case Glyph::Close:
      path.moveTo(c.x() - 3.8, c.y() - 3.8);
      path.lineTo(c.x() + 3.8, c.y() + 3.8);
      path.moveTo(c.x() + 3.8, c.y() - 3.8);
      path.lineTo(c.x() - 3.8, c.y() + 3.8);
      break;
    }
    p.drawPath(path);
  }

private:
  Glyph glyph_;
  QColor ink_{31, 35, 40};
  QColor hover_{31, 35, 40, 18};
  QColor pressed_{31, 35, 40, 32};
};

// Compact pill QCheckBox ("Aa" / ".*") that retains its translated text() for
// accessibility/tooltips while painting a modern toggle badge.
class FindOptionChip final : public QCheckBox {
public:
  FindOptionChip(QString badge, QWidget* parent) : QCheckBox(parent), badge_(std::move(badge)) {
    setFixedSize(28, 24);
    setFocusPolicy(Qt::NoFocus);
    setCursor(Qt::PointingHandCursor);
  }

  void setThemeColors(const QColor& ink, const QColor& muted, const QColor& accent, const QColor& hover) {
    ink_ = ink;
    muted_ = muted;
    accent_ = accent;
    hover_ = hover;
    update();
  }

protected:
  void paintEvent(QPaintEvent*) override {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    if (isChecked()) {
      QColor fill = accent_;
      fill.setAlpha(44);
      QColor border = accent_;
      border.setAlpha(170);
      p.setPen(QPen(border, 1.0));
      p.setBrush(fill);
      p.drawRoundedRect(box, 5.0, 5.0);
    } else if (underMouse()) {
      p.setPen(Qt::NoPen);
      p.setBrush(hover_);
      p.drawRoundedRect(box, 5.0, 5.0);
    }

    QFont f = font();
    f.setPixelSize(11);
    f.setWeight(isChecked() ? QFont::DemiBold : QFont::Medium);
    p.setFont(f);
    p.setPen(isChecked() ? accent_ : (underMouse() ? ink_ : muted_));
    p.drawText(rect(), Qt::AlignCenter, badge_);
  }

private:
  QString badge_;
  QColor ink_{31, 35, 40};
  QColor muted_{101, 109, 118};
  QColor accent_{37, 99, 235};
  QColor hover_{31, 35, 40, 18};
};

} // namespace

muffin::FindBarWidget::FindBarWidget(QWidget* parent) : QWidget(parent) {
  setObjectName(QStringLiteral("FindBarWidget"));
  setupUi();
  applyTheme();
}

void muffin::FindBarWidget::setupUi() {
  auto* outerLayout = new QVBoxLayout(this);
  // Leave room around the floating card so the drop shadow never clips.
  outerLayout->setContentsMargins(10, 8, 10, 12);
  outerLayout->setSpacing(0);

  card_ = new QFrame(this);
  card_->setObjectName(QStringLiteral("FindBarCard"));
  auto* shadow = new QGraphicsDropShadowEffect(card_);
  shadow->setBlurRadius(20.0);
  shadow->setOffset(0.0, 4.0);
  shadow->setColor(palette_.shadow);
  card_->setGraphicsEffect(shadow);
  outerLayout->addWidget(card_);

  auto* mainLayout = new QVBoxLayout(card_);
  mainLayout->setContentsMargins(10, 8, 8, 8);
  mainLayout->setSpacing(6);

  // Find row
  auto* findRow = new QHBoxLayout();
  findRow->setContentsMargins(0, 0, 0, 0);
  findRow->setSpacing(4);

  findEdit_ = new QLineEdit(card_);
  findEdit_->setObjectName(QStringLiteral("FindBarInput"));
  findEdit_->setMinimumWidth(200);
  findEdit_->setFixedHeight(28);
  connect(findEdit_, &QLineEdit::textChanged, this, [this](const QString& text) {
    Q_UNUSED(text)
    setResultInfo(0, 0);
    emit searchParametersChanged();
  });

  caseCheck_ = new FindOptionChip(QStringLiteral("Aa"), card_);
  caseCheck_->setObjectName(QStringLiteral("FindCaseToggle"));
  regexCheck_ = new FindOptionChip(QStringLiteral(".*"), card_);
  regexCheck_->setObjectName(QStringLiteral("FindRegexToggle"));
  connect(regexCheck_, &QCheckBox::toggled, this, [this] {
    setResultInfo(0, 0);
    emit searchParametersChanged();
  });
  connect(caseCheck_, &QCheckBox::toggled, this, [this] {
    setResultInfo(0, 0);
    emit searchParametersChanged();
  });

  resultLabel_ = new QLabel(card_);
  resultLabel_->setObjectName(QStringLiteral("FindResultLabel"));
  resultLabel_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
  resultLabel_->setMinimumWidth(52);

  prevButton_ = new FindIconButton(FindIconButton::Glyph::Up, card_);
  prevButton_->setObjectName(QStringLiteral("FindPrevButton"));
  connect(prevButton_, &QPushButton::clicked, this,
          [this] { emit findRequested(findEdit_->text(), false, regularExpressionEnabled(), caseSensitiveEnabled()); });

  nextButton_ = new FindIconButton(FindIconButton::Glyph::Down, card_);
  nextButton_->setObjectName(QStringLiteral("FindNextButton"));
  connect(nextButton_, &QPushButton::clicked, this,
          [this] { emit findRequested(findEdit_->text(), true, regularExpressionEnabled(), caseSensitiveEnabled()); });

  closeButton_ = new FindIconButton(FindIconButton::Glyph::Close, card_);
  closeButton_->setObjectName(QStringLiteral("FindCloseButton"));
  connect(closeButton_, &QPushButton::clicked, this, &FindBarWidget::closed);

  findRow->addWidget(findEdit_, 1);
  findRow->addWidget(caseCheck_);
  findRow->addWidget(regexCheck_);
  findRow->addWidget(resultLabel_);
  findRow->addWidget(prevButton_);
  findRow->addWidget(nextButton_);
  findRow->addWidget(closeButton_);

  mainLayout->addLayout(findRow);

  // Replace row (hidden by default)
  replaceRow_ = new QWidget(card_);
  auto* replaceLayout = new QHBoxLayout(replaceRow_);
  replaceLayout->setContentsMargins(0, 0, 0, 0);
  replaceLayout->setSpacing(6);

  replaceEdit_ = new QLineEdit(replaceRow_);
  replaceEdit_->setObjectName(QStringLiteral("FindReplaceInput"));
  replaceEdit_->setMinimumWidth(200);
  replaceEdit_->setFixedHeight(28);
  connect(replaceEdit_, &QLineEdit::textChanged, this, &FindBarWidget::searchParametersChanged);

  replaceButton_ = new QPushButton(replaceRow_);
  replaceButton_->setObjectName(QStringLiteral("FindReplaceButton"));
  replaceButton_->setCursor(Qt::PointingHandCursor);
  connect(replaceButton_, &QPushButton::clicked, this, [this] {
    emit replaceRequested(findEdit_->text(), replaceEdit_->text(), regularExpressionEnabled(), caseSensitiveEnabled());
  });

  replaceAllButton_ = new QPushButton(replaceRow_);
  replaceAllButton_->setObjectName(QStringLiteral("FindReplaceAllButton"));
  replaceAllButton_->setCursor(Qt::PointingHandCursor);
  connect(replaceAllButton_, &QPushButton::clicked, this, [this] {
    emit replaceAllRequested(findEdit_->text(), replaceEdit_->text(), regularExpressionEnabled(),
                             caseSensitiveEnabled());
  });

  replaceLayout->addWidget(replaceEdit_, 1);
  replaceLayout->addWidget(replaceButton_);
  replaceLayout->addWidget(replaceAllButton_);

  replaceRow_->setVisible(false);
  mainLayout->addWidget(replaceRow_);

  retranslateUi();
}

void muffin::FindBarWidget::setTheme(const RenderTheme& theme) {
  const QColor pageBg = theme.pageBackgroundColor().isValid() ? theme.pageBackgroundColor() : theme.backgroundColor();
  const QColor bg = pageBg.isValid() ? pageBg : QColor(Qt::white);
  const QColor text = theme.textColor().isValid() ? theme.textColor() : QColor(31, 35, 40);
  const QColor muted = theme.mutedTextColor().isValid() ? theme.mutedTextColor() : QColor(101, 109, 118);
  const QColor accent = theme.linkColor().isValid() ? theme.linkColor() : QColor(37, 99, 235);
  const bool isDark = bg.lightness() < 128;

  palette_.cardBg = isDark ? blendFindColor(bg, QColor(Qt::white), 0.065) : bg;
  palette_.inputBg = isDark ? blendFindColor(bg, QColor(Qt::black), 0.14) : blendFindColor(bg, text, 0.035);
  palette_.text = text;
  palette_.muted = muted;
  palette_.border = blendFindColor(palette_.cardBg, text, isDark ? 0.18 : 0.14);
  palette_.accent = accent;
  palette_.accentText = accent.lightness() < 140 ? QColor(Qt::white) : QColor(17, 24, 39);
  palette_.hover = text;
  palette_.hover.setAlpha(isDark ? 24 : 16);
  palette_.pressed = text;
  palette_.pressed.setAlpha(isDark ? 42 : 28);
  palette_.error = isDark ? QColor(248, 113, 113) : QColor(220, 38, 38);
  palette_.shadow = isDark ? QColor(0, 0, 0, 120) : QColor(15, 23, 42, 42);
  palette_.isDark = isDark;
  applyTheme();
}

void muffin::FindBarWidget::applyTheme() {
  if (!card_)
    return;

  const QColor btnBg = blendFindColor(palette_.cardBg, palette_.text, palette_.isDark ? 0.08 : 0.04);
  const QColor btnHover = blendFindColor(palette_.cardBg, palette_.text, palette_.isDark ? 0.14 : 0.08);
  const QColor resultInk = hasError_ ? palette_.error : palette_.muted;

  card_->setStyleSheet(QStringLiteral("QFrame#FindBarCard {"
                                      "  background:%1;"
                                      "  border:1px solid %2;"
                                      "  border-radius:10px;"
                                      "}"
                                      "QLineEdit#FindBarInput, QLineEdit#FindReplaceInput {"
                                      "  background:%3;"
                                      "  color:%4;"
                                      "  border:1px solid %2;"
                                      "  border-radius:6px;"
                                      "  padding:2px 8px;"
                                      "  font-size:13px;"
                                      "  selection-background-color:%5;"
                                      "  selection-color:%6;"
                                      "}"
                                      "QLineEdit#FindBarInput:focus, QLineEdit#FindReplaceInput:focus {"
                                      "  border-color:%5;"
                                      "}"
                                      "QLabel#FindResultLabel {"
                                      "  color:%7;"
                                      "  background:transparent;"
                                      "  font-size:12px;"
                                      "  padding:0 4px;"
                                      "}"
                                      "QPushButton#FindReplaceButton, QPushButton#FindReplaceAllButton {"
                                      "  background:%8;"
                                      "  color:%4;"
                                      "  border:1px solid %2;"
                                      "  border-radius:6px;"
                                      "  padding:0 10px;"
                                      "  min-height:26px;"
                                      "  font-size:12px;"
                                      "}"
                                      "QPushButton#FindReplaceButton:hover, QPushButton#FindReplaceAllButton:hover {"
                                      "  background:%9;"
                                      "  border-color:%5;"
                                      "}")
                           .arg(palette_.cardBg.name(QColor::HexRgb), palette_.border.name(QColor::HexRgb),
                                palette_.inputBg.name(QColor::HexRgb), palette_.text.name(QColor::HexRgb),
                                palette_.accent.name(QColor::HexRgb), palette_.accentText.name(QColor::HexRgb),
                                resultInk.name(QColor::HexRgb), btnBg.name(QColor::HexRgb),
                                btnHover.name(QColor::HexRgb)));

  if (auto* shadow = qobject_cast<QGraphicsDropShadowEffect*>(card_->graphicsEffect())) {
    shadow->setColor(palette_.shadow);
  }
  for (auto* btn : {prevButton_, nextButton_, closeButton_}) {
    if (auto* iconBtn = static_cast<FindIconButton*>(btn)) {
      iconBtn->setThemeColors(palette_.text, palette_.hover, palette_.pressed);
    }
  }
  for (auto* check : {caseCheck_, regexCheck_}) {
    if (auto* chip = static_cast<FindOptionChip*>(check)) {
      chip->setThemeColors(palette_.text, palette_.muted, palette_.accent, palette_.hover);
    }
  }
}

void muffin::FindBarWidget::setSmoothAnimationsEnabled(bool enabled) {
  smoothAnimationsEnabled_ = enabled;
  if (!enabled && slideAnimation_) {
    slideAnimation_->stop();
  }
}

void muffin::FindBarWidget::showAt(const QPoint& targetPos) {
  const bool wasHidden = !isVisible();
  if (!smoothAnimationsEnabled_ || !wasHidden) {
    if (slideAnimation_) {
      slideAnimation_->stop();
    }
    move(targetPos);
    show();
    raise();
    return;
  }
  if (!slideAnimation_) {
    slideAnimation_ = new QPropertyAnimation(this, QByteArrayLiteral("pos"), this);
    slideAnimation_->setDuration(140);
    slideAnimation_->setEasingCurve(QEasingCurve::OutCubic);
  }
  slideAnimation_->stop();
  const QPoint startPos = targetPos - QPoint(0, 10);
  move(startPos);
  show();
  raise();
  slideAnimation_->setStartValue(startPos);
  slideAnimation_->setEndValue(targetPos);
  slideAnimation_->start();
}

void muffin::FindBarWidget::retranslateUi() {
  findEdit_->setPlaceholderText(tr("Find"));
  prevButton_->setText(tr("Previous"));
  prevButton_->setToolTip(prevButton_->text());
  prevButton_->setAccessibleName(prevButton_->text());
  nextButton_->setText(tr("Next"));
  nextButton_->setToolTip(nextButton_->text());
  nextButton_->setAccessibleName(nextButton_->text());
  closeButton_->setText(tr("Close"));
  closeButton_->setToolTip(closeButton_->text());
  closeButton_->setAccessibleName(closeButton_->text());
  replaceEdit_->setPlaceholderText(tr("Replace"));
  replaceButton_->setText(tr("Replace"));
  replaceAllButton_->setText(tr("Replace All"));
  regexCheck_->setText(tr("Regex"));
  regexCheck_->setToolTip(regexCheck_->text());
  regexCheck_->setAccessibleName(regexCheck_->text());
  caseCheck_->setText(tr("Match Case"));
  caseCheck_->setToolTip(caseCheck_->text());
  caseCheck_->setAccessibleName(caseCheck_->text());
}

void muffin::FindBarWidget::setSearchText(const QString& text) {
  findEdit_->setText(text);
  findEdit_->selectAll();
}

QString muffin::FindBarWidget::searchText() const {
  return findEdit_->text();
}

bool muffin::FindBarWidget::regularExpressionEnabled() const {
  return regexCheck_ && regexCheck_->isChecked();
}

bool muffin::FindBarWidget::caseSensitiveEnabled() const {
  return caseCheck_ && caseCheck_->isChecked();
}

void muffin::FindBarWidget::setReplaceVisible(bool visible) {
  if (replaceRow_->isVisible() == visible)
    return;
  replaceRow_->setVisible(visible);
  adjustSize();
  emit layoutGeometryChanged();
}

void muffin::FindBarWidget::activateFind() {
  findEdit_->setFocus();
  findEdit_->selectAll();
}

void muffin::FindBarWidget::activateReplace() {
  setReplaceVisible(true);
  findEdit_->setFocus();
  findEdit_->selectAll();
}

void muffin::FindBarWidget::setSearchBusy() {
  if (hasError_) {
    hasError_ = false;
    applyTheme();
  }
  resultLabel_->setText(QString(QChar(0x2026)));
}

void muffin::FindBarWidget::setResultInfo(qsizetype current, qsizetype total) {
  if (hasError_) {
    hasError_ = false;
    applyTheme();
  }
  resultLabel_->setToolTip(QString());
  if (current < 0) {
    resultLabel_->setText(tr("Not found"));
  } else if (total > 0) {
    resultLabel_->setText(tr("%1/%2").arg(current + 1).arg(total));
  } else {
    resultLabel_->clear();
  }
}

void muffin::FindBarWidget::setErrorText(const QString& error) {
  if (!hasError_) {
    hasError_ = true;
    applyTheme();
  }
  resultLabel_->setText(error);
  resultLabel_->setToolTip(error);
}

void muffin::FindBarWidget::keyPressEvent(QKeyEvent* event) {
  if (event->key() == Qt::Key_Escape) {
    emit closed();
    event->accept();
    return;
  }
  if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
    const bool forward = !(event->modifiers() & Qt::ShiftModifier);
    emit findRequested(findEdit_->text(), forward, regularExpressionEnabled(), caseSensitiveEnabled());
    event->accept();
    return;
  }
  QWidget::keyPressEvent(event);
}

void muffin::FindBarWidget::showEvent(QShowEvent* event) {
  QWidget::showEvent(event);
  emit layoutGeometryChanged();
  activateFind();
}

void muffin::FindBarWidget::hideEvent(QHideEvent* event) {
  if (slideAnimation_) {
    slideAnimation_->stop();
  }
  QWidget::hideEvent(event);
}

void muffin::FindBarWidget::changeEvent(QEvent* event) {
  if (event->type() == QEvent::LanguageChange) {
    retranslateUi();
  }
  QWidget::changeEvent(event);
}
