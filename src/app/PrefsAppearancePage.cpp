#include "app/PrefsAppearancePage.h"
#include "app/PreferencesComboBox.h"
#include "app/ToggleSwitch.h"
#include "theme/TypographyOverrides.h"
#include "theme/RenderTheme.h"
#include "theme/FontRendering.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QFontDatabase>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStyledItemDelegate>
#include <QStyle>
#include <QVBoxLayout>

namespace {

// Keep names in the UI font so symbolic and decorative families remain identifiable.
// FontRole supplies the sample font; the standard style still paints focus and selection.
class FontPreviewDelegate final : public QStyledItemDelegate {
public:
  using QStyledItemDelegate::QStyledItemDelegate;

  void setSampleText(QString text) { sampleText_ = std::move(text); }

  void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override {
    QStyleOptionViewItem item(option);
    initStyleOption(&item, index);
    auto sampleFont = item.font;
    sampleFont.setPixelSize(16);
    muffin::font_rendering::configureForScreen(sampleFont);
    item.font = option.font;
    const auto name = item.text;
    item.text.clear();
    const auto* style = item.widget ? item.widget->style() : QApplication::style();
    style->drawControl(QStyle::CE_ItemViewItem, &item, painter, item.widget);

    const auto content = item.rect.adjusted(12, 0, -12, 0);
    const int sampleWidth = qMin(220, content.width() / 2);
    const QRect nameRect(content.left(), content.top(), content.width() - sampleWidth - 16, content.height());
    const QRect sampleRect(content.right() - sampleWidth + 1, content.top(), sampleWidth, content.height());
    const auto colorGroup = item.state & QStyle::State_Enabled ? QPalette::Normal : QPalette::Disabled;
    const auto colorRole = item.state & QStyle::State_Selected ? QPalette::HighlightedText : QPalette::Text;
    painter->save();
    painter->setClipRect(content);
    painter->setPen(item.palette.color(colorGroup, colorRole));
    painter->setFont(item.font);
    painter->drawText(nameRect, Qt::AlignVCenter | Qt::AlignLeft,
                      QFontMetrics(item.font).elidedText(name, Qt::ElideRight, nameRect.width()));
    painter->setFont(sampleFont);
    painter->drawText(sampleRect, Qt::AlignVCenter | Qt::AlignLeft,
                      QFontMetrics(sampleFont).elidedText(sampleText_, Qt::ElideRight, sampleRect.width()));
    painter->restore();
  }

  QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override {
    Q_UNUSED(index);
    // Preview rows have a stable UI-sized height, independent of the document's font size.
    return QSize(360, qMax(36, option.fontMetrics.height() + 18));
  }

private:
  QString sampleText_ = QStringLiteral("ABC 123");
};

void addFontFamily(QComboBox* combo, const QString& family) {
  combo->addItem(family, family);
  combo->setItemData(combo->count() - 1, QFont(family), Qt::FontRole);
  combo->setItemData(combo->count() - 1, family, Qt::ToolTipRole);
}

QColor blendPreview(const QColor& from, const QColor& to, qreal t) {
  if (!from.isValid())
    return to;
  if (!to.isValid())
    return from;
  const qreal inv = 1.0 - t;
  return QColor::fromRgbF(from.redF() * inv + to.redF() * t, from.greenF() * inv + to.greenF() * t,
                          from.blueF() * inv + to.blueF() * t, 1.0);
}

// Self-painted miniature theme preview card displaying chrome strip, sidebar,
// page canvas, heading/body bars, code chip, accent dot, and selected check badge.
class ThemePreviewCard final : public QWidget {
public:
  ThemePreviewCard(const muffin::ThemeDefinition& def, QString displayLabel, QWidget* parent = nullptr)
      : QWidget(parent), def_(def), id_(def.id), label_(std::move(displayLabel)) {
    setObjectName(QStringLiteral("ThemePreviewCard"));
    setProperty("themeId", id_);
    setCursor(Qt::PointingHandCursor);
    setAttribute(Qt::WA_Hover, true);
    setFixedSize(148, 102);
    setToolTip(label_);
    setAccessibleName(label_);
  }

  const QString& themeId() const { return id_; }

  void setSelected(bool selected) {
    if (selected_ != selected) {
      selected_ = selected;
      update();
    }
  }

