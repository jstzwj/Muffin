#include "commands/StylizeController.h"
#include "document/DocumentSession.h"
#include "document/MarkdownNode.h"
#include "edit/UndoStack.h"
#include "editor/BrushQueue.h"
#include "editor/ClipboardController.h"
#include "editor/EditorController.h"
#include "editor/EditorView.h"
#include "editor/InputController.h"
#include "editor/SelectionController.h"
#include "projection/SelectionSerializer.h"
#include "render/BlockLayout.h"

#include "EditorTestUtils.h"

#include <QApplication>
#include <QClipboard>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMimeData>
#include <QMouseEvent>
#include <QScrollBar>
#include <QToolButton>

#include <iostream>
#include <variant>

using namespace muffin;

// testClipboardBlockSelectionFallback (lines 742-760)
void testClipboardBlockSelectionFallback() {
  DocumentSession session;
  SelectionController selection;
  UndoStack undoStack;
  BrushQueue brushQueue;
  InputController input;
  ClipboardController clipboard;
  wireInput(input, session, selection, undoStack, brushQueue);
  wireClipboard(clipboard, session, selection, input);

  session.setMarkdownText(QStringLiteral("| A | B |\n| --- | --- |\n| 1 | 2 |\n\n```cpp\nreturn 0;\n```"), false);
  MarkdownNode* table = blockAt(session, 0);
  MarkdownNode* code = blockAt(session, 1);
  setCrossSelection(selection, table, 0, code, 5);
  require(input.hasEditableSelection(), "block fallback selection should be copyable");
  require(clipboard.copy(), "copy should support block fallback selection");
  require(QApplication::clipboard()->text().contains(QStringLiteral("A")),
          "block fallback copy should include table text");
  require(selectedMarkdown(session, selection).contains(QStringLiteral("```cpp")),
          "block fallback markdown should include code fence");
}

// testCodeFenceSelectionCopyUsesLiteralOffsets (lines 762-795)
void testCodeFenceSelectionCopyUsesLiteralOffsets() {
  DocumentSession session;
  SelectionController selection;
  UndoStack undoStack;
  BrushQueue brushQueue;
  InputController input;
  ClipboardController clipboard;
  wireInput(input, session, selection, undoStack, brushQueue);
  wireClipboard(clipboard, session, selection, input);

  const QString code = QStringLiteral("#include <iostream>\n\n"
                                      "int main() {\n"
                                      "  const auto message = \"Hello from Muffin\";\n"
                                      "  std::cout << message << '\\n';\n"
                                      "  return 0;\n"
                                      "}\n");
  session.setMarkdownText(QStringLiteral("```cpp\n%1```").arg(code), false);
  MarkdownNode* fence = blockAt(session, 0);
  SelectionRange range;
  range.anchor.blockId = fence->id();
  range.anchor.text.nodeId = fence->id();
  range.anchor.text.textOffset = 0;
  range.focus.blockId = fence->id();
  range.focus.text.nodeId = fence->id();
  range.focus.text.textOffset = code.size() - 1;
  selection.setSelection(range);

  require(clipboard.copy(), "code fence copy should work");
  require(QApplication::clipboard()->text() == code.chopped(1), "normal copy omits both fences");
  require(selectedPlainText(session, selection) == code.left(code.size() - 1),
          "code fence plain text copy should use literal offsets");
}

