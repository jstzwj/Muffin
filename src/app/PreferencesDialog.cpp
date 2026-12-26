#include "app/PreferencesDialog.h"
#include "app/DwmPopupBorderFilter.h"

#include "theme/ChromeStyleSheet.h"

#include "app/LanguageManager.h"
#include "app/PrefsAppearancePage.h"
#include "app/PrefsEditorPage.h"
#include "app/PrefsFilesPage.h"
#include "app/PrefsImagePage.h"
#include "app/PrefsGeneralPage.h"
#include "app/PrefsMarkdownPage.h"
#include "app/PrefsExportPage.h"
#include "app/PrefsShortcutsPage.h"
#include "app/PrefsSearchPage.h"

#include <QEasingCurve>
#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPropertyAnimation>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QStackedWidget>
#include <QVBoxLayout>

namespace {
// Stable internal keys for the preferences categories, in the same order as the category list built
// in retranslateUi(). Persisted to QSettings so the dialog reopens on the last-viewed page instead
// of always landing on General. The translated labels can't be used as keys — they change with the
// UI language.
const QStringList kCategoryKeys = {
    QStringLiteral("general"),  QStringLiteral("appearance"), QStringLiteral("editor"),
    QStringLiteral("markdown"), QStringLiteral("image"),      QStringLiteral("files"),
    QStringLiteral("search"),   QStringLiteral("export"),     QStringLiteral("shortcuts"),
};
const QString kLastCategorySetting = QStringLiteral("preferences/lastCategory");
} // namespace

