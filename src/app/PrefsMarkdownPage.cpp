#include "app/PrefsMarkdownPage.h"
#include "editor/ProseSpacing.h"

#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

muffin::PrefsMarkdownPage::PrefsMarkdownPage(QWidget* parent) : PreferencesPage(parent) {
  auto* cardColumn = makeSettingsGroup();

  // --- Card 1: Markdown Syntax Preferences ---
  auto* syntaxCard = makeCard(this);
  auto* syntaxLayout = makeCardLayout(syntaxCard);

  auto* syntaxHeaderRow = new QHBoxLayout();
  syntaxLabel_ = makeSectionLabel(syntaxCard);
  syntaxHeaderRow->addWidget(syntaxLabel_);
  syntaxHeaderRow->addStretch(1);

  strictModeCheck_ = new QCheckBox(syntaxCard);
  breakOnSingleNewlineCheck_ = new QCheckBox(syntaxCard);
  breakOnSingleNewlineCheck_->setChecked(true);

  auto* headingRow = new QHBoxLayout();
  headingRow->setSpacing(16);
  headingStyleLabel_ = new QLabel(syntaxCard);
  headingStyleCombo_ = new QComboBox(syntaxCard);
  headingStyleCombo_->setMinimumWidth(180);
  headingRow->addWidget(headingStyleLabel_);
  headingRow->addStretch(1);
  headingRow->addWidget(headingStyleCombo_);

  auto* ulRow = new QHBoxLayout();
  ulRow->setSpacing(16);
  unorderedListLabel_ = new QLabel(syntaxCard);
  unorderedListCombo_ = new QComboBox(syntaxCard);
  unorderedListCombo_->setMinimumWidth(180);
  ulRow->addWidget(unorderedListLabel_);
  ulRow->addStretch(1);
  ulRow->addWidget(unorderedListCombo_);

  auto* olRow = new QHBoxLayout();
  olRow->setSpacing(16);
  orderedListLabel_ = new QLabel(syntaxCard);
  orderedListCombo_ = new QComboBox(syntaxCard);
  orderedListCombo_->setMinimumWidth(180);
  olRow->addWidget(orderedListLabel_);
  olRow->addStretch(1);
  olRow->addWidget(orderedListCombo_);

  syntaxLayout->addLayout(syntaxHeaderRow);
  syntaxLayout->addWidget(strictModeCheck_);
  syntaxLayout->addWidget(breakOnSingleNewlineCheck_);
  syntaxLayout->addSpacing(4);
  syntaxLayout->addLayout(headingRow);
  syntaxLayout->addLayout(ulRow);
  syntaxLayout->addLayout(olRow);
  cardColumn->addWidget(syntaxCard);

  // --- Card 2: Extended Syntax ---
  auto* extCard = makeCard(this);
  auto* extLayout = makeCardLayout(extCard);

  extSyntaxLabel_ = makeSectionLabel(extCard);

  tablesCheck_ = new QCheckBox(extCard);
  autoLinkCheck_ = new QCheckBox(extCard);
  autoLinkCheck_->setChecked(true);
  inlineMathCheck_ = new QCheckBox(extCard);
  inlineMathCheck_->setChecked(true);
  relaxedInlineMathCheck_ = new QCheckBox(extCard);
  relaxedInlineMathCheck_->setChecked(true);
  subscriptCheck_ = new QCheckBox(extCard);
  superscriptCheck_ = new QCheckBox(extCard);
  highlightCheck_ = new QCheckBox(extCard);
  renderEmojiCheck_ = new QCheckBox(extCard);
  renderEmojiCheck_->setChecked(true);
  alertBoxCheck_ = new QCheckBox(extCard);
  alertBoxCheck_->setChecked(true);
  diagramsCheck_ = new QCheckBox(extCard);
  diagramsCheck_->setChecked(true);

  auto* diagramRow = new QHBoxLayout();
  diagramRow->setSpacing(10);
  diagramRow->addWidget(diagramsCheck_);
  diagramOptionsButton_ = makeButton(extCard);
  diagramRow->addWidget(diagramOptionsButton_);
  diagramRow->addStretch(1);

  extLayout->addWidget(extSyntaxLabel_);
  extLayout->addSpacing(2);
  extLayout->addWidget(tablesCheck_);
  extLayout->addWidget(autoLinkCheck_);
  extLayout->addWidget(inlineMathCheck_);
  auto* relaxedMathRow = new QHBoxLayout();
  relaxedMathRow->addSpacing(28);
  relaxedMathRow->addWidget(relaxedInlineMathCheck_);
  relaxedMathRow->addStretch(1);
  extLayout->addLayout(relaxedMathRow);
  extLayout->addWidget(subscriptCheck_);
  extLayout->addWidget(superscriptCheck_);
  extLayout->addWidget(highlightCheck_);
  extLayout->addWidget(renderEmojiCheck_);
  extLayout->addWidget(alertBoxCheck_);
  extLayout->addLayout(diagramRow);
  cardColumn->addWidget(extCard);

  // --- Card 3: Smart Punctuation ---
  auto* punctCard = makeCard(this);
  auto* punctLayout = makeCardLayout(punctCard);

  auto* punctHeaderRow = new QHBoxLayout();
  smartPunctLabel_ = makeSectionLabel(punctCard);
  punctHeaderRow->addWidget(smartPunctLabel_);
  punctHeaderRow->addStretch(1);

  auto* convertRow = new QHBoxLayout();
  convertRow->setSpacing(16);
  convertOnInputLabel_ = new QLabel(punctCard);
  convertOnInputCombo_ = new QComboBox(punctCard);
  convertOnInputCombo_->setMinimumWidth(260);
  convertRow->addWidget(convertOnInputLabel_);
  convertRow->addStretch(1);
  convertRow->addWidget(convertOnInputCombo_);

  smartQuotesCheck_ = new QCheckBox(punctCard);
  auto* quotesRow = new QHBoxLayout();
  quotesRow->setSpacing(10);
  quotesRow->addSpacing(28); // indent under checkbox
  singleQuoteCombo_ = new QComboBox(punctCard);
  singleQuoteCombo_->setMinimumWidth(100);
  doubleQuoteCombo_ = new QComboBox(punctCard);
  doubleQuoteCombo_->setMinimumWidth(100);
  quotesRow->addWidget(singleQuoteCombo_);
  quotesRow->addWidget(doubleQuoteCombo_);
  quotesRow->addStretch(1);

  smartDashesCheck_ = new QCheckBox(punctCard);
  convertOnRenderingCheck_ = new QCheckBox(punctCard);
  remapUnicodeCheck_ = new QCheckBox(punctCard);

  punctLayout->addLayout(punctHeaderRow);
  punctLayout->addLayout(convertRow);
  punctLayout->addWidget(smartQuotesCheck_);
  punctLayout->addLayout(quotesRow);
  punctLayout->addWidget(smartDashesCheck_);
  punctLayout->addWidget(convertOnRenderingCheck_);
  punctLayout->addWidget(remapUnicodeCheck_);
  cardColumn->addWidget(punctCard);

  // --- Card 4: Chinese Text Spacing ---
  auto* spacingCard = makeCard(this);
  auto* spacingLayout = makeCardLayout(spacingCard);
  spacingLabel_ = makeSectionLabel(spacingCard);
  spaceEnglishCheck_ = new QCheckBox(spacingCard);
  spaceDigitsCheck_ = new QCheckBox(spacingCard);
  spacingLayout->addWidget(spacingLabel_);
  spacingLayout->addWidget(spaceEnglishCheck_);
  spacingLayout->addWidget(spaceDigitsCheck_);
  cardColumn->addWidget(spacingCard);

  // --- Card 5: Code Blocks ---
  auto* codeCard = makeCard(this);
  codeCard->setProperty("lastSettingsRow", true);
  auto* codeLayout = makeCardLayout(codeCard);

  codeBlockLabel_ = makeSectionLabel(codeCard);
  showLineNumbersCheck_ = new QCheckBox(codeCard);
  codeBlockWrapCheck_ = new QCheckBox(codeCard);
  codeBlockWrapCheck_->setChecked(true);

  auto* indentRow = new QHBoxLayout();
  indentRow->setSpacing(16);
  codeIndentLabel_ = new QLabel(codeCard);
  codeIndentCombo_ = new QComboBox(codeCard);
  codeIndentCombo_->setMinimumWidth(120);
  indentRow->addWidget(codeIndentLabel_);
  indentRow->addStretch(1);
  indentRow->addWidget(codeIndentCombo_);

  auto* langRow = new QHBoxLayout();
  langRow->setSpacing(16);
  defaultLangLabel_ = new QLabel(codeCard);
  defaultLangCombo_ = new QComboBox(codeCard);
  defaultLangCombo_->setMinimumWidth(180);
  langRow->addWidget(defaultLangLabel_);
  langRow->addStretch(1);
  langRow->addWidget(defaultLangCombo_);

  auto* autoLangRow = new QHBoxLayout();
  autoLangRow->setSpacing(16);
  autoLangLabel_ = new QLabel(codeCard);
  autoLangCombo_ = new QComboBox(codeCard);
  autoLangCombo_->setMinimumWidth(260);
  autoLangRow->addWidget(autoLangLabel_);
  autoLangRow->addStretch(1);
  autoLangRow->addWidget(autoLangCombo_);

  codeLayout->addWidget(codeBlockLabel_);
  codeLayout->addSpacing(2);
  codeLayout->addWidget(showLineNumbersCheck_);
  codeLayout->addWidget(codeBlockWrapCheck_);
  codeLayout->addLayout(indentRow);
  codeLayout->addLayout(langRow);
  codeLayout->addLayout(autoLangRow);
  cardColumn->addWidget(codeCard);

  retranslateUi();
  loadSettings();

  // Wire persistence
  wireBoolSetting(strictModeCheck_, QStringLiteral("markdown/strictMode"));
  wireBoolSetting(breakOnSingleNewlineCheck_, QStringLiteral("markdown/breakOnSingleNewline"));
  wireComboIndexSetting(headingStyleCombo_, QStringLiteral("markdown/headingStyle"));
  wireComboIndexSetting(unorderedListCombo_, QStringLiteral("markdown/unorderedList"));
  wireComboIndexSetting(orderedListCombo_, QStringLiteral("markdown/orderedList"));
  wireBoolSetting(tablesCheck_, QStringLiteral("markdown/tables"));
  wireBoolSetting(autoLinkCheck_, QStringLiteral("markdown/autoLink"));
  wireBoolSetting(inlineMathCheck_, QStringLiteral("markdown/inlineMath"));
  wireBoolSetting(relaxedInlineMathCheck_, QStringLiteral("markdown/relaxedInlineMath"));
  connect(inlineMathCheck_, &QCheckBox::toggled, relaxedInlineMathCheck_, &QWidget::setEnabled);
  wireBoolSetting(subscriptCheck_, QStringLiteral("markdown/subscript"));
  wireBoolSetting(superscriptCheck_, QStringLiteral("markdown/superscript"));
  wireBoolSetting(highlightCheck_, QStringLiteral("markdown/highlight"));
  wireBoolSetting(renderEmojiCheck_, QStringLiteral("markdown/renderEmoji"));
  wireBoolSetting(alertBoxCheck_, QStringLiteral("markdown/alertBox"));
  wireBoolSetting(diagramsCheck_, QStringLiteral("markdown/diagrams"));
  wireComboIndexSetting(convertOnInputCombo_, QStringLiteral("markdown/convertOnInput"));
  wireBoolSetting(smartQuotesCheck_, QStringLiteral("markdown/smartQuotes"));
  wireComboIndexSetting(singleQuoteCombo_, QStringLiteral("markdown/singleQuoteStyle"));
  wireComboIndexSetting(doubleQuoteCombo_, QStringLiteral("markdown/doubleQuoteStyle"));
  wireBoolSetting(smartDashesCheck_, QStringLiteral("markdown/smartDashes"));
  wireBoolSetting(spaceEnglishCheck_, QLatin1String(prose_spacing::kEnglish));
  wireBoolSetting(spaceDigitsCheck_, QLatin1String(prose_spacing::kDigits));
  wireBoolSetting(convertOnRenderingCheck_, QStringLiteral("markdown/convertOnRendering"));
  // Convert on Input / Convert on Rendering are mutually exclusive conversion timings.
  connect(convertOnRenderingCheck_, &QCheckBox::toggled, this, [this](bool on) {
    convertOnInputCombo_->setEnabled(!on);
    if (on && convertOnInputCombo_->currentIndex() != 0) {
      convertOnInputCombo_->setCurrentIndex(0); // zeroes markdown/convertOnInput via its wire
    }
  });
  wireBoolSetting(remapUnicodeCheck_, QStringLiteral("markdown/remapUnicode"));
  wireBoolSetting(showLineNumbersCheck_, QStringLiteral("markdown/showLineNumbers"));
  wireBoolSetting(codeBlockWrapCheck_, QStringLiteral("markdown/codeBlockWrap"));
  wireComboIndexSetting(codeIndentCombo_, QStringLiteral("markdown/codeIndent"));
  wireComboIndexSetting(defaultLangCombo_, QStringLiteral("markdown/defaultCodeLang"));
  wireComboIndexSetting(autoLangCombo_, QStringLiteral("markdown/autoCodeLang"));

  // Per-diagram options are not exposed yet; the main diagrams toggle is functional.
  if (diagramOptionsButton_) {
    diagramOptionsButton_->setEnabled(false);
  }
}