// testCodeFenceSelectionCutDeletesLiteralOffsets (lines 797-827)
void testCodeFenceSelectionCutDeletesLiteralOffsets() {
  DocumentSession session;
  EditorView view;
  EditorController controller;
  controller.attach(&session, &view);

  session.setMarkdownText(QStringLiteral("```cpp\nalpha beta gamma\n```"), false);
  view.setDocument(session.document());
  MarkdownNode* fence = blockAt(session, 0);
  HitTestResult hit;
  hit.zone = HitTestResult::Zone::Code;
  hit.blockId = fence->id();
  hit.textNodeId = fence->id();
  hit.textOffset = 0;
  controller.activateHit(hit);
  require(controller.codeFenceController().enterEditMode(), "code fence edit mode should activate before cut");

  SelectionRange range;
  range.anchor.blockId = fence->id();
  range.anchor.text.nodeId = fence->id();
  range.anchor.text.textOffset = QStringLiteral("alpha ").size();
  range.focus.blockId = fence->id();
  range.focus.text.nodeId = fence->id();
  range.focus.text.textOffset = QStringLiteral("alpha beta").size();
  controller.selection().setSelection(range);

  require(controller.clipboardController().cut(), "code fence cut should delete active literal selection");
  require(QApplication::clipboard()->text().contains(QStringLiteral("beta")),
          "code fence cut clipboard should contain selected literal text");
  require(session.markdownText().toString().contains(QStringLiteral("alpha  gamma")),
          "code fence cut should remove selected literal text");
  require(!session.markdownText().toString().contains(QStringLiteral("beta")),
          "code fence cut should not leave selected literal text behind");
}

// testKeyboardNavigationBasics (lines 829-848)
void testKeyboardNavigationBasics() {
  DocumentSession session;
  SelectionController selection;
  UndoStack undoStack;
  BrushQueue brushQueue;
  InputController input;
  EditorView view;
  wireInput(input, session, selection, undoStack, brushQueue, &view);

  session.setMarkdownText(QStringLiteral("alpha\n\nbeta"), false);
  setCursor(selection, blockAt(session, 0), 5);
  QKeyEvent right(QEvent::KeyPress, Qt::Key_Right, Qt::NoModifier);
  require(input.eventFilter(&view, &right), "right at block end should move to next block");
  require(selection.cursorPosition().blockId == blockAt(session, 1)->id(), "right should move to next block");
  require(selection.cursorPosition().text.textOffset == 0, "right next block offset mismatch");

  QKeyEvent shiftRight(QEvent::KeyPress, Qt::Key_Right, Qt::ShiftModifier);
  require(input.eventFilter(&view, &shiftRight), "shift-right should extend selection");
  require(!selection.selection().isCollapsed(), "shift-right should create selection");
}

