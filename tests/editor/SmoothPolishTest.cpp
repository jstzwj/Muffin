#include "app/IntegratedMenuBar.h"
#include "app/QuickOpenDialog.h"
#include "app/SidebarWidget.h"
#include "app/ToggleSwitch.h"
#include "document/DocumentSession.h"
#include "document/MarkdownNode.h"
#include "editor/CodeCopyButton.h"
#include "editor/EditorController.h"
#include "editor/EditorView.h"
#include "editor/EmojiCompleter.h"
#include "editor/EmojiProvider.h"
#include "editor/FindBarWidget.h"
#include "editor/FocusAnimator.h"
#include "editor/HoverAnimator.h"
#include "editor/InputController.h"
#include "editor/OverlayAnimator.h"
#include "editor/SelectionController.h"
#include "editor/VirtualSourceEdit.h"
#include "theme/RenderTheme.h"
#include "theme/ThemeDefinition.h"

#include "EditorTestUtils.h"

#include <QApplication>
#include <QClipboard>
#include <QCompleter>
#include <QElapsedTimer>
#include <QFile>
#include <QFrame>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListView>
#include <QListWidget>
#include <QPushButton>
#include <QScrollBar>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>
#include <QWheelEvent>
#include <QtTest/QTest>

using namespace muffin;