  void setAccentHint(const QColor& accent) {
    if (accentHint_ != accent) {
      accentHint_ = accent;
      update();
    }
  }

  std::function<void(const QString&)> onSelected;

protected:
  void enterEvent(QEnterEvent* event) override {
    QWidget::enterEvent(event);
    hovered_ = true;
    update();
  }

  void leaveEvent(QEvent* event) override {
    QWidget::leaveEvent(event);
    hovered_ = false;
    update();
  }

  void mousePressEvent(QMouseEvent* event) override {
    if (event->button() == Qt::LeftButton) {
      if (onSelected) {
        onSelected(id_);
      }
      event->accept();
      return;
    }
    QWidget::mousePressEvent(event);
  }

  void paintEvent(QPaintEvent*) override {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);

    const auto& c = def_.colors;
    const QColor cardBg = c.background.isValid() ? c.background : QColor(Qt::white);
    const QColor chromeBg = c.chromeBackground.isValid() ? c.chromeBackground : cardBg;
    const QColor sidebarBg = c.surface.isValid() ? c.surface : blendPreview(chromeBg, cardBg, 0.35);
    const QColor ink = c.text.isValid() ? c.text : QColor(31, 35, 40);
    const QColor muted = c.muted.isValid() ? c.muted : blendPreview(cardBg, ink, 0.45);
    const QColor accent = c.accent.isValid() ? c.accent : (c.link.isValid() ? c.link : QColor(37, 99, 235));
    const QColor codeBg = c.codeBackground.isValid() ? c.codeBackground : blendPreview(cardBg, ink, 0.08);
    const QColor frameAccent = accentHint_.isValid() ? accentHint_ : accent;

    const QRectF thumb(3.0, 3.0, width() - 6.0, 74.0);
    const qreal radius = 8.0;