void testSelectAllContextSemantics() {
  DocumentSession session;
  EditorController controller;
  EditorView view;
  controller.attach(&session, &view);
  view.resize(900, 500);

  session.setMarkdownText(QStringLiteral("alpha\n\nbeta"), false);
  view.setDocument(session.document());
  controller.selection().setCursorPosition(inlineCursor(blockAt(session, 0)->id(), 2, 2));
  require(controller.selectAll(), "paragraph select all should work");
  SelectionRange range = controller.selection().selection();
  require(range.anchor.blockId == blockAt(session, 0)->id(), "paragraph select all anchor should be first block");
  require(range.focus.blockId == blockAt(session, 1)->id(), "paragraph select all focus should be last block");
  require(range.focus.text.textOffset == 4, "paragraph select all should end at document text end");

  session.setMarkdownText(QStringLiteral("alpha\n\n```cpp\nreturn 0;\n```\n\nbeta"), false);
  view.setDocument(session.document());
  MarkdownNode* code = blockAt(session, 1);
  HitTestResult codeHit;
  codeHit.zone = HitTestResult::Zone::Code;
  codeHit.blockId = code->id();
  codeHit.textNodeId = code->id();
  codeHit.textOffset = 2;
  controller.activateHit(codeHit);
  require(controller.selectAll(), "code block select all should work");
  range = controller.selection().selection();
  require(range.anchor.blockId == code->id() && range.focus.blockId == code->id(),
          "code select all should stay in code block");
  require(range.anchor.text.textOffset == 0 && range.focus.text.textOffset == code->literal().size(),
          "code select all should select literal");

  session.setMarkdownText(QStringLiteral("alpha\n\n$$\nx+y\n$$\n\nbeta"), false);
  view.setDocument(session.document());
  MarkdownNode* math = blockAt(session, 1);
  HitTestResult mathHit;
  mathHit.zone = HitTestResult::Zone::Math;
  mathHit.blockId = math->id();
  mathHit.textNodeId = math->id();
  mathHit.textOffset = 1;
  controller.activateHit(mathHit);
  require(controller.selectAll(), "math block select all should work");
  range = controller.selection().selection();
  require(range.anchor.blockId == math->id() && range.focus.blockId == math->id(),
          "math select all should stay in math block");
  require(range.anchor.text.textOffset == 0 && range.focus.text.textOffset == math->literal().size(),
          "math select all should select TeX literal");

  session.setMarkdownText(QStringLiteral("| A | B |\n| --- | --- |\n| one | two |"), false);
  view.setDocument(session.document());
  MarkdownNode* table = blockAt(session, 0);
  MarkdownNode* cell = childAt(childAt(table, 1), 1);
  CursorPosition cellCursor;
  cellCursor.blockId = table->id();
  cellCursor.text.nodeId = cell->id();
  cellCursor.text.textOffset = 1;
  controller.selection().setCursorPosition(cellCursor);
  require(controller.selectAll(), "table cell select all should work");
  range = controller.selection().selection();
  require(range.anchor.blockId == table->id() && range.focus.blockId == table->id(),
          "table cell select all should keep table block id");
  require(range.anchor.text.nodeId == cell->id() && range.focus.text.nodeId == cell->id(),
          "table cell select all should target current cell");
  require(range.anchor.text.textOffset == 0 && range.focus.text.textOffset == 3,
          "table cell select all should select cell text");

  session.setMarkdownText(QStringLiteral("alpha\n\nbeta"), false);
  view.setDocument(session.document());
  controller.selection().setCursorPosition(inlineCursor(blockAt(session, 0)->id(), 1, 1));
  QKeyEvent shortcut(QEvent::ShortcutOverride, Qt::Key_A, Qt::ControlModifier);
  QApplication::sendEvent(&view, &shortcut);
  require(shortcut.isAccepted(), "view should reserve ctrl+a shortcut");
  QKeyEvent key(QEvent::KeyPress, Qt::Key_A, Qt::ControlModifier);
  QApplication::sendEvent(&view, &key);
  range = controller.selection().selection();
  require(range.anchor.blockId == blockAt(session, 0)->id() && range.focus.blockId == blockAt(session, 1)->id(),
          "ctrl+a keypress should select whole document from paragraph");
}

void testCodeSelectAllAndCopy() {
  SettingsOverride preferMarkdown("editor/copyAsMarkdown", true);
  const QString body = "\tfirst  \n\n  second\n";
  for (const QString& fence : {QString("```"), QString("~~~~"), QString("````")}) {
    const QString block = fence + "bash extra\n" + body + "\n" + fence;
    const QString markdown = fence == "```" ? block : "before\n\n" + block;
    DocumentSession session;
    EditorController controller;
    EditorView view;
    controller.attach(&session, &view);
    session.setMarkdownText(markdown, false);
    view.setDocument(session.document());
    auto* code = session.document().root().children().back().get();
    HitTestResult hit;
    hit.zone = HitTestResult::Zone::Code;
    hit.blockId = hit.textNodeId = code->id();
    hit.textOffset = 2;
    controller.activateHit(hit);
    const auto all = [&] {
      sendKey(&view, Qt::Key_A, Qt::ControlModifier);
      return controller.selection().selection();
    };
    auto& clipboard = controller.clipboardController();
    const auto range = all();
    require(range.isSingleBlock() && range.startOffset() == 0 && range.endOffset() == body.size() &&
                !range.coversDocument(markdown.size()),
            "first Ctrl+A selects just the code body");
    require(clipboard.copy() && QApplication::clipboard()->text() == body &&
                !QApplication::clipboard()->mimeData()->hasFormat("text/markdown"),
            "ordinary copy preserves indentation, blank lines and trailing whitespace without Markdown");
    require(clipboard.copyAsMarkdown() && QApplication::clipboard()->text() == block,
            "explicit Markdown copy preserves both original fences and the full info string");
    controller.selection().setSelection({range.focus, range.anchor});
    require(clipboard.copy() && QApplication::clipboard()->text() == body, "reverse selection copies code");
    require(all().coversDocument(markdown.size()) && all().coversDocument(markdown.size()),
            "a full code selection expands to the document and stays there");
    require(clipboard.copy() && QApplication::clipboard()->text() == markdown,
            "document copy preserves Markdown even for a single fenced block");
    require(clipboard.cut() && session.markdownText().isEmpty(), "document cut must not leave the fence behind");
  }
}