void muffin::PrefsMarkdownPage::retranslateUi() {
  // Card 1: Syntax Preferences
  syntaxLabel_->setText(tr("Markdown Syntax Preferences"));
  strictModeCheck_->setText(tr("Strict Mode"));
  strictModeCheck_->setToolTip(tr("Treat strikethrough and task-list markers as plain text. "
                                  "Configure tables and other extensions under Markdown Extended Syntax."));
  breakOnSingleNewlineCheck_->setText(tr("Break on Single Newline"));
  breakOnSingleNewlineCheck_->setToolTip(
      tr("Render a single line break as a new line. "
         "Turn off for strict CommonMark, which joins soft-wrapped lines into one paragraph."));
  headingStyleLabel_->setText(tr("Heading Style"));
  rebuildCombo(headingStyleCombo_, {QStringLiteral("atx (#)"), QStringLiteral("setext (===)")});
  unorderedListLabel_->setText(tr("Unordered List"));
  rebuildCombo(unorderedListCombo_, {QStringLiteral("-"), QStringLiteral("*"), QStringLiteral("+")});
  orderedListLabel_->setText(tr("Ordered List"));
  rebuildCombo(orderedListCombo_, {tr("1. ... 2. ... 3. ..."), tr("1. ... 1. ... 1. ...")});

  // Card 2: Extended Syntax
  extSyntaxLabel_->setText(tr("Markdown Extended Syntax"));
  tablesCheck_->setText(tr("Pipe Tables"));
  autoLinkCheck_->setText(tr("Auto Recognize Links"));
  inlineMathCheck_->setText(tr("Inline Formula") + QStringLiteral(" ($\\LaTeX$)"));
  relaxedInlineMathCheck_->setText(tr("Allow Spaces Inside Formula Delimiters") + QStringLiteral(" ($ x $)"));
  relaxedInlineMathCheck_->setToolTip(
      tr("Accept spaces or tabs next to inline formula delimiters. Turn this off for Pandoc-style "
         "parsing that avoids ambiguous currency text."));
  subscriptCheck_->setText(tr("Subscript") + QStringLiteral(" (H~2~O)"));
  superscriptCheck_->setText(tr("Superscript") + QStringLiteral(" (X^2^)"));
  highlightCheck_->setText(tr("Highlight") + QStringLiteral(" (==key==)"));
  renderEmojiCheck_->setText(tr("Render Emoji Shortcodes") + QStringLiteral(" (:smile:)"));
  renderEmojiCheck_->setToolTip(
      tr("Convert GitHub-style shortcodes like :smile: and :heart: into emoji glyphs when rendering. "
         "Turn off to keep the literal :shortcode: text (e.g. for technical documentation)."));
  alertBoxCheck_->setText(tr("Github Style Alert Box"));
  diagramsCheck_->setText(tr("Mermaid Diagrams"));
  diagramOptionsButton_->setText(tr("Diagram Options"));

  // Card 3: Smart Punctuation
  smartPunctLabel_->setText(tr("Smart Punctuation"));
  convertOnInputLabel_->setText(tr("Convert on Input"));
  rebuildCombo(convertOnInputCombo_, {tr("No conversion"), tr("When typing"), tr("Always")});
  smartQuotesCheck_->setText(tr("Smart Quotes"));
  rebuildCombo(singleQuoteCombo_, {QString::fromUtf8("\xe2\x80\x98"
                                                     "abc"
                                                     "\xe2\x80\x99"),
                                   QStringLiteral("'abc'")});
  rebuildCombo(doubleQuoteCombo_, {QString::fromUtf8("\xe2\x80\x9c"
                                                     "abc"
                                                     "\xe2\x80\x9d"),
                                   QStringLiteral("\"abc\"")});
  smartDashesCheck_->setText(tr("Smart Dashes"));
  convertOnRenderingCheck_->setText(tr("Convert on Rendering"));
  remapUnicodeCheck_->setText(tr("Remap Unicode Punctuation on Parse"));

  // Card 4: Chinese Text Spacing
  spacingLabel_->setText(tr("Chinese Text Spacing"));
  spaceEnglishCheck_->setText(tr("Automatically insert spaces between Chinese and English"));
  spaceDigitsCheck_->setText(tr("Automatically insert spaces between Chinese and numbers"));

  // Card 5: Code Blocks
  codeBlockLabel_->setText(tr("Code Blocks"));
  showLineNumbersCheck_->setText(tr("Show Line Numbers"));
  codeBlockWrapCheck_->setText(tr("Code Blocks Auto Wrap"));
  codeIndentLabel_->setText(tr("Code Indent"));
  rebuildCombo(codeIndentCombo_, {QStringLiteral("2"), QStringLiteral("4"), QStringLiteral("8")});
  defaultLangLabel_->setText(tr("Default Code Block Language"));
  rebuildCombo(defaultLangCombo_, {tr("(empty)"), QStringLiteral("cpp"), QStringLiteral("python"),
                                   QStringLiteral("javascript"), QStringLiteral("java")});
  autoLangLabel_->setText(tr("Automatically add code block language"));
  rebuildCombo(autoLangCombo_, {tr("When inserting code blocks via Markdown code"), tr("Always"), tr("Never")});
}

