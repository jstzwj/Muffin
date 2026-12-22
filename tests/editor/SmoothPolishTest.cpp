#include "document/DocumentSession.h"
#include "document/MarkdownNode.h"
#include "editor/EditorController.h"
#include "editor/EditorView.h"
#include "editor/EmojiCompleter.h"
#include "editor/EmojiProvider.h"
#include "editor/InputController.h"
#include "editor/SelectionController.h"
#include "editor/VirtualSourceEdit.h"
#include "theme/RenderTheme.h"

#include "EditorTestUtils.h"

#include <QApplication>
#include <QClipboard>
#include <QCompleter>
#include <QElapsedTimer>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListView>
#include <QScrollBar>
#include <QSettings>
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
#undef RUN_TEST
  QApplication::clipboard()->clear();
  return 0;
}