    // Soft ambient shadow beneath preview thumbnail.
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0, 0, 0, hovered_ ? 30 : 16));
    p.drawRoundedRect(thumb.translated(0.0, hovered_ ? 2.0 : 1.0), radius, radius);

    // Clip miniature window content to rounded thumbnail frame.
    p.save();
    QPainterPath clip;
    clip.addRoundedRect(thumb, radius, radius);
    p.setClipPath(clip);

    // Main canvas background
    p.fillRect(thumb, cardBg);

    // Miniature top titlebar
    const QRectF topBar(thumb.left(), thumb.top(), thumb.width(), 13.0);
    p.fillRect(topBar, chromeBg);
    for (int i = 0; i < 3; ++i) {
      QColor dot = muted;
      dot.setAlpha(130);
      p.setBrush(dot);
      p.drawEllipse(QPointF(topBar.left() + 9.0 + i * 7.0, topBar.center().y()), 2.0, 2.0);
    }

    // Miniature sidebar strip
    const QRectF side(thumb.left(), topBar.bottom(), 34.0, thumb.height() - topBar.height());
    p.fillRect(side, sidebarBg);
    QColor sideSep = ink;
    sideSep.setAlpha(24);
    p.setPen(QPen(sideSep, 1.0));
    p.drawLine(QPointF(side.right(), side.top()), QPointF(side.right(), side.bottom()));
    p.setPen(Qt::NoPen);
    // Tiny sidebar nav bars
    QColor navTint = muted;
    navTint.setAlpha(105);
    p.setBrush(accent);
    p.drawRoundedRect(QRectF(side.left() + 6.0, side.top() + 8.0, 22.0, 4.0), 2.0, 2.0);
    p.setBrush(navTint);
    p.drawRoundedRect(QRectF(side.left() + 6.0, side.top() + 17.0, 18.0, 3.5), 1.5, 1.5);
    p.drawRoundedRect(QRectF(side.left() + 6.0, side.top() + 25.0, 20.0, 3.5), 1.5, 1.5);
    p.drawRoundedRect(QRectF(side.left() + 6.0, side.top() + 33.0, 14.0, 3.5), 1.5, 1.5);

    // Miniature heading, body lines, and code block in canvas
    const qreal cx = side.right() + 10.0;
    const qreal cw = thumb.right() - cx - 10.0;
    p.setBrush(ink);
    p.drawRoundedRect(QRectF(cx, topBar.bottom() + 9.0, cw * 0.62, 5.5), 2.0, 2.0);

    QColor bodyLine = muted;
    bodyLine.setAlpha(140);
    p.setBrush(bodyLine);
    p.drawRoundedRect(QRectF(cx, topBar.bottom() + 20.0, cw * 0.96, 3.5), 1.5, 1.5);
    p.drawRoundedRect(QRectF(cx, topBar.bottom() + 27.0, cw * 0.80, 3.5), 1.5, 1.5);

    // Miniature code chip with accent bar
    const QRectF codeRect(cx, topBar.bottom() + 37.0, cw * 0.92, 16.0);
    p.setBrush(codeBg);
    p.drawRoundedRect(codeRect, 3.0, 3.0);
    p.setBrush(accent);
    p.drawRoundedRect(QRectF(codeRect.left() + 5.0, codeRect.top() + 6.0, 16.0, 3.0), 1.5, 1.5);
    p.setBrush(bodyLine);
    p.drawRoundedRect(QRectF(codeRect.left() + 24.0, codeRect.top() + 6.0, 28.0, 3.0), 1.5, 1.5);

    // Subtle hairline separator under topbar
    p.setPen(QPen(sideSep, 1.0));
    p.drawLine(QPointF(topBar.left(), topBar.bottom()), QPointF(topBar.right(), topBar.bottom()));
    p.restore();

    // Outer card border (accent ring when selected)
    QColor border =
        selected_ ? frameAccent
                  : (hovered_ ? blendPreview(frameAccent, ink, 0.35) : palette().color(QPalette::PlaceholderText));
    if (!selected_) {
      border.setAlpha(hovered_ ? 160 : 75);
    }
    p.setPen(QPen(border, selected_ ? 2.0 : 1.0));
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(thumb, radius, radius);

    // Selected check badge
    if (selected_) {
      const QRectF badge(thumb.right() - 19.0, thumb.top() + 6.0, 13.0, 13.0);
      p.setPen(Qt::NoPen);
      p.setBrush(frameAccent);
      p.drawEllipse(badge);
      p.setPen(QPen(frameAccent.lightnessF() < 0.55 ? Qt::white : QColor(17, 24, 39), 1.6, Qt::SolidLine, Qt::RoundCap,
                    Qt::RoundJoin));
      QPainterPath check;
      check.moveTo(badge.left() + 3.5, badge.center().y() + 0.2);
      check.lineTo(badge.left() + 5.8, badge.bottom() - 3.6);
      check.lineTo(badge.right() - 3.4, badge.top() + 4.0);
      p.drawPath(check);
    }

    // Theme display label beneath thumbnail
    QFont lf = font();
    lf.setWeight(selected_ ? QFont::DemiBold : QFont::Normal);
    if (lf.pixelSize() > 12) {
      lf.setPixelSize(12);
    }
    p.setFont(lf);
    p.setPen(selected_ ? frameAccent : palette().color(QPalette::WindowText));
    const QRect labelRect(2, 81, width() - 4, 18);
    p.drawText(labelRect, Qt::AlignCenter, QFontMetrics(lf).elidedText(label_, Qt::ElideRight, labelRect.width()));
  }

private:
  muffin::ThemeDefinition def_;
  QString id_;
  QString label_;
  QColor accentHint_;
  bool selected_ = false;
  bool hovered_ = false;
};

} // namespace