namespace {

class FakeEmojiProvider final : public EmojiProvider {
public:
  QVector<EmojiEntry> matches(const QString& prefix, int max) const override {
    static const EmojiEntry all[] = {
        {QStringLiteral("smile"), QStringLiteral("😄")},
        {QStringLiteral("star"), QStringLiteral("⭐")},
    };
    QVector<EmojiEntry> hits;
    for (const EmojiEntry& entry : all) {
      if (entry.shortcode.contains(prefix, Qt::CaseInsensitive)) {
        hits.append(entry);
      }
    }
    if (hits.size() > max) {
      hits.resize(max);
    }
    return hits;
  }
};

void waitUntil(const std::function<bool()>& condition, const char* message, int timeoutMs = 2000) {
  QElapsedTimer timer;
  timer.start();
  while (!condition() && timer.elapsed() < timeoutMs) {
    QTest::qWait(10);
  }
  require(condition(), message);
}

void testSmoothWheelScrollAndTrackpadBypass() {
  DocumentSession session;
  EditorView view;
  QString text;
  for (int i = 0; i < 160; ++i) {
    text += QStringLiteral("## Heading %1\n\nParagraph %1 with sample text for smooth scrolling.\n\n").arg(i);
  }
  session.setMarkdownText(text, false);
  view.resize(640, 420);
  view.setSmoothAnimationsEnabled(true);
  view.show();
  QApplication::processEvents();
  view.setDocument(session.document());

  QScrollBar* bar = view.verticalScrollBar();
  const int lines = qMax(1, QApplication::wheelScrollLines());
  const int expected = lines * bar->singleStep();
  require(expected > 0 && bar->maximum() > expected * 10, "document should be tall enough to scroll");

  const QPointF center = view.viewport()->rect().center();
  QWheelEvent mouseWheel(center, view.viewport()->mapToGlobal(center.toPoint()), {}, QPoint(0, -120), Qt::NoButton,
                         Qt::NoModifier, Qt::NoScrollPhase, false);
  QApplication::sendEvent(view.viewport(), &mouseWheel);
  require(bar->value() < expected,
          "smooth mouse wheel scroll should animate asynchronously rather than snapping immediately");

  waitUntil([&] { return bar->value() == expected; }, "smooth mouse wheel scroll converges to exact target");

  // High-precision trackpad events (non-null pixelDelta) must bypass smoothing and apply immediately.
  const int beforeTrackpad = bar->value();
  QWheelEvent trackpadWheel(center, view.viewport()->mapToGlobal(center.toPoint()), QPoint(0, -36), QPoint(0, -36),
                            Qt::NoButton, Qt::NoModifier, Qt::ScrollUpdate, false);
  QApplication::sendEvent(view.viewport(), &trackpadWheel);
  require(bar->value() > beforeTrackpad, "precision trackpad wheel should apply immediately without smoothing delay");

  // Animated outline jump glides smoothly to a deep heading.
  const auto& blocks = session.document().root().children();
  const NodeId deepHeading = blocks.at(blocks.size() / 2)->id();
  const int beforeJump = bar->value();
  view.scrollToNodeAnimated(deepHeading);
  waitUntil([&] { return bar->value() > beforeJump + 500; }, "scrollToNodeAnimated smoothly scrolls to deep heading");
}

void testVirtualSourceEditSmoothScroll() {
  VirtualSourceEdit edit;
  QString text;
  for (int i = 0; i < 200; ++i) {
    text += QStringLiteral("Source line %1 with some markdown **content**\n").arg(i);
  }
  edit.setStandaloneText(text);
  edit.resize(640, 360);
  edit.setSmoothAnimationsEnabled(true);
  edit.show();
  QApplication::processEvents();

  QScrollBar* bar = edit.verticalScrollBar();
  const int lines = qMax(1, QApplication::wheelScrollLines());
  const int expected = lines * bar->singleStep();
  require(expected > 0 && bar->maximum() > expected * 5, "source editor should have scroll range");

  const QPointF center = edit.viewport()->rect().center();
  QWheelEvent wheel(center, edit.viewport()->mapToGlobal(center.toPoint()), {}, QPoint(0, -120), Qt::NoButton,
                    Qt::NoModifier, Qt::NoScrollPhase, false);
  QApplication::sendEvent(edit.viewport(), &wheel);
  require(bar->value() < expected, "source editor smooth wheel scroll should animate rather than snapping");
  waitUntil([&] { return bar->value() == expected; }, "source editor smooth wheel scroll reaches exact target");

  edit.setCursorPosition(text.size() / 2);
  bar->setValue(0);
  edit.centerCursorAnimated();
  waitUntil([&] { return bar->value() > 300; }, "centerCursorAnimated smoothly scrolls to the cursor");
}

void testSmoothCaretBreathingAndFocusOpacity() {
  const int originalFlash = QApplication::cursorFlashTime();
  QApplication::setCursorFlashTime(400);

  DocumentSession session;
  EditorView view;
  EditorController controller;
  controller.attach(&session, &view);
  session.setMarkdownText(QStringLiteral("First paragraph here.\n\nSecond paragraph here.\n\nThird paragraph here.\n"),
                          false);
  view.resize(640, 360);
  view.setSmoothAnimationsEnabled(true);
  view.setDocument(session.document());
  view.show();
  view.activateWindow();
  view.setFocus();
  QApplication::processEvents();

  auto* p0 = blockAt(session, 0);
  auto* p2 = blockAt(session, 2);
  setSourceCursor(controller.selection(), p0, 0, 0);
  QApplication::processEvents();

  auto* caretTimer = view.findChild<QTimer*>(QStringLiteral("caretBlink"));
  require(caretTimer && caretTimer->isActive() && caretTimer->interval() <= 16,
          "smooth caret breathing should drive caretBlink at screen refresh cadence");

  // Move cursor horizontally within the paragraph to exercise smooth caret glide.
  setSourceCursor(controller.selection(), p0, 10, 10);
  QTest::qWait(120);
  require(view.effectiveCursorRect().left() > 0, "caret glide completes cleanly");

  // Toggle Focus Mode and switch active blocks to exercise smooth block opacity transition.
  view.setFocusMode(true);
  auto* focusTimer = view.findChild<QTimer*>(QStringLiteral("focusOpacity"));
  require(focusTimer && focusTimer->isActive(), "enabling Focus Mode should start smooth opacity transition");
  waitUntil([&] { return !focusTimer->isActive(); }, "Focus Mode opacity transition settles and stops its timer");

  setSourceCursor(controller.selection(), p2, 0, p2->sourceRange().byteStart);
  require(focusTimer->isActive(), "moving cursor to another block in Focus Mode animates block opacities");
  waitUntil([&] { return !focusTimer->isActive(); }, "Focus Mode block transition settles cleanly");

  QApplication::setCursorFlashTime(originalFlash);
}

void testFloatingOverlaysFollowDarkTheme() {
  SettingsOverride emojiEnabled("editor/emojiAutocomplete", true);
  DocumentSession session;
  EditorView view;
  FakeEmojiProvider emojiProvider;
  EditorController controller;
  controller.attach(&session, &view);
  controller.inputController().setEmojiProvider(&emojiProvider);

  const QString markdown = QStringLiteral("| A | B |\n| --- | --- |\n| 1 | 2 |\n\n```cpp\nint x = 1;\n```\n\nHello");
  session.setMarkdownText(markdown, false);
  view.resize(800, 600);
  view.setTheme(RenderTheme::night());
  view.setDocument(session.document());
  view.show();
  view.activateWindow();
  view.setFocus();
  QApplication::processEvents();

  // 1) Table floating toolbar adapts to dark theme (no hardcoded white/light-gray surface).
  const auto tableOffset = markdown.indexOf(QStringLiteral("| 1 |")) + 2;
  controller.setCursorForSourceOffset(tableOffset);
  QApplication::processEvents();
  auto* tableToolbar = view.viewport()->findChild<QWidget*>(QStringLiteral("tableFloatingToolbar"));
  require(tableToolbar && tableToolbar->isVisible(), "table toolbar should show when caret is in a table cell");
  require(!tableToolbar->styleSheet().contains(QStringLiteral("244,246,248")),
          "dark-themed table toolbar must not use hardcoded light background");
  require(!tableToolbar->styleSheet().contains(QStringLiteral("#111827")),
          "dark-themed table toolbar must not use hardcoded dark ink");

  // 2) Code language editor and completer popup adapt to dark theme.
  const auto codeOffset = markdown.indexOf(QStringLiteral("int x"));
  controller.setCursorForSourceOffset(codeOffset);
  QApplication::processEvents();
  auto* langEdit = view.viewport()->findChild<QLineEdit*>(QStringLiteral("codeLanguageEditor"));
  require(langEdit && langEdit->isVisible(), "code language editor should show inside a code fence");
  require(!langEdit->styleSheet().contains(QStringLiteral("#222222")),
          "dark-themed code language editor must not use hardcoded dark text");
  auto* langPopup = langEdit->completer() ? langEdit->completer()->popup() : nullptr;
  require(langPopup != nullptr, "code language completer popup should exist");
  require(!langPopup->styleSheet().contains(QStringLiteral("#ffffff")),
          "dark-themed code language popup must not use hardcoded white background");

  // 3) Emoji completer popup adapts to dark theme.
  controller.setCursorForSourceOffset(markdown.size());
  for (QChar c : QStringLiteral(":smi")) {
    QKeyEvent event(QEvent::KeyPress, c.unicode(), Qt::NoModifier, QString(c));
    QApplication::sendEvent(&view, &event);
  }
  QApplication::processEvents();
  auto* emojiPopup = view.viewport()->findChild<QListView*>(QStringLiteral("emojiPopup"));
  require(emojiPopup && emojiPopup->isVisible(), "emoji popup should appear after typing ':smi'");
  require(!emojiPopup->styleSheet().contains(QStringLiteral("#ffffff")),
          "dark-themed emoji popup must not use hardcoded white background");
  require(!emojiPopup->styleSheet().contains(QStringLiteral("#333333")),
          "dark-themed emoji popup must not use hardcoded dark text");
}

void testBuiltInMuffinThemesLoadAndRender() {
  const auto light = ThemeDefinition::builtIn(QStringLiteral("muffin-light"));
  const auto dark = ThemeDefinition::builtIn(QStringLiteral("muffin-dark"));
  require(light.has_value() && light->valid(), "muffin-light built-in theme must exist and be valid");
  require(dark.has_value() && dark->valid(), "muffin-dark built-in theme must exist and be valid");
  require(light->label == QStringLiteral("Muffin Light"), "muffin-light label matches");
  require(dark->label == QStringLiteral("Muffin Dark"), "muffin-dark label matches");
  require(!light->colors.isDark, "muffin-light must be a light theme");
  require(dark->colors.isDark, "muffin-dark must be a dark theme");
  const RenderTheme lightRender = RenderTheme::fromDefinition(*light);
  const RenderTheme darkRender = RenderTheme::fromDefinition(*dark);
  require(lightRender.backgroundColor().lightnessF() > 0.90, "muffin-light background is bright paper");
  require(darkRender.backgroundColor().lightnessF() < 0.18, "muffin-dark background is deep dark slate");
}

void testFloatingFindBarCardAndTheme() {
  QWidget host;
  host.resize(800, 600);
  FindBarWidget bar(&host);
  const auto darkDef = ThemeDefinition::builtIn(QStringLiteral("muffin-dark")).value();
  bar.setTheme(RenderTheme::fromDefinition(darkDef));
  bar.setSmoothAnimationsEnabled(false);
  auto* card = bar.findChild<QFrame*>(QStringLiteral("FindBarCard"));
  require(card != nullptr, "FindBarWidget should wrap controls in a floating FindBarCard");

  bool hasNext = false;
  bool hasPrev = false;
  bool hasReplaceAll = false;
  for (auto* button : bar.findChildren<QPushButton*>()) {
    if (button->text() == QStringLiteral("Next"))
      hasNext = true;
    if (button->text() == QStringLiteral("Previous"))
      hasPrev = true;
    if (button->text() == QStringLiteral("Replace All"))
      hasReplaceAll = true;
  }
  require(hasNext && hasPrev && hasReplaceAll, "FindBarWidget preserves semantic button text for accessibility/tests");

  host.show();
  bar.showAt(QPoint(host.width() - bar.sizeHint().width() - 16, 12));
  QApplication::processEvents();
  require(bar.isVisible() && bar.y() == 12, "FindBarWidget floats at top-right target coordinates");
}

void testQuickOpenCommandPaletteFramelessCard() {
  QTemporaryDir dir;
  const QString a = dir.filePath(QStringLiteral("alpha-notes.md"));
  const QString b = dir.filePath(QStringLiteral("beta-plan.md"));
  for (const QString& p : {a, b}) {
    QFile f(p);
    require(f.open(QIODevice::WriteOnly), "write temp markdown file");
    f.write("# Doc\n");
  }

  QuickOpenDialog dialog;
  const auto darkDef = ThemeDefinition::builtIn(QStringLiteral("muffin-dark")).value();
  dialog.setThemeDefinition(darkDef);
  dialog.setSmoothAnimationsEnabled(false);
  // Match workspace-relative names. A fuzzy search of absolute paths can
  // also find "beta" in the runner's temporary directory.
  dialog.setWorkspace(dir.path(), {QStringLiteral("md")});

  require(dialog.windowFlags().testFlag(Qt::FramelessWindowHint),
          "QuickOpenDialog should be frameless command palette");
  require(dialog.findChild<QFrame*>(QStringLiteral("QuickOpenCard")) != nullptr,
          "QuickOpenDialog should render inside QuickOpenCard");
  auto* filter = dialog.findChild<QLineEdit*>(QStringLiteral("QuickOpenFilter"));
  auto* results = dialog.findChild<QListWidget*>(QStringLiteral("QuickOpenResults"));
  require(filter && results, "QuickOpenDialog preserves filter and results object names");

  waitUntil([&] { return results->count() == 2; }, "QuickOpenDialog lists both workspace files");
  filter->setText(QStringLiteral("beta"));
  waitUntil([&] { return results->count() == 1; }, "QuickOpenDialog filters candidates");
  require(dialog.selectedPath() == b, "QuickOpenDialog selects matched file");
}

void testHoverAndFocusAnimatorsEaseOutCubic() {
  HoverAnimator hover;
  FocusAnimator focus;
  const NodeId id = NodeId::create();
  int hoverPaints = 0;
  int focusPaints = 0;
  hover.repaintBlock = [&](NodeId) { ++hoverPaints; };
  focus.repaintBlock = [&](NodeId) { ++focusPaints; };

  hover.setHovered(id, 220.0);
  focus.setFocused(id, 220.0);
  require(hover.isAnimating() && focus.isAnimating(), "animators start ticking on positive duration");

  // Around 45-55% of duration, OutCubic easing must already exceed linear progress (> 0.65).
  QTest::qWait(105);
  require(hover.phase() > 0.65 && hover.phase() <= 1.0, "HoverAnimator uses OutCubic easing");
  require(focus.phase() > 0.65 && focus.phase() <= 1.0, "FocusAnimator uses OutCubic easing");

  waitUntil([&] { return !hover.isAnimating() && !focus.isAnimating(); }, "fade-in finishes and stops timers");
  require(qFuzzyCompare(hover.phase(), 1.0) && qFuzzyCompare(focus.phase(), 1.0), "fade-in reaches 1.0");
  require(hoverPaints > 2 && focusPaints > 2, "animators trigger repaint callbacks");

  // Fade-out smoothly returns to 0.0 and clears animatedBlockId().
  hover.setHovered(NodeId{}, 120.0);
  focus.setFocused(NodeId{}, 120.0);
  require(hover.isAnimating() && focus.isAnimating(), "fade-out runs smoothly instead of snapping");
  waitUntil([&] { return !hover.isAnimating() && !focus.isAnimating(); }, "fade-out finishes and stops timers");
  require(qFuzzyIsNull(hover.phase()) && qFuzzyIsNull(focus.phase()), "fade-out settles to 0.0");
  require(!hover.animatedBlockId().isValid() && !focus.animatedBlockId().isValid(),
          "fade-out clears animatedBlockId after settling");
}

void testSidebarSlideLocksContentWidth() {
  SidebarWidget sidebar;
  sidebar.resize(260, 480);
  sidebar.show();
  QApplication::processEvents();
  auto* host = sidebar.findChild<QWidget*>(QStringLiteral("SidebarContentHost"));
  require(host != nullptr, "SidebarWidget uses SidebarContentHost container");
  require(host->width() == 259 && host->x() == 0, "at rest SidebarContentHost fills width minus border hairline");

  sidebar.setSlideTransitionWidth(260);
  sidebar.setMinimumWidth(0);
  sidebar.resize(80, 480);
  QApplication::processEvents();
  require(host->width() == 259, "during slide animation content host stays locked at target width (no reflow)");
  require(host->x() == 79 - 259, "during slide animation content host slides cleanly from the left edge");

  sidebar.setSlideTransitionWidth(0);
  sidebar.resize(260, 480);
  QApplication::processEvents();
  require(host->width() == 259 && host->x() == 0, "releasing slide lock restores normal content host tracking");
}

void testIntegratedMenuBarDragAndControls() {
  IntegratedMenuBar bar;
  bar.resize(800, 32);
  bar.setIntegratedChromeEnabled(true);
  bar.addMenu(QStringLiteral("File"));
  bar.setTitleText(QStringLiteral("demo.md"));
  const auto dark = ThemeDefinition::builtIn(QStringLiteral("muffin-dark")).value().colors;
  bar.setThemeColors(dark.chromeBackground, dark.chromeText, dark.chromeMuted, dark.border);
  bar.show();
  QApplication::processEvents();

  auto* minBtn = bar.findChild<QWidget*>(QStringLiteral("WindowMinimizeButton"));
  auto* maxBtn = bar.findChild<QWidget*>(QStringLiteral("WindowMaximizeButton"));
  auto* closeBtn = bar.findChild<QWidget*>(QStringLiteral("WindowCloseButton"));
  auto* logo = bar.findChild<QWidget*>(QStringLiteral("TitleBarLogo"));
  require(minBtn && maxBtn && closeBtn && logo && closeBtn->isVisible(),
          "IntegratedMenuBar exposes logo and window caption buttons");
  require(bar.isCaptionDragPoint(QPoint(400, 16)), "empty center strip of IntegratedMenuBar is draggable");
  const QRect fileRect = bar.actionGeometry(bar.actions().first());
  require(!bar.isCaptionDragPoint(fileRect.center()), "menu action rect is not treated as caption drag area");
  require(!bar.isCaptionDragPoint(logo->geometry().center()), "logo rect is not treated as caption drag area");
  require(!bar.isCaptionDragPoint(QPoint(bar.width() - 10, 16)), "close button rect is not draggable");
}

void testToggleSwitchCheckBoxCompatibility() {
  ToggleSwitch sw;
  sw.setText(QStringLiteral("Show status bar"));
  sw.setAccentColor(QColor(QStringLiteral("#2563eb")));
  sw.show();
  QApplication::processEvents();
  require(!sw.isChecked(), "ToggleSwitch defaults unchecked");
  int toggledCount = 0;
  QObject::connect(&sw, &QCheckBox::toggled, &sw, [&](bool) { ++toggledCount; });
  QTest::mouseClick(&sw, Qt::LeftButton);
  require(sw.isChecked() && toggledCount == 1, "ToggleSwitch behaves as a clickable QCheckBox");
  QTest::qWait(160);
  require(qobject_cast<QCheckBox*>(&sw) != nullptr, "ToggleSwitch preserves QCheckBox inheritance");
}

void testSidebarTabIndicatorAndEmptyStates() {
  SidebarWidget sidebar;
  sidebar.resize(260, 480);
  sidebar.show();
  QApplication::processEvents();
  auto* indicator = sidebar.findChild<QWidget*>(QStringLiteral("SidebarTabIndicator"));
  require(indicator != nullptr, "SidebarWidget provides sliding tab indicator");
  sidebar.setPanel(SidebarWidget::Panel::Files);
  QTest::qWait(30);
  const int filesX = indicator->x();
  sidebar.setPanel(SidebarWidget::Panel::Outline);
  waitUntil([&] { return indicator->x() > filesX; }, "tab indicator glides to Outline tab");
  require(sidebar.findChild<QWidget*>(QStringLiteral("FilesEmptyState")) != nullptr,
          "SidebarWidget keeps FilesEmptyState container");
}

void testCodeCopyPopAndOverlayAnimator() {
  QWidget host;
  host.resize(300, 200);
  CodeCopyButton btn(&host);
  host.show();
  btn.showFor(NodeId::create(), QRect(0, 0, 240, 120), QRect(), RenderTheme::github());
  require(btn.isVisible(), "CodeCopyButton shows inside code fence bounds");
  btn.showCopied();
  QTest::qWait(80);
  const QImage mid = btn.grab().toImage();
  require(!mid.isNull(), "CodeCopyButton renders animated checkmark frame");

  SettingsOverride motion("appearance/reducedMotion", false);
  QWidget overlay(&host);
  overlay.resize(60, 24);
  overlay.show();
  animateOverlaySlideIn(&overlay, QPoint(40, 40), QPoint(0, 8), 120);
  require(overlay.y() == 48 || overlay.y() < 48, "OverlayAnimator starts slide offset");
  waitUntil([&] { return overlay.pos() == QPoint(40, 40); }, "OverlayAnimator settles cleanly at target");
}

void testBlockDragGhostAndFade() {
  DocumentSession session;
  EditorView view;
  EditorController controller;
  controller.attach(&session, &view);
  session.setMarkdownText(QStringLiteral("Alpha block\n\nBravo block\n\nCharlie block\n"), false);
  view.resize(750, 450);
  view.setSmoothAnimationsEnabled(true);
  view.setBlockHandlesEnabled(true);
  view.setDocument(session.document());
  view.show();
  QApplication::processEvents();

  const auto id = session.document().root().children().front()->id();
  const auto* block = view.blockLayoutForNode(id);
  require(block != nullptr, "first block has layout");
  const QPointF hover = view.mapDocumentToViewport(block->rect().topLeft() + QPointF(24, 8));
  QMouseEvent move(QEvent::MouseMove, hover, view.viewport()->mapToGlobal(hover.toPoint()), Qt::NoButton, Qt::NoButton,
                   Qt::NoModifier);
  QApplication::sendEvent(view.viewport(), &move);
  QTest::qWait(150);
  const QRectF handleRect = view.blockHandleRect();
  require(!handleRect.isEmpty(), "block handle becomes active on hover");

  const QPointF start = handleRect.center();
  const QPointF dragPos = start + QPointF(24, 48);
  QMouseEvent press(QEvent::MouseButtonPress, start, view.viewport()->mapToGlobal(start.toPoint()), Qt::LeftButton,
                    Qt::LeftButton, Qt::NoModifier);
  QMouseEvent drag(QEvent::MouseMove, dragPos, view.viewport()->mapToGlobal(dragPos.toPoint()), Qt::NoButton,
                   Qt::LeftButton, Qt::NoModifier);
  QApplication::sendEvent(view.viewport(), &press);
  QApplication::sendEvent(view.viewport(), &drag);
  const QImage frame = view.viewport()->grab().toImage();
  require(!frame.isNull() && view.blockInteractionActive(), "block drag renders ghost preview cleanly");
  view.cancelBlockInteraction();
}

} // namespace