void testCodeSelectionBoundaries() {
  DocumentSession session;
  EditorController controller;
  EditorView view;
  controller.attach(&session, &view);
  auto& selection = controller.selection();
  auto& clipboard = controller.clipboardController();
  const QString markdown = "```cpp\nfirst\n```\n\nmiddle\n\n~~~sh\nlast\n~~~\n\nend";
  session.setMarkdownText(markdown, false);
  view.setDocument(session.document());
  const auto first = blockAt(session, 0)->id();
  const auto last = blockAt(session, 2)->id();
  selection.setSelection({inlineCursor(first, 0, -1), inlineCursor(last, 4, -1)});
  require(clipboard.copyAsMarkdown() && QApplication::clipboard()->text() == markdown.section("\n\n", 0, 2),
          "a cross-block selection keeps both code blocks intact");
  require(controller.selectAll() && selection.selection().coversDocument(markdown.size()),
          "Ctrl+A never shrinks a cross-block selection into its last fence");
  selection.setSelection({inlineCursor(last, 3, -1), inlineCursor(last, 1, -1)});
  require(clipboard.copyAsMarkdown() && QApplication::clipboard()->text() == "as", "partial code stays partial");
  require(controller.selectAll() && clipboard.copy() && QApplication::clipboard()->text() == "last",
          "partial selection expands to code first");

  const QString empty = "before\n\n```\n```";
  session.setMarkdownText(empty, false);
  view.setDocument(session.document());
  selection.setCursorPosition(inlineCursor(blockAt(session, 1)->id(), 0, -1));
  require(controller.selectAll() && selection.selection().coversDocument(empty.size()),
          "an empty code block has no local text to select");

  session.setMarkdownText("    alpha\n        beta", false);
  view.setDocument(session.document());
  selection.setCursorPosition(inlineCursor(blockAt(session, 0)->id(), 1, -1));
  require(controller.selectAll() && clipboard.copy() && QApplication::clipboard()->text() == "alpha\n    beta",
          "indented code keeps only its own indentation");
}