muffin::PrefsAppearancePage::PrefsAppearancePage(QWidget* parent) : PreferencesPage(parent) {
  auto* cardColumn = makeSettingsGroup();

  // --- Card 1: Theme ---
  auto* themeCard = makeCard(this);
  auto* themeLayout = new QVBoxLayout(themeCard);
  themeLayout->setContentsMargins(kRowHorizontalMargin, kRowVerticalMargin, kRowHorizontalMargin, kRowVerticalMargin);
  themeLayout->setSpacing(10);
  themeLabel_ = makeSectionLabel(themeCard);
  themeCombo_ = new PreferencesComboBox(themeCard);
  themeCombo_->setMinimumWidth(260);
  auto* themeRow = new QHBoxLayout();
  themeRow->setSpacing(18);
  themeRow->addWidget(themeLabel_);
  themeRow->addStretch(1);
  themeRow->addWidget(themeCombo_);
  themeLayout->addLayout(themeRow);
  themeCardsHost_ = new QWidget(themeCard);
  themeCardsLayout_ = new QGridLayout(themeCardsHost_);
  themeCardsLayout_->setContentsMargins(0, 2, 0, 2);
  themeCardsLayout_->setHorizontalSpacing(10);
  themeCardsLayout_->setVerticalSpacing(10);
  themeLayout->addWidget(themeCardsHost_);
  importThemeButton_ = makeButton(themeCard);
  importThemeButton_->setCursor(Qt::PointingHandCursor);
  themeLayout->addWidget(importThemeButton_, 0, Qt::AlignLeft);
  cardColumn->addWidget(themeCard);

  // --- Card 2: Zoom ---
  auto* zoomCard = makeCard(this);
  auto* zoomCardLayout = new QVBoxLayout(zoomCard);
  zoomCardLayout->setContentsMargins(kRowHorizontalMargin, kRowVerticalMargin, kRowHorizontalMargin,
                                     kRowVerticalMargin);
  zoomCardLayout->setSpacing(kRowSpacing);
  zoomLabel_ = makeSectionLabel(zoomCard);
  auto* zoomRow = new QHBoxLayout();
  zoomRow->setSpacing(10);
  zoomCombo_ = new PreferencesComboBox(zoomCard);
  addNumberItems(zoomCombo_, {60, 75, 90, 100, 110, 125, 150, 175, 200}, QStringLiteral("%"));
  zoomCombo_->setMinimumWidth(180);
  resetZoomButton_ = makeButton(zoomCard);
  zoomRow->addWidget(zoomCombo_);
  zoomRow->addWidget(resetZoomButton_);
  zoomRow->addStretch(1);
  zoomCardLayout->addWidget(zoomLabel_);
  zoomCardLayout->addSpacing(2);
  zoomCardLayout->addLayout(zoomRow);
  cardColumn->addWidget(zoomCard);

  // --- Card 3: Font Size ---
  auto* fontSizeCard = makeCard(this);
  auto* fontSizeLayout = new QHBoxLayout(fontSizeCard);
  fontSizeLayout->setContentsMargins(kRowHorizontalMargin, kRowVerticalMargin, kRowHorizontalMargin,
                                     kRowVerticalMargin);
  fontSizeLayout->setSpacing(18);
  fontSizeLabel_ = makeSectionLabel(fontSizeCard);
  fontSizeCombo_ = new PreferencesComboBox(fontSizeCard);
  addNumberItems(fontSizeCombo_, {12, 14, 15, 16, 18, 20, 22, 24}, QStringLiteral("px"));
  fontSizeCombo_->setMinimumWidth(180);
  fontSizeLayout->addWidget(fontSizeLabel_);
  fontSizeLayout->addStretch(1);
  fontSizeLayout->addWidget(fontSizeCombo_);
  cardColumn->addWidget(fontSizeCard);

  auto* fontsCard = makeCard(this);
  auto* fontsLayout = makeCardLayout(fontsCard);
  typographyLabel_ = makeSectionLabel(fontsCard);
  typographyNote_ = makeMutedLabel(fontsCard);
  typographyNote_->setWordWrap(true);
  fontsLayout->addWidget(typographyLabel_);
  fontsLayout->addWidget(typographyNote_);
  for (auto& section : typographySections_)
    section = makeSectionLabel(fontsCard);
  fontsLayout->addSpacing(4);
  fontsLayout->addWidget(typographySections_[0]);
  auto* fontForm = new QFormLayout();
  fontForm->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
  fontForm->setRowWrapPolicy(QFormLayout::WrapLongRows);
  fontForm->setSpacing(kRowSpacing);
  fontsLayout->addLayout(fontForm);
  const auto families = QFontDatabase::families();
  const char* familyNames[] = {"TypographyBodyFamily", "TypographyCodeFamily"};
  for (int i = 0; i < 2; ++i) {
    familyLabels_[i] = new QLabel(fontsCard);
    auto* combo = familyCombos_[i] = new PreferencesComboBox(fontsCard);
    combo->setObjectName(QString::fromLatin1(familyNames[i]));
    combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    combo->setMinimumContentsLength(18);
    combo->addItem(QString(), QString());
    for (const auto& family : families)
      addFontFamily(combo, family);
    polishComboBox(combo, 12);
    combo->setItemDelegate(new FontPreviewDelegate(combo));
    fontForm->addRow(familyLabels_[i], combo);
  }
  std::array<QGridLayout*, 2> sizeGrids{};
  for (int i = 0; i < 2; ++i) {
    fontsLayout->addSpacing(10);
    fontsLayout->addWidget(typographySections_[i + 1]);
    auto* grid = sizeGrids[i] = new QGridLayout();
    grid->setHorizontalSpacing(12);
    grid->setVerticalSpacing(kRowSpacing);
    for (int column = 0; column < 3; ++column)
      grid->setColumnStretch(column, 1);
    fontsLayout->addLayout(grid);
  }
  const char* sizeNames[] = {"TypographyBodySize", "TypographyCodeSize", "TypographySourceSize",
                             "TypographyH1Size",   "TypographyH2Size",   "TypographyH3Size",
                             "TypographyH4Size",   "TypographyH5Size",   "TypographyH6Size"};
  for (int i = 0; i < 9; ++i) {
    auto* field = new QWidget(fontsCard);
    auto* fieldLayout = new QVBoxLayout(field);
    fieldLayout->setContentsMargins(0, 0, 0, 0);
    fieldLayout->setSpacing(6);
    sizeLabels_[i] = new QLabel(field);
    sizeLabels_[i]->setWordWrap(true);
    auto* combo = sizeCombos_[i] = new PreferencesComboBox(field);
    combo->setObjectName(QString::fromLatin1(sizeNames[i]));
    combo->addItem(QString(), 0);
    for (int px = 8; px <= 96; ++px)
      combo->addItem(QStringLiteral("%1 px").arg(px), px);
    combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    combo->setMinimumContentsLength(8);
    polishComboBox(combo, 10);
    fieldLayout->addWidget(sizeLabels_[i]);
    fieldLayout->addWidget(combo);
    sizeGrids[i < 3 ? 0 : 1]->addWidget(field, i < 3 ? 0 : (i - 3) / 3, i % 3, Qt::AlignTop);
  }
  fontsLayout->addSpacing(10);
  resetFontsButton_ = makeButton(fontsCard);
  resetFontsButton_->setObjectName(QStringLiteral("TypographyReset"));
  fontsLayout->addWidget(resetFontsButton_, 0, Qt::AlignLeft);
  cardColumn->addWidget(fontsCard);

  // --- Card 4: Content Width ---
  auto* contentWidthCard = makeCard(this);
  auto* contentWidthLayout = new QHBoxLayout(contentWidthCard);
  contentWidthLayout->setContentsMargins(kRowHorizontalMargin, kRowVerticalMargin, kRowHorizontalMargin,
                                         kRowVerticalMargin);
  contentWidthLayout->setSpacing(18);
  contentWidthLabel_ = makeSectionLabel(contentWidthCard);
  contentWidthCombo_ = new PreferencesComboBox(contentWidthCard);
  contentWidthCombo_->setObjectName(QStringLiteral("ContentWidth"));
  contentWidthCombo_->addItem(QString(), 0);
  contentWidthCombo_->addItem(QString(), 860);
  contentWidthCombo_->addItem(QString(), 1024);
  contentWidthCombo_->addItem(QString(), 1200);
  contentWidthCombo_->addItem(QString(), -1);
  contentWidthCombo_->setMinimumWidth(180);
  polishComboBox(contentWidthCombo_);
  contentWidthLayout->addWidget(contentWidthLabel_);
  contentWidthLayout->addStretch(1);
  contentWidthLayout->addWidget(contentWidthCombo_);
  cardColumn->addWidget(contentWidthCard);

  // --- Card 5: Status Bar ---
  auto* statusCard = makeCard(this);
  statusCard->setProperty("lastSettingsRow", true);
  auto* statusLayout = makeCardLayout(statusCard);
  statusBarLabel_ = makeSectionLabel(statusCard);
  showStatusBarCheck_ = new ToggleSwitch(statusCard);
  showStatusBarCheck_->setChecked(true);
  statusLayout->addWidget(statusBarLabel_);
  statusLayout->addSpacing(2);
  statusLayout->addWidget(showStatusBarCheck_);
  cardColumn->addWidget(statusCard);

  retranslateUi();
  loadTypography();
  for (auto* combo : familyCombos_)
    connect(combo, &QComboBox::currentIndexChanged, this, &PrefsAppearancePage::saveTypography);
  for (auto* combo : sizeCombos_)
    connect(combo, &QComboBox::currentIndexChanged, this, &PrefsAppearancePage::saveTypography);
  connect(resetFontsButton_, &QPushButton::clicked, this, [this] {
    TypographyOverrides{}.save();
    loadTypography();
    emit typographyChanged();
  });

  connect(themeCombo_, &QComboBox::currentIndexChanged, this, [this](int index) {
    const QString name = themeCombo_->itemData(index).toString();
    if (!name.isEmpty()) {
      currentThemeId_ = name.toLower();
      syncThemeCardSelection(currentThemeId_);
      emit themeRequested(name);
    }
  });
  connect(importThemeButton_, &QPushButton::clicked, this, &PrefsAppearancePage::importThemeRequested);
  connect(zoomCombo_, &QComboBox::currentIndexChanged, this, [this](int index) {
    if (index >= 0) {
      emit zoomPercentRequested(zoomCombo_->itemData(index).toInt());
    }
  });
  connect(resetZoomButton_, &QPushButton::clicked, this, [this] {
    setNumberComboValue(zoomCombo_, 100);
    emit zoomPercentRequested(100);
  });
  connect(fontSizeCombo_, &QComboBox::currentIndexChanged, this, [this](int index) {
    if (index >= 0) {
      emit fontSizePxRequested(fontSizeCombo_->itemData(index).toInt());
      updateThemeFontSamples();
    }
  });
  connect(contentWidthCombo_, &QComboBox::currentIndexChanged, this, [this](int index) {
    if (index >= 0) {
      emit contentWidthPxRequested(contentWidthCombo_->itemData(index).toInt());
    }
  });
  connect(showStatusBarCheck_, &QCheckBox::toggled, this, &PrefsAppearancePage::statusBarVisibleRequested);
}

