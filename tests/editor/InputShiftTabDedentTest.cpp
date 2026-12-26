#include "document/DocumentSession.h"
#include "document/MarkdownNode.h"
#include "editor/EditorController.h"
#include "editor/EditorView.h"
#include "editor/InputController.h"

#include "EditorTestUtils.h"

#include <QApplication>
#include <QKeyEvent>
#include <QSettings>

using namespace muffin;

// Exercise the keyboard path separately from the explicit line indentation commands.

namespace {
// Builds a one-fence document, enters code-fence edit mode, and selects [anchorOff, focusOff] of
// the fence literal (anchor/focus on the same fence). Returns the fence node.
MarkdownNode* setupFenceSelection(EditorController& controller, DocumentSession& session, EditorView& view,
                                  const QString& code, qsizetype anchorOff, qsizetype focusOff) {
  session.setMarkdownText(QStringLiteral("```cpp\n%1\n```").arg(code), false);
  view.setDocument(session.document());
  MarkdownNode* fence = blockAt(session, 0);
  HitTestResult hit;
  hit.zone = HitTestResult::Zone::Code;
  hit.blockId = fence->id();
  hit.textNodeId = fence->id();
  hit.textOffset = 0;
  controller.activateHit(hit);
  require(controller.codeFenceController().enterEditMode(), "code fence edit mode should activate");

  SelectionRange range;
  range.anchor.blockId = fence->id();
  range.anchor.text.nodeId = fence->id();
  range.anchor.text.textOffset = anchorOff;
  range.focus.blockId = fence->id();
  range.focus.text.nodeId = fence->id();
  range.focus.text.textOffset = focusOff;
  controller.selection().setSelection(range);
  return fence;
}

void sendBackTab(EditorController& controller, EditorView& view) {
  QKeyEvent backtab(QEvent::KeyPress, Qt::Key_Backtab, Qt::ShiftModifier);
  controller.inputController().eventFilter(&view, &backtab);
}
} // namespace

void testTabReplacesHorizontalWhitespace() {
  const auto check = [](const QString& selected, int setting, int spaces, bool reverse) {
    SettingsOverride indent("markdown/codeIndent", setting);
    DocumentSession session;
    EditorView view;
    EditorController controller;
    controller.attach(&session, &view);

    const auto prefix = QStringLiteral("first\n  变量");
    const auto suffix = QStringLiteral("value\nlast");
    const auto start = prefix.size();
    const auto end = start + selected.size();
    setupFenceSelection(controller, session, view, prefix + selected + suffix, reverse ? end : start,
                        reverse ? start : end);
    const auto before = session.markdownText().toString();
    const auto replacement = QString(spaces, QLatin1Char(' '));
    require(pressKey(controller.inputController(), &view, Qt::Key_Tab), "code fence should consume Tab");
    require(blockAt(session, 0)->literal() == prefix + replacement + suffix,
            "Tab should replace only the selected gap, without indenting the line");
    const auto selection = controller.selection().selection();
    require(selection.isCollapsed() && selection.focus.text.textOffset == start + spaces,
            "Tab should leave the caret after the inserted spaces, even for an identical replacement");
    if (selected == replacement) {
      require(!controller.canUndo() && !session.document().isModified(), "an unchanged gap should not create an edit");
    } else {
      controller.undo();
      require(session.markdownText().toString() == before && !controller.canUndo(), "one undo restores the exact gap");
      controller.redo();
      require(blockAt(session, 0)->literal() == prefix + replacement + suffix, "redo restores the replacement");
    }
  };
  check(QStringLiteral("  "), 1, 4, false);
  check(QStringLiteral(" \t "), 0, 2, true);
  check(QStringLiteral("\t"), 2, 8, false);
  check(QStringLiteral("    "), 1, 4, true);
  check(QString(), 1, 4, false);
}

void testTabOnWrappedCodeLine() {
  SettingsOverride indent("markdown/codeIndent", 1);
  SettingsOverride wrap("markdown/codeBlockWrap", true);
  DocumentSession session;
  EditorView view;
  EditorController controller;
  controller.attach(&session, &view);
  view.resize(360, 450);
  const auto prefix = QStringLiteral("    ") + QStringLiteral("word ").repeated(30) + QStringLiteral("left");
  const auto* fence =
      setupFenceSelection(controller, session, view, prefix + "  right", prefix.size(), prefix.size() + 2);
  const auto* block = view.blockLayoutForNode(fence->id());
  require(block && block->literalTextLayout(view.theme()).lines().size() > 1, "the logical line should wrap");
  sendKey(&view, Qt::Key_Tab);
  require(blockAt(session, 0)->literal() == prefix + "    right", "a soft wrap must not trigger line indentation");
}