muffin::PreferencesDialog::PreferencesDialog(QWidget* parent) : QDialog(parent) {
  setModal(true);
  setMinimumSize(880, 620);
  resize(1040, 720);
  setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);
  // Default to the github theme; MainWindow re-themes via setThemeDefinition()
  // before exec() so the dialog matches the active theme.
  setThemeDefinition(ThemeDefinition::builtIn(QStringLiteral("github")).value());

  auto* rootLayout = new QHBoxLayout(this);
  rootLayout->setContentsMargins(0, 0, 0, 0);
  rootLayout->setSpacing(0);

  auto* sidebar = new QWidget(this);
  sidebar->setObjectName(QStringLiteral("preferencesSidebar"));
  auto* sidebarLayout = new QVBoxLayout(sidebar);
  sidebarLayout->setContentsMargins(10, 18, 10, 14);
  sidebarLayout->setSpacing(10);

  sidebarTitleLabel_ = new QLabel(sidebar);
  sidebarTitleLabel_->setObjectName(QStringLiteral("preferencesSidebarTitle"));
  sidebarLayout->addWidget(sidebarTitleLabel_);

  categoryList_ = new QListWidget(sidebar);
  categoryList_->setAccessibleName(tr("Categories"));
  categoryList_->setFocusPolicy(Qt::NoFocus);
  categoryList_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  sidebarLayout->addWidget(categoryList_, 1);
  categoryIndicator_ = new QWidget(categoryList_->viewport());
  categoryIndicator_->setObjectName(QStringLiteral("PreferencesCategoryIndicator"));
  categoryIndicator_->setAttribute(Qt::WA_TransparentForMouseEvents, true);
  categoryIndicator_->setFixedWidth(3);
  categoryIndicator_->hide();
  connect(categoryList_->verticalScrollBar(), &QScrollBar::valueChanged, this,
          [this] { syncCategoryIndicator(false); });
  rootLayout->addLayout(PreferencesPage::navigationColumn(sidebar));

  contentStack_ = new QStackedWidget(this);
  contentStack_->setStyleSheet(QStringLiteral("QStackedWidget { background:transparent; }"));
  rootLayout->addWidget(contentStack_, 1);

  // Page 0: General
  {
    auto* scroll = makeScrollArea();
    auto* generalPage = new PrefsGeneralPage(scroll);
    scroll->setWidget(generalPage);
    contentStack_->addWidget(scroll);
  }

  // Page 1: Appearance
  {
    auto* scroll = makeScrollArea();
    appearancePage_ = new PrefsAppearancePage(scroll);
    scroll->setWidget(appearancePage_);
    contentStack_->addWidget(scroll);
  }

  // Page 2: Editor
  {
    auto* scroll = makeScrollArea();
    editorPage_ = new PrefsEditorPage(scroll);
    scroll->setWidget(editorPage_);
    contentStack_->addWidget(scroll);
  }

  // Page 3: Markdown
  {
    auto* scroll = makeScrollArea();
    markdownPage_ = new PrefsMarkdownPage(scroll);
    scroll->setWidget(markdownPage_);
    contentStack_->addWidget(scroll);
  }

  // Page 4: Image
  {
    auto* scroll = makeScrollArea();
    imagePage_ = new PrefsImagePage(scroll);
    scroll->setWidget(imagePage_);
    contentStack_->addWidget(scroll);
  }

  // Page 5: Files
  {
    auto* scroll = makeScrollArea();
    filesPage_ = new PrefsFilesPage(scroll);
    scroll->setWidget(filesPage_);
    contentStack_->addWidget(scroll);
  }

  // Page 6: Search
  {
    auto* scroll = makeScrollArea();
    searchPage_ = new PrefsSearchPage(scroll);
    scroll->setWidget(searchPage_);
    contentStack_->addWidget(scroll);
  }

  // Export keeps its format list fixed while the options scroll independently.
  exportPage_ = new PrefsExportPage(contentStack_);
  contentStack_->addWidget(exportPage_);

  {
    auto* scroll = makeScrollArea();
    shortcutsPage_ = new PrefsShortcutsPage(scroll);
    scroll->setWidget(shortcutsPage_);
    contentStack_->addWidget(scroll);
  }

  connect(categoryList_, &QListWidget::currentRowChanged, contentStack_, &QStackedWidget::setCurrentIndex);
  connect(categoryList_, &QListWidget::currentRowChanged, this, [this](int) { syncCategoryIndicator(true); });
  // Remember the last-viewed category so the dialog reopens on it next time. retranslateUi sets the
  // row with signals blocked, so this only fires on genuine user navigation.
  connect(categoryList_, &QListWidget::currentRowChanged, this, [](int row) {
    if (row >= 0 && row < kCategoryKeys.size()) {
      QSettings().setValue(kLastCategorySetting, kCategoryKeys.at(row));
    }
  });

  // Forward page signals
  connect(filesPage_, &PrefsFilesPage::clearRecentFilesRequested, this, &PreferencesDialog::clearRecentFilesRequested);
  connect(filesPage_, &PrefsFilesPage::outlineFoldableChanged, this, &PreferencesDialog::outlineFoldableChanged);
  connect(filesPage_, &PrefsFilesPage::restoreDraftsRequested, this, &PreferencesDialog::restoreDraftsRequested);
  connect(editorPage_, &PrefsEditorPage::disableTypewriterFocusRequested, this,
          &PreferencesDialog::disableTypewriterFocusRequested);
  connect(editorPage_, &PrefsEditorPage::lockEditingSettingsChanged, this,
          &PreferencesDialog::lockEditingSettingsChanged);
  connect(editorPage_, &PrefsEditorPage::blockHandlesChanged, this, &PreferencesDialog::blockHandlesChanged);
  connect(appearancePage_, &PrefsAppearancePage::themeRequested, this, &PreferencesDialog::themeRequested);
  connect(appearancePage_, &PrefsAppearancePage::importThemeRequested, this, &PreferencesDialog::importThemeRequested);
  connect(appearancePage_, &PrefsAppearancePage::statusBarVisibleRequested, this,
          &PreferencesDialog::statusBarVisibleRequested);
  connect(appearancePage_, &PrefsAppearancePage::zoomPercentRequested, this, &PreferencesDialog::zoomPercentRequested);
  connect(appearancePage_, &PrefsAppearancePage::fontSizePxRequested, this, &PreferencesDialog::fontSizePxRequested);
  connect(appearancePage_, &PrefsAppearancePage::typographyChanged, this, &PreferencesDialog::typographyChanged);
  connect(appearancePage_, &PrefsAppearancePage::contentWidthPxRequested, this,
          &PreferencesDialog::contentWidthPxRequested);

  retranslateUi();
}

void muffin::PreferencesDialog::setAvailableThemes(const QVector<QPair<QString, QString>>& themes) {
  if (appearancePage_) {
    appearancePage_->setAvailableThemes(themes);
  }
}