void muffin::PrefsAppearancePage::retranslateUi() {
  themeLabel_->setText(tr("Theme"));
  zoomLabel_->setText(tr("Zoom"));
  resetZoomButton_->setText(tr("Reset"));
  fontSizeLabel_->setText(tr("Text Scale"));
  for (int i = 0; i < fontSizeCombo_->count(); ++i)
    fontSizeCombo_->setItemText(i, QStringLiteral("%1%").arg(fontSizeCombo_->itemData(i).toInt() * 100.0 / 16));
  typographyLabel_->setText(tr("Fonts and Typography"));
  typographySections_[0]->setText(tr("Fonts"));
  typographySections_[1]->setText(tr("Font sizes"));
  typographySections_[2]->setText(tr("Heading sizes"));
  typographyNote_->setText(tr(
      "Theme defaults are kept unless overridden. Sizes are logical pixels before text scale and zoom. Headings keep the theme's proportions unless set individually."));
  familyLabels_[0]->setText(tr("Body font"));
  familyLabels_[1]->setText(tr("Code font"));
  sizeLabels_[0]->setText(tr("Body size"));
  sizeLabels_[1]->setText(tr("Code size"));
  sizeLabels_[2]->setText(tr("Source editor size"));
  for (int i = 0; i < 6; ++i)
    sizeLabels_[i + 3]->setText(tr("Heading %1 size").arg(i + 1));
  //: Font dropdown sample. Add a short sample in this language's script; keep it compact. The English fallback is ABC 123.
  const auto fontSample = tr("ABC 123");
  for (auto* combo : familyCombos_) {
    combo->setItemText(0, tr("Theme Default"));
    static_cast<FontPreviewDelegate*>(combo->itemDelegate())->setSampleText(fontSample);
    combo->view()->viewport()->update();
  }
  for (int i = 0; i < 9; ++i)
    sizeCombos_[i]->setItemText(0, i == 2 ? tr("Follow code size") : tr("Theme Default"));
  resetFontsButton_->setText(tr("Restore theme fonts"));
  contentWidthLabel_->setText(tr("Content Width"));
  contentWidthCombo_->setItemText(0, tr("Theme Default"));
  contentWidthCombo_->setItemText(1, tr("Narrow (860 px)"));
  contentWidthCombo_->setItemText(2, tr("Comfortable (1024 px)"));
  contentWidthCombo_->setItemText(3, tr("Wide (1200 px)"));
  contentWidthCombo_->setItemText(4, tr("Full Width"));
  statusBarLabel_->setText(tr("Status Bar"));
  showStatusBarCheck_->setText(tr("Show status bar"));
  if (importThemeButton_) {
    importThemeButton_->setText(tr("Import Theme..."));
  }
  // Refresh dropdown labels from the stored (id, label) pairs — custom themes
  // carry their authored label, so this isn't a hard-coded lookup any more.
  for (int i = 0; i < themeCombo_->count() && i < themes_.size(); ++i) {
    themeCombo_->setItemText(i, themes_.at(i).second);
  }
}