void testTabKeepsLineIndentCommands() {
  SettingsOverride indent("markdown/codeIndent", 1);
  const auto check = [](const QString& code, qsizetype start, qsizetype end, const QString& expected,
                        bool menu = false) {
    DocumentSession session;
    EditorView view;
    EditorController controller;
    controller.attach(&session, &view);
    setupFenceSelection(controller, session, view, code, start, end);
    const bool handled = menu ? controller.codeFenceController().indentSelection()
                              : pressKey(controller.inputController(), &view, Qt::Key_Tab);
    require(handled && blockAt(session, 0)->literal() == expected, "indentation must preserve the selected content");
  };
  check("a bc", 1, 3, "    a bc");
  check("a  \n  b", 1, 6, "    a  \n      b");
  check("a  \nb", 1, 4, "    a  \nb");
  check("a  b", 1, 3, "    a  b", true);
}

void testShiftTabDedentsSelectedLines() {
  SettingsOverride indent("markdown/codeIndent", 1); // 4 spaces
  DocumentSession session;
  EditorView view;
  EditorController controller;
  controller.attach(&session, &view);

  const QString code = QStringLiteral("    line one\n    line two");
  setupFenceSelection(controller, session, view, code, 0, code.size());
  sendBackTab(controller, view);

  require(session.markdownText().toString() == QStringLiteral("```cpp\nline one\nline two\n```"),
          "Shift+Tab should strip one indent unit from every selected line");
}

void testShiftTabMinRuleStripsOnlyPresentSpaces() {
  SettingsOverride indent("markdown/codeIndent", 1); // 4 spaces
  DocumentSession session;
  EditorView view;
  EditorController controller;
  controller.attach(&session, &view);

  // First line has only 2 leading spaces (< unit 4); min-rule strips 2, not 4.
  const QString code = QStringLiteral("  short\n    long");
  setupFenceSelection(controller, session, view, code, 0, code.size());
  sendBackTab(controller, view);

  require(session.markdownText().toString() == QStringLiteral("```cpp\nshort\nlong\n```"),
          "Shift+Tab min-rule should strip no more spaces than a line has");
}

void testShiftTabCollapsedCaretDedentsLine() {
  SettingsOverride indent("markdown/codeIndent", 1); // 4 spaces
  DocumentSession session;
  EditorView view;
  EditorController controller;
  controller.attach(&session, &view);

  // Collapsed caret at the start of the first line: Shift+Tab dedents the caret's line only,
  // leaving the second line untouched.
  const QString code = QStringLiteral("    line one\n    line two");
  MarkdownNode* fence = setupFenceSelection(controller, session, view, code, 0, 0);
  CursorPosition caret;
  caret.blockId = fence->id();
  caret.text.nodeId = fence->id();
  caret.text.textOffset = 0;
  controller.selection().setCursorPosition(caret);
  sendBackTab(controller, view);

  require(session.markdownText().toString() == QStringLiteral("```cpp\nline one\n    line two\n```"),
          "Shift+Tab with a collapsed caret should dedent only the caret's line");
}

void testShiftTabUnindentedLineIsNoop() {
  SettingsOverride indent("markdown/codeIndent", 1); // 4 spaces
  DocumentSession session;
  EditorView view;
  EditorController controller;
  controller.attach(&session, &view);

  // Collapsed caret on a line with no leading spaces: nothing to strip, so Shift+Tab is a no-op
  // and must not insert an indent unit.
  const QString code = QStringLiteral("line one");
  MarkdownNode* fence = setupFenceSelection(controller, session, view, code, 0, 0);
  CursorPosition caret;
  caret.blockId = fence->id();
  caret.text.nodeId = fence->id();
  caret.text.textOffset = 0;
  controller.selection().setCursorPosition(caret);
  sendBackTab(controller, view);

  require(session.markdownText().toString() == QStringLiteral("```cpp\nline one\n```"),
          "Shift+Tab on an unindented line should be a no-op (no tab inserted)");
}

int main(int argc, char** argv) {
  if (qgetenv("QT_QPA_PLATFORM").isEmpty()) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
  }
  QCoreApplication::setOrganizationName(QStringLiteral("MuffinTest"));
  QCoreApplication::setApplicationName(QStringLiteral("InputShiftTabDedentTest"));
  QSettings::setDefaultFormat(QSettings::IniFormat);
  QApplication app(argc, argv);
#define RUN_TEST(test) runTest(#test, test)
  RUN_TEST(testTabReplacesHorizontalWhitespace);
  RUN_TEST(testTabOnWrappedCodeLine);
  RUN_TEST(testTabKeepsLineIndentCommands);
  RUN_TEST(testShiftTabDedentsSelectedLines);
  RUN_TEST(testShiftTabMinRuleStripsOnlyPresentSpaces);
  RUN_TEST(testShiftTabCollapsedCaretDedentsLine);
  RUN_TEST(testShiftTabUnindentedLineIsNoop);
#undef RUN_TEST
  return 0;
}