void muffin::PreferencesDialog::setThemeDefinitions(const QVector<ThemeDefinition>& definitions) {
  if (appearancePage_) {
    appearancePage_->setThemeDefinitions(definitions);
  }
}

void muffin::PreferencesDialog::setCurrentThemeName(const QString& name) {
  if (appearancePage_) {
    appearancePage_->setCurrentThemeName(name);
  }
}

void muffin::PreferencesDialog::setThemeDefinition(const ThemeDefinition& definition) {
  themeDefinition_ = definition;
  if (appearancePage_)
    appearancePage_->setPreviewTheme(definition);
  setPalette(dialogPalette(themeDefinition_));
  setStyleSheet(dialogStyleSheet(themeDefinition_));
  if (categoryIndicator_) {
    const QColor accent =
        themeDefinition_.colors.accent.isValid() ? themeDefinition_.colors.accent : themeDefinition_.colors.link;
    categoryIndicator_->setStyleSheet(
        QStringLiteral("background:%1; border-radius:1.5px;").arg(accent.name(QColor::HexRgb)));
  }
  DwmPopupBorderFilter::applyNativeTitleBarTheme(this, themeDefinition_.colors.canvas,
                                                 themeDefinition_.colors.chromeText, themeDefinition_.colors.isDark);
}

void muffin::PreferencesDialog::setStatusBarVisible(bool visible) {
  if (appearancePage_) {
    appearancePage_->setStatusBarVisible(visible);
  }
}

void muffin::PreferencesDialog::setZoomPercent(int percent) {
  if (appearancePage_) {
    appearancePage_->setZoomPercent(percent);
  }
}

void muffin::PreferencesDialog::setFontSizePx(int px) {
  if (appearancePage_) {
    appearancePage_->setFontSizePx(px);
  }
}

void muffin::PreferencesDialog::setContentWidthPx(int px) {
  if (appearancePage_) {
    appearancePage_->setContentWidthPx(px);
  }
}

void muffin::PreferencesDialog::changeEvent(QEvent* event) {
  if (event->type() == QEvent::LanguageChange) {
    retranslateUi();
  }
  QDialog::changeEvent(event);
}

void muffin::PreferencesDialog::showEvent(QShowEvent* event) {
  QDialog::showEvent(event);
  syncCategoryIndicator(false);
  DwmPopupBorderFilter::applyNativeTitleBarTheme(this, themeDefinition_.colors.canvas,
                                                 themeDefinition_.colors.chromeText, themeDefinition_.colors.isDark);
}

void muffin::PreferencesDialog::syncCategoryIndicator(bool animate) {
  if (!categoryList_ || !categoryIndicator_) {
    return;
  }
  const int row = categoryList_->currentRow();
  if (row < 0 || row >= categoryList_->count()) {
    categoryIndicator_->hide();
    return;
  }
  const QRect itemRect = categoryList_->visualItemRect(categoryList_->item(row));
  if (itemRect.isEmpty()) {
    categoryIndicator_->hide();
    return;
  }
  const int barHeight = qMax(14, itemRect.height() - 14);
  const QRect target(itemRect.left() + 2, itemRect.center().y() - barHeight / 2, 3, barHeight);
  constexpr auto kAnimProp = "muffinIndicatorAnim";
  if (auto* prev = categoryIndicator_->property(kAnimProp).value<QPropertyAnimation*>()) {
    prev->stop();
    prev->deleteLater();
    categoryIndicator_->setProperty(kAnimProp, QVariant());
  }
  const bool motion = animate && isVisible() && categoryIndicator_->isVisible() &&
                      !QSettings().value(QStringLiteral("appearance/reducedMotion"), false).toBool();
  categoryIndicator_->show();
  categoryIndicator_->raise();
  if (!motion) {
    categoryIndicator_->setGeometry(target);
    return;
  }
  auto* anim = new QPropertyAnimation(categoryIndicator_, "geometry", categoryIndicator_);
  anim->setDuration(180);
  anim->setEasingCurve(QEasingCurve::OutCubic);
  anim->setStartValue(categoryIndicator_->geometry());
  anim->setEndValue(target);
  categoryIndicator_->setProperty(kAnimProp, QVariant::fromValue(anim));
  connect(anim, &QPropertyAnimation::finished, categoryIndicator_, [this, anim] {
    if (categoryIndicator_ && categoryIndicator_->property(kAnimProp).value<QPropertyAnimation*>() == anim) {
      categoryIndicator_->setProperty(kAnimProp, QVariant());
    }
    anim->deleteLater();
  });
  anim->start();
}