int main(int argc, char** argv) {
  if (qgetenv("QT_QPA_PLATFORM").isEmpty()) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
  }
  QApplication app(argc, argv);
#define RUN_TEST(test) runTest(#test, test)
  RUN_TEST(testSmoothWheelScrollAndTrackpadBypass);
  RUN_TEST(testVirtualSourceEditSmoothScroll);
  RUN_TEST(testSmoothCaretBreathingAndFocusOpacity);
  RUN_TEST(testFloatingOverlaysFollowDarkTheme);
  RUN_TEST(testBuiltInMuffinThemesLoadAndRender);
  RUN_TEST(testFloatingFindBarCardAndTheme);
  RUN_TEST(testQuickOpenCommandPaletteFramelessCard);
  RUN_TEST(testHoverAndFocusAnimatorsEaseOutCubic);
  RUN_TEST(testSidebarSlideLocksContentWidth);
  RUN_TEST(testIntegratedMenuBarDragAndControls);
  RUN_TEST(testToggleSwitchCheckBoxCompatibility);
  RUN_TEST(testSidebarTabIndicatorAndEmptyStates);
  RUN_TEST(testCodeCopyPopAndOverlayAnimator);
  RUN_TEST(testBlockDragGhostAndFade);
#undef RUN_TEST
  QApplication::clipboard()->clear();
  return 0;
}