void muffin::PrefsAppearancePage::setAvailableThemes(const QVector<QPair<QString, QString>>& themes) {
  const QString current = themeCombo_->currentData().toString();
  themes_ = themes;
  themeCombo_->blockSignals(true);
  themeCombo_->clear();
  for (const auto& entry : themes_) {
    themeCombo_->addItem(entry.second, entry.first); // text=label, data=id
  }
  polishComboBox(themeCombo_);
  const int index = themeCombo_->findData(current);
  if (index >= 0) {
    themeCombo_->setCurrentIndex(index);
  }
  themeCombo_->blockSignals(false);
  rebuildThemeCards();
}

void muffin::PrefsAppearancePage::setThemeDefinitions(const QVector<ThemeDefinition>& definitions) {
  themeDefinitions_ = definitions;
  rebuildThemeCards();
}

void muffin::PrefsAppearancePage::rebuildThemeCards() {
  if (!themeCardsLayout_ || !themeCardsHost_) {
    return;
  }
  for (QWidget* card : std::as_const(themeCards_)) {
    themeCardsLayout_->removeWidget(card);
    card->deleteLater();
  }
  themeCards_.clear();

  constexpr int kColumns = 4;
  int idx = 0;
  for (const auto& entry : std::as_const(themes_)) {
    ThemeDefinition def;
    bool found = false;
    for (const auto& candidate : std::as_const(themeDefinitions_)) {
      if (candidate.id.compare(entry.first, Qt::CaseInsensitive) == 0) {
        def = candidate;
        found = true;
        break;
      }
    }
    if (!found) {
      if (auto builtIn = ThemeDefinition::builtIn(entry.first)) {
        def = *builtIn;
        found = true;
      }
    }
    if (!found) {
      continue;
    }
    auto* card = new ThemePreviewCard(def, entry.second, themeCardsHost_);
    card->setAccentHint(previewTheme_.colors.accent);
    card->setSelected(entry.first.compare(currentThemeId_, Qt::CaseInsensitive) == 0);
    card->onSelected = [this](const QString& id) {
      currentThemeId_ = id.toLower();
      const int comboIdx = themeCombo_->findData(id);
      if (comboIdx >= 0) {
        themeCombo_->setCurrentIndex(comboIdx);
      } else {
        syncThemeCardSelection(currentThemeId_);
        emit themeRequested(id);
      }
    };
    themeCardsLayout_->addWidget(card, idx / kColumns, idx % kColumns, Qt::AlignLeft | Qt::AlignTop);
    themeCards_.append(card);
    ++idx;
  }
  for (int col = 0; col < kColumns; ++col) {
    themeCardsLayout_->setColumnStretch(col, col < qMin(kColumns, idx) ? 0 : 1);
  }
  themeCardsHost_->setVisible(!themeCards_.isEmpty());
}