void muffin::PrefsMarkdownPage::loadSettings() {
  loadCheck(strictModeCheck_, QStringLiteral("markdown/strictMode"), false);
  loadCheck(breakOnSingleNewlineCheck_, QStringLiteral("markdown/breakOnSingleNewline"), true);
  loadComboIndex(headingStyleCombo_, QStringLiteral("markdown/headingStyle"), 0);
  loadComboIndex(unorderedListCombo_, QStringLiteral("markdown/unorderedList"), 0);
  loadComboIndex(orderedListCombo_, QStringLiteral("markdown/orderedList"), 0);
  loadCheck(tablesCheck_, QStringLiteral("markdown/tables"), true);
  loadCheck(autoLinkCheck_, QStringLiteral("markdown/autoLink"), true);
  loadCheck(inlineMathCheck_, QStringLiteral("markdown/inlineMath"), true);
  loadCheck(relaxedInlineMathCheck_, QStringLiteral("markdown/relaxedInlineMath"), true);
  relaxedInlineMathCheck_->setEnabled(inlineMathCheck_->isChecked());
  loadCheck(subscriptCheck_, QStringLiteral("markdown/subscript"), false);
  loadCheck(superscriptCheck_, QStringLiteral("markdown/superscript"), false);
  loadCheck(highlightCheck_, QStringLiteral("markdown/highlight"), false);
  loadCheck(renderEmojiCheck_, QStringLiteral("markdown/renderEmoji"), true);
  loadCheck(alertBoxCheck_, QStringLiteral("markdown/alertBox"), true);
  loadCheck(diagramsCheck_, QStringLiteral("markdown/diagrams"), true);
  loadComboIndex(convertOnInputCombo_, QStringLiteral("markdown/convertOnInput"), 0);
  loadCheck(smartQuotesCheck_, QStringLiteral("markdown/smartQuotes"), false);
  loadComboIndex(singleQuoteCombo_, QStringLiteral("markdown/singleQuoteStyle"), 0);
  loadComboIndex(doubleQuoteCombo_, QStringLiteral("markdown/doubleQuoteStyle"), 0);
  loadCheck(smartDashesCheck_, QStringLiteral("markdown/smartDashes"), false);
  loadCheck(spaceEnglishCheck_, QLatin1String(prose_spacing::kEnglish), false);
  loadCheck(spaceDigitsCheck_, QLatin1String(prose_spacing::kDigits), false);
  loadCheck(convertOnRenderingCheck_, QStringLiteral("markdown/convertOnRendering"), false);
  convertOnInputCombo_->setEnabled(!convertOnRenderingCheck_->isChecked());
  loadCheck(remapUnicodeCheck_, QStringLiteral("markdown/remapUnicode"), false);
  loadCheck(showLineNumbersCheck_, QStringLiteral("markdown/showLineNumbers"), false);
  loadCheck(codeBlockWrapCheck_, QStringLiteral("markdown/codeBlockWrap"), true);
  loadComboIndex(codeIndentCombo_, QStringLiteral("markdown/codeIndent"), 1);
  loadComboIndex(defaultLangCombo_, QStringLiteral("markdown/defaultCodeLang"), 0);
  loadComboIndex(autoLangCombo_, QStringLiteral("markdown/autoCodeLang"), 0);
}
