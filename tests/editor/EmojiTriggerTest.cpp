#include "document/DocumentSession.h"
#include "document/MarkdownNode.h"
#include "editor/EditorController.h"
#include "editor/EditorView.h"
#include "editor/EmojiCompleter.h"
#include "editor/EmojiProvider.h"
#include "editor/InputController.h"
#include "editor/SelectionController.h"

#include "EditorTestUtils.h"

#include <QApplication>
#include <QClipboard>
#include <QKeyEvent>
#include <QListView>
#include <QScrollBar>
#include <QSettings>

using namespace muffin;

namespace {

// A tiny in-memory provider so the trigger/popup/accept logic is exercised without the bundled
// 1900-entry dataset (which is only linked into the app executable, not the test).
class FakeEmojiProvider : public EmojiProvider {
public:
  QVector<EmojiEntry> matches(const QString& prefix, int max) const override {
    static const EmojiEntry all[] = {
        {QStringLiteral("smile"), QStringLiteral("😄")},
        {QStringLiteral("star"), QStringLiteral("⭐")},
        {QStringLiteral("+1"), QStringLiteral("👍")},
    };
    QVector<EmojiEntry> hits;
    for (const EmojiEntry& e : all) {
      if (e.shortcode.contains(prefix, Qt::CaseInsensitive)) {
        hits.append(e);
      }
    }
    if (hits.size() > max) {
      hits.resize(max);
    }
    return hits;
  }
};

struct Harness {
  DocumentSession session;
  EditorView view;
  FakeEmojiProvider provider;
  EditorController controller;
  InputController& input = controller.inputController();

  Harness() {
    controller.attach(&session, &view);
    input.setEmojiProvider(&provider);
    view.resize(640, 360);
    view.show();
    QApplication::setActiveWindow(&view);
    view.setFocus();
    QApplication::processEvents();
    require(view.hasFocus(), "emoji completion requires a focused editor");
  }

  QListView* popup() const {
    return view.viewport()->findChild<QListView*>(QStringLiteral("emojiPopup"));
  }