void muffin::PrefsAppearancePage::syncThemeCardSelection(const QString& id) {
  for (QWidget* widget : std::as_const(themeCards_)) {
    if (auto* card = dynamic_cast<ThemePreviewCard*>(widget)) {
      card->setSelected(card->themeId().compare(id, Qt::CaseInsensitive) == 0);
    }
  }
}

void muffin::PrefsAppearancePage::setCurrentThemeName(const QString& name) {
  currentThemeId_ = name.toLower();
  const int index = themeCombo_->findData(currentThemeId_);
  if (index >= 0) {
    themeCombo_->blockSignals(true);
    themeCombo_->setCurrentIndex(index);
    themeCombo_->blockSignals(false);
  }
  syncThemeCardSelection(currentThemeId_);
}

void muffin::PrefsAppearancePage::setStatusBarVisible(bool visible) {
  showStatusBarCheck_->blockSignals(true);
  showStatusBarCheck_->setChecked(visible);
  showStatusBarCheck_->blockSignals(false);
}

void muffin::PrefsAppearancePage::setZoomPercent(int percent) {
  setNumberComboValue(zoomCombo_, percent);
}

void muffin::PrefsAppearancePage::setFontSizePx(int px) {
  setNumberComboValue(fontSizeCombo_, px);
  updateThemeFontSamples();
}