void testHoverCopiesPointedCodeWithoutMovingSelection() {
  DocumentSession session;
  EditorController controller;
  EditorView view;
  controller.attach(&session, &view);
  view.resize(800, 480);
  session.setMarkdownText("```cpp\nfirst\n```\n\nmiddle\n\n~~~sh\n\tsecond  \n~~~", false);
  view.setDocument(session.document());
  view.show();
  QApplication::processEvents();
  const auto first = blockAt(session, 0)->id();
  const auto second = blockAt(session, 2)->id();
  HitTestResult hit;
  hit.zone = HitTestResult::Zone::Code;
  hit.blockId = hit.textNodeId = first;
  controller.activateHit(hit);
  const auto cursor = controller.selection().cursorPosition();
  auto* button = view.viewport()->findChild<QToolButton*>("codeCopyButton");
  require(button && button->focusPolicy() == Qt::NoFocus && !button->toolTip().isEmpty(),
          "copy button has a label and cannot take editor focus");
  const auto hover = [&](NodeId id) {
    const auto rect = view.blockLayoutForNode(id)->rect();
    const auto point = view.mapDocumentToViewport(rect.center());
    QMouseEvent move(QEvent::MouseMove, point, view.viewport()->mapToGlobal(point.toPoint()), Qt::NoButton,
                     Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(view.viewport(), &move);
    require(view.blockLayoutForNode(id)->rect() == rect, "hover must not reflow the block");
  };
  hover(first);
  auto* language = view.viewport()->findChild<QLineEdit*>("codeLanguageEditor");
  require(button->isVisible() && language && language->isVisible() &&
              !button->geometry().intersects(language->geometry()),
          "copy and language controls fit on a single-line block");
  hover(second);
  require(button->isVisible(), "hovering another code block moves the copy button");
  button->click();
  require(QApplication::clipboard()->text() == "\tsecond  " && controller.selection().cursorPosition() == cursor,
          "copy targets the hovered block without changing the caret");
  hover(blockAt(session, 1)->id());
  require(!button->isVisible(), "copy button hides over ordinary text");
  view.setEditingLocked(true);
  hover(first);
  require(button->isVisible() && !language->isVisible(), "read-only preview allows copying without editing");
  button->click();
  require(QApplication::clipboard()->text() == "first", "read-only copy targets the current block");
  QEvent leave(QEvent::Leave);
  QApplication::sendEvent(view.viewport(), &leave);
  require(!button->isVisible(), "copy button hides on leave");
}

void testCodeFencePartialSelectionCopyOmitsFencePrefix() {
  DocumentSession session;
  SelectionController selection;
  UndoStack undoStack;
  BrushQueue brushQueue;
  InputController input;
  ClipboardController clipboard;
  wireInput(input, session, selection, undoStack, brushQueue);
  wireClipboard(clipboard, session, selection, input);

  const QString code = QStringLiteral("alpha\nbeta\ngamma\n");
  session.setMarkdownText(QStringLiteral("```cpp\n%1```").arg(code), false);
  MarkdownNode* fence = blockAt(session, 0);
  SelectionRange range;
  range.anchor.blockId = fence->id();
  range.anchor.text.nodeId = fence->id();
  range.anchor.text.textOffset = 2; // inside "alpha"
  range.focus.blockId = fence->id();
  range.focus.text.nodeId = fence->id();
  range.focus.text.textOffset = 10; // inside "beta" region — partial, does not reach content end
  selection.setSelection(range);

  require(clipboard.copy(), "partial in-fence copy should work");
  const QString copied = QApplication::clipboard()->text();
  require(!copied.contains(QStringLiteral("```cpp")), "partial in-fence copy must NOT include the fence prefix");
  require(copied == code.mid(2, 10 - 2), "partial in-fence copy should be exactly the selected code text");
}

// Home/End inside a code fence navigate the CURRENT line, not the whole block: End jumps to the
// end of the current physical line (before its newline), Home to its start.
void testCodeFenceHomeEndNavigatesWithinLine() {
  DocumentSession session;
  SelectionController selection;
  UndoStack undoStack;
  BrushQueue brushQueue;
  InputController input;
  EditorView view;
  wireInput(input, session, selection, undoStack, brushQueue, &view);

  session.setMarkdownText(QStringLiteral("```cpp\nline one\nline two\nline three\n```"), false);
  MarkdownNode* fence = blockAt(session, 0);
  const QString literal = fence->literal();
  const int firstNl = literal.indexOf(QLatin1Char('\n'));
  const int secondNl = literal.indexOf(QLatin1Char('\n'), firstNl + 1);
  require(firstNl > 0 && secondNl > firstNl, "code fence literal should span at least three lines");
  const int lineMid = (firstNl + 1 + secondNl) / 2; // middle of the second line ("line two")

  setCursor(selection, fence, lineMid);
  QKeyEvent endKey(QEvent::KeyPress, Qt::Key_End, Qt::NoModifier);
  require(input.eventFilter(&view, &endKey), "End should be handled inside a code fence");
  require(selection.cursorPosition().text.textOffset == secondNl,
          "End should move to the current line end (before its newline), not the block end");

  setCursor(selection, fence, lineMid);
  QKeyEvent homeKey(QEvent::KeyPress, Qt::Key_Home, Qt::NoModifier);
  require(input.eventFilter(&view, &homeKey), "Home should be handled inside a code fence");
  require(selection.cursorPosition().text.textOffset == firstNl + 1,
          "Home should move to the current line start (after the previous newline), not the block start");
}

// Up/Down inside a code fence move one literal line at a time and preserve the horizontal column
// (goal column), instead of jumping out of the block. Uses two equal-length lines so a preserved
// column maps to an exact offset on each line.
void testCodeFenceUpDownMovesLineByLinePreservingColumn() {
  DocumentSession session;
  EditorView view;
  EditorController controller;
  controller.attach(&session, &view);

  session.setMarkdownText(QStringLiteral("```\nabcdefghij\nklmnopqrst\n```"), false);
  view.setDocument(session.document());
  MarkdownNode* fence = blockAt(session, 0);
  require(fence != nullptr && fence->type() == BlockType::CodeFence, "fixture should build a code fence");
  const QString literal = fence->literal(); // "abcdefghij\nklmnopqrst"
  const int firstNl = literal.indexOf(QLatin1Char('\n'));
  require(firstNl == 10, "first literal line should be 10 chars");

  // Caret at column 5 of line 0 (mid "abcde|fghij"). activateHit enters literal edit mode, which
  // rebuilds the layout — so fetch the BlockLayout fresh at each use rather than holding a pointer.
  HitTestResult hit;
  hit.zone = HitTestResult::Zone::Code;
  hit.blockId = fence->id();
  hit.textNodeId = fence->id();
  hit.textOffset = 5;
  controller.activateHit(hit);
  require(view.blockLayoutForNode(fence->id()) != nullptr, "code fence layout should be available");
  require(view.blockLayoutForNode(fence->id())->literalVisualLineCount(view.theme()) == 2,
          "fixture should expose two literal visual lines");

  require(pressKey(controller.inputController(), &view, Qt::Key_Down), "Down inside a code fence should be handled");
  CursorPosition cursor = controller.selection().cursorPosition();
  require(cursor.blockId == fence->id(), "Down should stay inside the code fence");
  require(view.blockLayoutForNode(fence->id())->literalVisualLineIndexForOffset(cursor.text.textOffset, view.theme()) ==
              1,
          "Down should move to the next literal visual line");
  require(cursor.text.textOffset == firstNl + 1 + 5, "Down should preserve the column on the next line");

  // Up returns to the original offset (goal column round-trips for equal-length lines).
  require(pressKey(controller.inputController(), &view, Qt::Key_Up), "Up inside a code fence should be handled");
  cursor = controller.selection().cursorPosition();
  require(cursor.blockId == fence->id(), "Up should stay inside the code fence");
  require(view.blockLayoutForNode(fence->id())->literalVisualLineIndexForOffset(cursor.text.textOffset, view.theme()) ==
              0,
          "Up should return to the first literal visual line");
  require(cursor.text.textOffset == 5, "Up should restore the original column");
}

// Up from the first literal line and Down from the last literal line leave the fence for the
// neighbouring block (the line-aware path falls through to the existing block-crossing behaviour).
void testCodeFenceUpDownLeavesBlockAtBoundaries() {
  DocumentSession session;
  EditorView view;
  EditorController controller;
  controller.attach(&session, &view);

  session.setMarkdownText(QStringLiteral("before\n\n```\nline one\nline two\n```\n\nafter"), false);
  view.setDocument(session.document());
  MarkdownNode* before = blockAt(session, 0);
  MarkdownNode* fence = blockAt(session, 1);
  MarkdownNode* after = blockAt(session, 2);
  require(before != nullptr && fence != nullptr && after != nullptr, "fixture should have before / fence / after");
  require(fence->type() == BlockType::CodeFence, "middle block should be the code fence");
  const QString literal = fence->literal(); // "line one\nline two"

  HitTestResult hit;
  hit.zone = HitTestResult::Zone::Code;
  hit.blockId = fence->id();
  hit.textNodeId = fence->id();
  hit.textOffset = 0; // start of the first literal line
  controller.activateHit(hit);
  require(pressKey(controller.inputController(), &view, Qt::Key_Up), "Up from the first line should be handled");
  require(controller.selection().cursorPosition().blockId == before->id(),
          "Up from the first literal line should leave the fence to the previous block");

  hit.textOffset = literal.size(); // end of the last literal line
  controller.activateHit(hit);
  require(pressKey(controller.inputController(), &view, Qt::Key_Down), "Down from the last line should be handled");
  require(controller.selection().cursorPosition().blockId == after->id(),
          "Down from the last literal line should leave the fence to the next block");
}

// Left/Right inside a code fence wrap at line boundaries: Right at a line end lands on the next
// line's start, Left at a line start lands on the previous line's end. (This already worked via the
// generic textOffset ± 1 path; the test locks it in.)
void testCodeFenceLeftRightWrapsAtLineBoundaries() {
  DocumentSession session;
  EditorView view;
  EditorController controller;
  controller.attach(&session, &view);

  session.setMarkdownText(QStringLiteral("```\nline one\nline two\n```"), false);
  view.setDocument(session.document());
  MarkdownNode* fence = blockAt(session, 0);
  const QString literal = fence->literal(); // "line one\nline two"
  const int firstNl = literal.indexOf(QLatin1Char('\n'));
  require(firstNl == 8, "first literal line should be 8 chars");

  HitTestResult hit;
  hit.zone = HitTestResult::Zone::Code;
  hit.blockId = fence->id();
  hit.textNodeId = fence->id();

  hit.textOffset = firstNl; // end of line 0 (just before the newline)
  controller.activateHit(hit);
  require(pressKey(controller.inputController(), &view, Qt::Key_Right), "Right at a line end should be handled");
  require(controller.selection().cursorPosition().text.textOffset == firstNl + 1,
          "Right at a line end should land on the next line start");

  hit.textOffset = firstNl + 1; // start of line 1
  controller.activateHit(hit);
  require(pressKey(controller.inputController(), &view, Qt::Key_Left), "Left at a line start should be handled");
  require(controller.selection().cursorPosition().text.textOffset == firstNl,
          "Left at a line start should land on the previous line end");
}

// Up/Down inside a math block move one literal source line at a time (the literal path is shared
// with code fences). Math always wraps and uses the math font, exercising that branch.
void testMathBlockUpDownMovesLineByLine() {
  DocumentSession session;
  EditorView view;
  EditorController controller;
  controller.attach(&session, &view);

  session.setMarkdownText(QStringLiteral("$$\na = b\n\\sum x\n$$"), false);
  view.setDocument(session.document());
  MarkdownNode* math = blockAt(session, 0);
  require(math != nullptr && math->type() == BlockType::MathBlock, "fixture should build a math block");
  const QString literal = math->literal(); // "a = b\n\\sum x"
  const int firstNl = literal.indexOf(QLatin1Char('\n'));
  require(firstNl > 0, "math literal should span two lines");

  HitTestResult hit;
  hit.zone = HitTestResult::Zone::Math;
  hit.blockId = math->id();
  hit.textNodeId = math->id();
  hit.textOffset = 1; // inside the first line
  controller.activateHit(hit);
  require(view.blockLayoutForNode(math->id()) != nullptr &&
              view.blockLayoutForNode(math->id())->literalVisualLineCount(view.theme()) >= 2,
          "math block should expose at least two literal visual lines");

  require(pressKey(controller.inputController(), &view, Qt::Key_Down), "Down inside a math block should be handled");
  const CursorPosition cursor = controller.selection().cursorPosition();
  require(cursor.blockId == math->id(), "Down should stay inside the math block");
  require(view.blockLayoutForNode(math->id())->literalVisualLineIndexForOffset(cursor.text.textOffset, view.theme()) ==
              1,
          "Down should move to the second math source line");
}

void testLongCodeFenceClickRetainsLayoutAndViewport() {
  const QString line = QStringLiteral("const auto value = calculate(42, \"markdown\"); // note\n");
  DocumentSession session;
  EditorView view;
  EditorController controller;
  controller.attach(&session, &view);
  view.setAttribute(Qt::WA_DontShowOnScreen);
  view.resize(1000, 700);
  session.setMarkdownText(QStringLiteral("before\n\n```cpp\n") + line.repeated(1500) + QStringLiteral("```\n\nafter"),
                          false);
  view.setDocument(session.document());
  view.show();
  QApplication::processEvents();
  const NodeId id = blockAt(session, 1)->id();
  const auto* original = view.blockLayoutForNode(id);
  const auto* shaping = &original->literalTextLayout(view.theme());
  // Keep the old capture buffer alive: a rebuilt highlighter cannot obtain the
  // same address from the allocator and accidentally pass this assertion.
  const auto highlights = original->codeHighlightSpans();
  require(!highlights.isEmpty(), "long fence should be syntax highlighted");
  const QString before = session.markdownText().toString();
  int selectionUpdates = 0;
  QObject::connect(&controller.selection(), &SelectionController::selectionChanged, [&] { ++selectionUpdates; });
  int column = 3;
  for (int row : {750, 751, 1100}) {
    // Separate click positions so Qt does not interpret the rapid sequence as
    // a double/triple click, whose selection semantics are deliberately different.
    column += 9;
    const qsizetype offset = row * line.size() + column;
    const auto caret = view.blockLayoutForNode(id)->literalVisualCursorRect(offset, view.theme());
    view.verticalScrollBar()->setValue(qRound(caret.top() - 240));
    QApplication::processEvents();
    const auto point = view.mapDocumentToViewport(caret.center());
    const auto expected = view.hitTest(point);
    require(expected.blockId == id && expected.textOffset == offset,
            "long fence target must round-trip to its source offset");
    const int scrollBefore = view.verticalScrollBar()->value();
    selectionUpdates = 0;
    QMouseEvent press(QEvent::MouseButtonPress, point, view.viewport()->mapToGlobal(point.toPoint()), Qt::LeftButton,
                      Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(view.viewport(), &press);
    QMouseEvent release(QEvent::MouseButtonRelease, point, view.viewport()->mapToGlobal(point.toPoint()),
                        Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(view.viewport(), &release);
    const auto* current = view.blockLayoutForNode(id);
    require(&current->literalTextLayout(view.theme()) == shaping, "caret clicks must retain the long source shaping");
    require(current->codeHighlightSpans().constData() == highlights.constData(),
            "caret clicks must retain existing syntax highlights");
    require(selectionUpdates == 1, "one click must publish only the clicked caret, without an intermediate end caret");
    require(controller.selection().cursorPosition().text.textOffset == offset,
            "click must activate the requested code offset");
    require(view.verticalScrollBar()->value() == scrollBefore,
            "clicking a visible code row must keep the viewport fixed");
  }
  require(session.markdownText().toString() == before, "caret clicks must preserve the source");
}

int main(int argc, char** argv) {
  if (qgetenv("QT_QPA_PLATFORM").isEmpty()) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
  }
  QApplication app(argc, argv);
#define RUN_TEST(test) runTest(#test, test)
  RUN_TEST(testClipboardBlockSelectionFallback);
  RUN_TEST(testCodeFenceSelectionCopyUsesLiteralOffsets);
  RUN_TEST(testCodeSelectAllAndCopy);
  RUN_TEST(testCodeSelectionBoundaries);
  RUN_TEST(testHoverCopiesPointedCodeWithoutMovingSelection);
  RUN_TEST(testCodeFenceSelectionCutDeletesLiteralOffsets);
  RUN_TEST(testCodeFencePartialSelectionCopyOmitsFencePrefix);
  RUN_TEST(testCodeFenceHomeEndNavigatesWithinLine);
  RUN_TEST(testCodeFenceUpDownMovesLineByLinePreservingColumn);
  RUN_TEST(testCodeFenceUpDownLeavesBlockAtBoundaries);
  RUN_TEST(testCodeFenceLeftRightWrapsAtLineBoundaries);
  RUN_TEST(testMathBlockUpDownMovesLineByLine);
  RUN_TEST(testLongCodeFenceClickRetainsLayoutAndViewport);
  RUN_TEST(testKeyboardNavigationBasics);
  RUN_TEST(testSelectAllContextSemantics);
#undef RUN_TEST
  QApplication::clipboard()->clear();
  return 0;
}