  QRect caretInViewport() const {
    const QRectF caret = view.effectiveCursorRect();
    return QRectF(view.mapDocumentToViewport(caret.topLeft()), caret.size()).toAlignedRect();
  }
};

// Type `:smi`, assert the popup opens, then accept via Tab and assert the shortcode is replaced.
void typeShortcode(Harness& h, const QString& doc, qsizetype offset = -1) {
  h.session.setMarkdownText(doc, false);
  h.view.setDocument(h.session.document());
  h.controller.setCursorForSourceOffset(offset < 0 ? doc.size() : offset);
  for (QChar c : QStringLiteral(":smi")) {
    QKeyEvent event(QEvent::KeyPress, c.unicode(), Qt::NoModifier, QString(c));
    QApplication::sendEvent(&h.view, &event);
  }
}

void testEmojiPopupOpensAndAccepts() {
  SettingsOverride enabled("editor/emojiAutocomplete", true);
  Harness h;
  typeShortcode(h, QStringLiteral("Hello"));
  require(h.input.emojiCompleter() != nullptr, "emoji completer should be created after typing a trigger");
  require(h.input.emojiCompleter()->isVisible(), "popup should be visible after typing ':smi'");
  pressKey(h.input, &h.view, Qt::Key_Tab); // accept the (single) candidate
  require(h.session.markdownText().toString() == QStringLiteral("Hello😄"), "Tab should replace ':smi' with the emoji");
}

void testEmojiAcceptOnEnter() {
  SettingsOverride enabled("editor/emojiAutocomplete", true);
  Harness h;
  typeShortcode(h, QStringLiteral("word "));
  require(h.input.emojiCompleter()->isVisible(), "popup should be visible mid-word");
  pressKey(h.input, &h.view, Qt::Key_Return);
  require(h.session.markdownText().toString() == QStringLiteral("word 😄"), "Enter should accept the candidate");
}

void testEmojiEscapeCancels() {
  SettingsOverride enabled("editor/emojiAutocomplete", true);
  Harness h;
  typeShortcode(h, QStringLiteral("x"));
  require(h.input.emojiCompleter()->isVisible(), "popup should be visible");
  pressKey(h.input, &h.view, Qt::Key_Escape);
  require(!h.input.emojiCompleter()->isVisible(), "Escape should hide the popup");
  require(h.session.markdownText().toString() == QStringLiteral("x:smi"),
          "Escape should leave the shortcode text intact");
}

void testEmojiHidesOnNonShortcodeChar() {
  SettingsOverride enabled("editor/emojiAutocomplete", true);
  Harness h;
  typeShortcode(h, QStringLiteral("x"));
  require(h.input.emojiCompleter()->isVisible(), "popup should be visible");
  h.input.insertText(QStringLiteral(" ")); // a space breaks the shortcode
  require(!h.input.emojiCompleter()->isVisible(), "a non-shortcode character should hide the popup");
}

void testEmojiSettingDisabled() {
  SettingsOverride enabled("editor/emojiAutocomplete", false);
  Harness h;
  typeShortcode(h, QStringLiteral("Hello"));
  require(h.input.emojiCompleter() == nullptr || !h.input.emojiCompleter()->isVisible(),
          "popup must not open when the emojiAutocomplete preference is off");
}

void testEmojiFollowsPaintedCaret() {
  SettingsOverride enabled("editor/emojiAutocomplete", true);
  Harness h;
  const QString prefix = QStringLiteral("First paragraph\n\nText at the insertion point");
  typeShortcode(h, prefix + QStringLiteral("\n\nMore content").repeated(30), prefix.size());
  auto* popup = h.popup();
  require(popup && popup->isVisible() && !popup->isWindow(), "completion belongs to the editor viewport");
  const QRect caret = h.caretInViewport();
  require(caret.top() > 5 && caret.left() > 5 && popup->y() == caret.bottom() + 5 &&
              popup->x() == qMin(caret.left(), h.view.viewport()->width() - popup->width()),
          "completion should open directly below the caret produced by typing");

  auto* scroll = h.view.verticalScrollBar();
  scroll->setValue(scroll->value() + 12);
  require(popup->isVisible() && popup->y() == h.caretInViewport().bottom() + 5 && popup->y() < caret.bottom() + 5,
          "a visible completion should follow the caret during scrolling");
  scroll->setValue(scroll->maximum());
  require(!popup->isVisible() && !h.input.emojiCompleter()->isVisible(),
          "scrolling the caret off screen should dismiss completion");
}

void testEmojiDismissesWhenEditorLosesFocus() {
  SettingsOverride enabled("editor/emojiAutocomplete", true);
  Harness h;
  typeShortcode(h, QStringLiteral("Text "));
  require(h.popup() && h.popup()->isVisible(), "completion is visible before deactivation");
  QWidget other;
  other.show();
  QApplication::setActiveWindow(&other);
  QApplication::processEvents();
  require(!h.view.hasFocus() && !h.popup()->isVisible(), "completion dismisses when another window is active");

  QApplication::setActiveWindow(&h.view);
  h.view.setFocus();
  QApplication::processEvents();
  require(!h.popup()->isVisible(), "focusing the editor again must not reopen a stale completion");
  sendKey(&h.view, Qt::Key_Return);
  require(h.session.markdownText().toString() == QStringLiteral("Text :smi\n\n"),
          "Enter after refocusing should insert a paragraph break");
}

void testEmojiDismissesWhenApplicationDeactivates() {
  SettingsOverride enabled("editor/emojiAutocomplete", true);
  Harness h;
  typeShortcode(h, QStringLiteral("Text "));
  require(h.popup() && h.popup()->isVisible(), "completion is visible before the application switches away");
  emit qGuiApp->applicationStateChanged(Qt::ApplicationInactive);
  require(!h.popup()->isVisible() && h.session.markdownText().toString() == QStringLiteral("Text :smi"),
          "application deactivation hides completion and preserves the typed shortcode");
}

} // namespace

int main(int argc, char** argv) {
  if (qgetenv("QT_QPA_PLATFORM").isEmpty()) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
  }
  QCoreApplication::setOrganizationName(QStringLiteral("MuffinTest"));
  QCoreApplication::setApplicationName(QStringLiteral("EmojiTriggerTest"));
  QSettings::setDefaultFormat(QSettings::IniFormat);
  QApplication app(argc, argv);
#define RUN_TEST(test) runTest(#test, test)
  RUN_TEST(testEmojiPopupOpensAndAccepts);
  RUN_TEST(testEmojiAcceptOnEnter);
  RUN_TEST(testEmojiEscapeCancels);
  RUN_TEST(testEmojiHidesOnNonShortcodeChar);
  RUN_TEST(testEmojiSettingDisabled);
  RUN_TEST(testEmojiFollowsPaintedCaret);
  RUN_TEST(testEmojiDismissesWhenEditorLosesFocus);
  RUN_TEST(testEmojiDismissesWhenApplicationDeactivates);
#undef RUN_TEST
  QApplication::clipboard()->clear();
  return 0;
}