void muffin::PrefsAppearancePage::loadTypography() {
  const auto values = TypographyOverrides::load();
  const QString families[] = {values.bodyFamily, values.codeFamily};
  for (int i = 0; i < 2; ++i) {
    auto* combo = familyCombos_[i];
    const QSignalBlocker blocker(combo);
    int index = combo->findData(families[i]);
    if (index < 0) {
      // Keep a configured font visible when it is temporarily unavailable.
      addFontFamily(combo, families[i]);
      index = combo->count() - 1;
    }
    combo->setCurrentIndex(index);
  }
  for (int i = 0; i < 9; ++i) {
    auto* combo = sizeCombos_[i];
    const QSignalBlocker blocker(combo);
    const int size = i == 0   ? values.bodySize
                     : i == 1 ? values.codeSize
                     : i == 2 ? values.sourceSize
                              : values.headingSizes[i - 3];
    combo->setCurrentIndex(combo->findData(size));
  }
  updateThemeFontSamples();
}

void muffin::PrefsAppearancePage::saveTypography() {
  TypographyOverrides values;
  values.bodyFamily = familyCombos_[0]->currentData().toString();
  values.codeFamily = familyCombos_[1]->currentData().toString();
  values.bodySize = sizeCombos_[0]->currentData().toInt();
  values.codeSize = sizeCombos_[1]->currentData().toInt();
  values.sourceSize = sizeCombos_[2]->currentData().toInt();
  for (int i = 0; i < 6; ++i)
    values.headingSizes[i] = sizeCombos_[i + 3]->currentData().toInt();
  values.save();
  emit typographyChanged();
}

void muffin::PrefsAppearancePage::setPreviewTheme(const ThemeDefinition& definition) {
  previewTheme_ = definition;
  if (auto* toggle = dynamic_cast<ToggleSwitch*>(showStatusBarCheck_)) {
    toggle->setAccentColor(definition.colors.accent);
  }
  for (QWidget* widget : std::as_const(themeCards_)) {
    if (auto* card = dynamic_cast<ThemePreviewCard*>(widget)) {
      card->setAccentHint(definition.colors.accent);
    }
  }
  updateThemeFontSamples();
}

void muffin::PrefsAppearancePage::updateThemeFontSamples() {
  auto theme = RenderTheme::fromDefinition(previewTheme_, 100, fontSizeCombo_->currentData().toInt());
  theme.updateForViewport(680);
  familyCombos_[0]->setItemData(0, theme.paragraphFont(), Qt::FontRole);
  familyCombos_[1]->setItemData(0, theme.codeFont(), Qt::FontRole);
}

void muffin::PrefsAppearancePage::setContentWidthPx(int px) {
  setNumberComboValue(contentWidthCombo_, px);
}

void muffin::PrefsAppearancePage::addNumberItems(QComboBox* combo, const QVector<int>& values,
                                                 const QString& suffix) const {
  combo->clear();
  for (int value : values) {
    combo->addItem(QStringLiteral("%1%2").arg(value).arg(suffix), value);
  }
  polishComboBox(combo);
}

void muffin::PrefsAppearancePage::setNumberComboValue(QComboBox* combo, int value) {
  if (!combo) {
    return;
  }
  int index = combo->findData(value);
  if (index < 0) {
    index = combo->findData(100);
  }
  if (index < 0) {
    index = combo->findData(16);
  }
  combo->blockSignals(true);
  combo->setCurrentIndex(index < 0 ? 0 : index);
  combo->blockSignals(false);
}