void muffin::PreferencesDialog::retranslateUi() {
  setWindowTitle(tr("Preferences"));
  if (sidebarTitleLabel_) {
    sidebarTitleLabel_->setText(tr("Preferences"));
  }

  const QStringList categories = {
      tr("General"), tr("Appearance"), tr("Editor"), QStringLiteral("Markdown"), tr("Image"),
      tr("Files"),   tr("Search"),     tr("Export"), tr("Keyboard Shortcuts"),
  };

  int currentRow = categoryList_->currentRow();
  if (currentRow < 0 || currentRow >= categories.size()) {
    // First construction (the list was empty): reopen the last-viewed category instead of always
    // landing on General. On a live retranslate (language change) currentRow is already valid and is
    // preserved by the branch above, so we only restore on the initial build.
    const QString savedKey = QSettings().value(kLastCategorySetting).toString();
    const int restored = kCategoryKeys.indexOf(savedKey);
    currentRow =
        (restored >= 0 && restored < categories.size()) ? restored : kCategoryKeys.indexOf(QStringLiteral("export"));
  }

  categoryList_->blockSignals(true);
  categoryList_->clear();
  categoryList_->addItems(categories);
  categoryList_->ensurePolished();
  auto* sidebar = categoryList_->parentWidget();
  const auto margins = sidebar->layout()->contentsMargins();
  const int textWidth = qMax(sidebarTitleLabel_->sizeHint().width(), categoryList_->sizeHintForColumn(0));
  sidebar->setFixedWidth(qBound(156, textWidth + margins.left() + margins.right() + 16, 236));
  categoryList_->setCurrentRow(currentRow);
  categoryList_->blockSignals(false);
  contentStack_->setCurrentIndex(currentRow);
  syncCategoryIndicator(false);

  // Retranslate page title labels
  for (int i = 0; i < pageTitleLabels_.size() && i < categories.size(); ++i) {
    pageTitleLabels_[i]->setText(categories[i]);
  }
  for (QLabel* label : placeholderLabels_) {
    label->setText(tr("No settings available."));
  }

  // Forward retranslateUi to each page
  if (filesPage_) {
    filesPage_->retranslateUi();
  }
  if (editorPage_) {
    editorPage_->retranslateUi();
  }
  if (imagePage_) {
    imagePage_->retranslateUi();
  }
  if (markdownPage_) {
    markdownPage_->retranslateUi();
  }
  if (exportPage_) {
    exportPage_->retranslateUi();
  }
  if (appearancePage_) {
    appearancePage_->retranslateUi();
  }
  if (shortcutsPage_) {
    shortcutsPage_->retranslateUi();
  }
  if (searchPage_) {
    searchPage_->retranslateUi();
  }
  // General page handles its own retranslation via LanguageManager
}

QScrollArea* muffin::PreferencesDialog::makeScrollArea() {
  return new PreferencesScrollArea(contentStack_);
}

QWidget* muffin::PreferencesDialog::makePage(QWidget* parent) {
  auto* scroll = new PreferencesScrollArea(parent);

  auto* page = new QWidget(scroll);
  page->setObjectName(QStringLiteral("preferencesPage"));
  page->setAttribute(Qt::WA_StyledBackground);
  auto* layout = new QVBoxLayout(page);
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(14);

  auto* title = new QLabel(page);
  title->setObjectName(QStringLiteral("preferencesPageTitle"));
  layout->addWidget(title);
  pageTitleLabels_.append(title);

  scroll->setWidget(page);
  contentStack_->addWidget(scroll);
  return page;
}

void muffin::PreferencesDialog::addPlaceholderPage() {
  auto* page = makePage(contentStack_);
  auto* layout = qobject_cast<QVBoxLayout*>(page->layout());
  auto* label = new QLabel(page);
  label->setObjectName(QStringLiteral("preferencesPlaceholder"));
  label->setMinimumHeight(80);
  label->setAlignment(Qt::AlignLeft | Qt::AlignTop);
  layout->addWidget(label);
  layout->addStretch(1);
  placeholderLabels_.append(label);
}
