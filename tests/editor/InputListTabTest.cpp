#include "document/DocumentSession.h"
#include "document/MarkdownNode.h"
#include "edit/UndoStack.h"
#include "editor/BrushQueue.h"
#include "editor/EditorController.h"
#include "editor/EditorView.h"
#include "editor/InputController.h"
#include "editor/SelectionController.h"

#include "EditorTestUtils.h"

#include <QApplication>
#include <QClipboard>
#include <QKeyEvent>
#include <QMouseEvent>

#include <iostream>

using namespace muffin;

// testListItemInput (lines 980-1003)
void testListItemInput() {
  DocumentSession session;
  SelectionController selection;
  UndoStack undoStack;
  BrushQueue brushQueue;
  InputController input;
  wireInput(input, session, selection, undoStack, brushQueue);

  session.setMarkdownText(QStringLiteral("- alpha\n- beta"), false);
  setCursor(selection, listItemAt(session, 0, 0), 5);
  require(input.insertText(QStringLiteral("!")), "unordered list item insert should edit item body");
  require(session.markdownText().toString() == QStringLiteral("- alpha!\n- beta"),
          "unordered list insert should preserve marker");
  require(selection.cursorPosition().blockId == listItemAt(session, 0, 0)->id(),
          "unordered list cursor block mismatch");
  require(selection.cursorPosition().text.textOffset == 6, "unordered list cursor offset mismatch");

  setSelection(selection, listItemAt(session, 0, 0), 1, 5);
  require(input.insertText(QStringLiteral("X")), "unordered list selection replace should edit item body");
  require(session.markdownText().toString() == QStringLiteral("- aX!\n- beta"),
          "unordered list selection replace mismatch");

  session.setMarkdownText(QStringLiteral("1. alpha\n2. beta"), false);
  setCursor(selection, listItemAt(session, 0, 0), 5);
  require(input.insertText(QStringLiteral("!")), "ordered list item insert should edit item body");
  require(session.markdownText().toString() == QStringLiteral("1. alpha!\n2. beta"),
          "ordered list insert should preserve marker");
}

// testListItemEditingCommands (lines 1005-1096)
void testListItemEditingCommands() {
  DocumentSession session;
  SelectionController selection;
  UndoStack undoStack;
  BrushQueue brushQueue;
  InputController input;
  wireInput(input, session, selection, undoStack, brushQueue);

  session.setMarkdownText(QStringLiteral("- alpha\n- beta"), false);
  setCursor(selection, listItemAt(session, 0, 0), 2);
  require(input.insertParagraphBreak(), "enter should split unordered list item");
  require(session.markdownText().toString() == QStringLiteral("- al\n- pha\n- beta"), "unordered list split mismatch");
  require(selection.cursorPosition().blockId == listItemAt(session, 0, 1)->id(),
          "unordered split cursor block mismatch");
  require(selection.cursorPosition().text.textOffset == 0, "unordered split cursor offset mismatch");
  EditTransaction listUndo = requireTextDeltaCommand(undoStack, "unordered list split should use text delta command");
  require(listUndo.textDeltaCommand().delta.insertedText.contains(QStringLiteral("\n- ")),
          "unordered list split delta inserted text mismatch");

  session.setMarkdownText(QStringLiteral("1. alpha\n2. beta"), false);
  setCursor(selection, listItemAt(session, 0, 0), 2);
  require(input.insertParagraphBreak(), "enter should split ordered list item");
  require(session.markdownText().toString() == QStringLiteral("1. al\n2. pha\n3. beta"), "ordered list split mismatch");
  listUndo = requireTextDeltaCommand(undoStack, "ordered list split should use text delta command");
  require(listUndo.textDeltaCommand().delta.insertedText.contains(QStringLiteral("\n2. ")),
          "ordered list split delta inserted text mismatch");

  session.setMarkdownText(QStringLiteral("- Plain text can mix **bold**\n- beta"), false);
  setSourceCursor(selection, listItemAt(session, 0, 0), QStringLiteral("Plain text can mix b").size(),
                  QStringLiteral("- Plain text can mix **b").size());
  require(input.insertParagraphBreak(), "enter inside strong inline list item should split wrapper");
  require(session.markdownText().toString() == QStringLiteral("- Plain text can mix **b**\n- **old**\n- beta"),
          "strong inline list wrapper split mismatch");

  session.setMarkdownText(QStringLiteral("- Plain text can mix *italic*\n- beta"), false);
  setSourceCursor(selection, listItemAt(session, 0, 0), QStringLiteral("Plain text can mix ita").size(),
                  QStringLiteral("- Plain text can mix *ita").size());
  require(input.insertParagraphBreak(), "enter inside emphasis inline list item should split wrapper");
  require(session.markdownText().toString() == QStringLiteral("- Plain text can mix *ita*\n- *lic*\n- beta"),
          "emphasis inline list wrapper split mismatch");

  session.setMarkdownText(QStringLiteral("- Plain text can mix ~~through~~\n- beta"), false);
  setSourceCursor(selection, listItemAt(session, 0, 0), QStringLiteral("Plain text can mix thr").size(),
                  QStringLiteral("- Plain text can mix ~~thr").size());
  require(input.insertParagraphBreak(), "enter inside strike inline list item should split wrapper");
  require(session.markdownText().toString() == QStringLiteral("- Plain text can mix ~~thr~~\n- ~~ough~~\n- beta"),
          "strike inline list wrapper split mismatch");

  session.setMarkdownText(QStringLiteral("- before `code` after\n- beta"), false);
  setSourceCursor(selection, listItemAt(session, 0, 0), QStringLiteral("before co").size(),
                  QStringLiteral("- before `co").size());
  require(input.insertParagraphBreak(), "enter inside code inline list item should split wrapper");
  require(session.markdownText().toString() == QStringLiteral("- before `co`\n- `de` after\n- beta"),
          "code inline list wrapper split mismatch");

  session.setMarkdownText(QStringLiteral("- before $x+y$ after\n- beta"), false);
  setSourceCursor(selection, listItemAt(session, 0, 0), QStringLiteral("before x").size(),
                  QStringLiteral("- before $x").size());
  require(input.insertParagraphBreak(), "enter inside math inline list item should split wrapper");
  require(session.markdownText().toString() == QStringLiteral("- before $x$\n- $+y$ after\n- beta"),
          "math inline list wrapper split mismatch");

  const QString separatedStrongList = QStringLiteral("- **first** middle **second**\n- beta");
  session.setMarkdownText(separatedStrongList, false);
  setSourceCursor(selection, listItemAt(session, 0, 0), QStringLiteral("first middle").size(),
                  QStringLiteral("- **first** middle").size());
  require(input.insertParagraphBreak(), "enter between separate strong spans should split list item");
  require(session.markdownText().toString() == QStringLiteral("- **first** middle\n- **second**\n- beta"),
          "list split must not pair separate strong spans across the cursor");

  session.setMarkdownText(QStringLiteral("- \n- beta"), false);
  setCursor(selection, listItemAt(session, 0, 0), 0);
  require(input.insertParagraphBreak(), "enter on empty list item should exit list");
  require(session.markdownText().toString() == QStringLiteral("\n\n- beta"), "empty list enter exit mismatch");

  session.setMarkdownText(QStringLiteral("- alpha\n- beta"), false);
  setCursor(selection, listItemAt(session, 0, 0), 0);
  require(input.deleteBackward(), "backspace at list start should exit top-level list item");
  require(session.markdownText().toString() == QStringLiteral("alpha\n- beta"),
          "top-level list backspace exit mismatch");

  session.setMarkdownText(QStringLiteral("- alpha\n- beta"), false);
  setCursor(selection, listItemAt(session, 0, 1), 0);
  require(input.indentListItem(), "tab should indent list item");
  require(session.markdownText().toString() == QStringLiteral("- alpha\n  - beta"), "list item indent mismatch");
  MarkdownNode* nestedList = firstChildOfType(listItemAt(session, 0, 0), BlockType::List);
  require(nestedList != nullptr && nestedList->children().size() == 1, "list indent should create a nested list");
  require(undoStack.canUndo(), "list indent should be undoable");

  nestedList = firstChildOfType(listItemAt(session, 0, 0), BlockType::List);
  setCursor(selection, childAt(nestedList, 0), 0);
  require(input.outdentListItem(), "shift-tab should outdent nested list item");
  require(session.markdownText().toString() == QStringLiteral("- alpha\n- beta"), "list item outdent mismatch");

  session.setMarkdownText(QStringLiteral("- alpha\n- beta"), false);
  setCursor(selection, listItemAt(session, 0, 0), 0);
  require(!input.indentListItem(), "first list item should not structurally indent without a previous sibling");
  require(session.markdownText().toString() == QStringLiteral("- alpha\n- beta"),
          "first list item structural indent should leave markdown unchanged");

  EditorView view;
  wireInput(input, session, selection, undoStack, brushQueue, &view);
  session.setMarkdownText(QStringLiteral("- alpha\n  - beta"), false);
  nestedList = firstChildOfType(listItemAt(session, 0, 0), BlockType::List);
  setCursor(selection, childAt(nestedList, 0), 0);
  QKeyEvent backtab(QEvent::KeyPress, Qt::Key_Backtab, Qt::ShiftModifier);
  require(input.eventFilter(&view, &backtab), "backtab key should outdent nested list item");
  require(session.markdownText().toString() == QStringLiteral("- alpha\n- beta"), "backtab key list outdent mismatch");
}

void testExitLastEmptyListItem() {
  DocumentSession session;
  SelectionController selection;
  UndoStack undoStack;
  BrushQueue brushQueue;
  InputController input;
  wireInput(input, session, selection, undoStack, brushQueue);

  // 2-item list: exit last empty item → paragraph after list
  session.setMarkdownText(QStringLiteral("- alpha\n- "), false);
  setCursor(selection, listItemAt(session, 0, 1), 0);
  require(input.insertParagraphBreak(), "enter on last empty list item should exit list");
  require(session.markdownText().toString() == QStringLiteral("- alpha\n\n"), "last empty list enter text mismatch");
  const auto& children = session.document().root().children();
  require(children.size() >= 2, "root should have at least 2 children after exit");
  require(children.at(1)->type() == BlockType::Paragraph, "second root child should be a paragraph");
  // Cursor should be in the paragraph
  require(selection.cursorPosition().isValid(), "cursor should be valid after exiting last list item");
  require(selection.cursorPosition().blockId == children.at(1)->id(), "cursor should be in trailing paragraph");

  // 3-item list matching user's exact scenario
  session.setMarkdownText(QStringLiteral("- 123\n- 123\n- "), false);
  setCursor(selection, listItemAt(session, 0, 2), 0);
  require(input.insertParagraphBreak(), "enter on last empty item in 3-item list should exit");
  require(session.markdownText().toString() == QStringLiteral("- 123\n- 123\n\n"),
          "3-item last empty enter text mismatch");
  const auto& children3 = session.document().root().children();
  require(children3.size() >= 2, "root should have at least 2 children after 3-item exit");
  require(children3.at(1)->type() == BlockType::Paragraph, "second root child should be paragraph after 3-item exit");
  require(selection.cursorPosition().isValid(), "cursor should be valid after 3-item exit");
  require(selection.cursorPosition().blockId == children3.at(1)->id(),
          "cursor should be in paragraph after 3-item exit");
}

void testListKeyboardBehavior() {
  DocumentSession session;
  SelectionController selection;
  UndoStack undoStack;
  BrushQueue brushQueue;
  InputController input;
  wireInput(input, session, selection, undoStack, brushQueue);

  session.setMarkdownText(QStringLiteral("1. alpha\n2. beta\n3. gamma"), false);
  setCursor(selection, listItemAt(session, 0, 1), 0);
  require(input.insertParagraphBreak(), "enter at ordered item start should insert empty item above");
  require(session.markdownText().toString() == QStringLiteral("1. alpha\n2. \n3. beta\n4. gamma"),
          "ordered start-enter should renumber following items");

  session.setMarkdownText(QStringLiteral("1. alpha\n2. beta\n3. gamma"), false);
  setCursor(selection, listItemAt(session, 0, 1), 2);
  require(input.insertParagraphBreak(), "enter in ordered item middle should split item");
  require(session.markdownText().toString() == QStringLiteral("1. alpha\n2. be\n3. ta\n4. gamma"),
          "ordered split should renumber following items");

  session.setMarkdownText(QStringLiteral("- [x] done"), false);
  setCursor(selection, listItemAt(session, 0, 0), 5);
  require(input.insertText(QStringLiteral("!")), "task item insert should edit task text only");
  require(session.markdownText().toString() == QStringLiteral("- [x] done!"),
          "task item insert should preserve checkbox marker");

  setCursor(selection, listItemAt(session, 0, 0), 5);
  require(input.insertParagraphBreak(), "enter at task item end should create unchecked task item");
  require(session.markdownText().toString() == QStringLiteral("- [x] done!\n- [ ] "),
          "task enter should create unchecked task item");

  session.setMarkdownText(QStringLiteral("- [x] done\n- [ ] next"), false);
  setCursor(selection, listItemAt(session, 0, 1), 0);
  require(input.deleteBackward(), "backspace at task item start should merge into previous item");
  require(session.markdownText().toString() == QStringLiteral("- [x] done next"),
          "task backspace merge should remove next checkbox");

  session.setMarkdownText(QStringLiteral("- [x] done\n- [ ] next"), false);
  setCursor(selection, listItemAt(session, 0, 0), 4);
  require(input.deleteForward(), "delete at task item end should merge next item");
  require(session.markdownText().toString() == QStringLiteral("- [x] done next"),
          "task delete merge should remove next checkbox");

  session.setMarkdownText(QStringLiteral("- alpha\n  - beta\n  - "), false);
  MarkdownNode* nestedList = firstChildOfType(listItemAt(session, 0, 0), BlockType::List);
  setCursor(selection, childAt(nestedList, 1), 0);
  require(input.insertParagraphBreak(), "enter on nested empty list item should outdent first");
  require(session.markdownText().toString() == QStringLiteral("- alpha\n  - beta\n- "),
          "nested empty enter should reduce one list level");
  setCursor(selection, listItemAt(session, 0, 1), 0);
  require(input.insertParagraphBreak(), "enter on top-level empty list item should exit list");
  require(session.markdownText().toString() == QStringLiteral("- alpha\n  - beta\n\n"),
          "top-level empty enter should exit list");
}

// testTabInRenderedTextInsertsZeroWidthSpace (lines 1098-1215)
void testTabInRenderedTextInsertsZeroWidthSpace() {
  DocumentSession session;
  SelectionController selection;
  UndoStack undoStack;
  BrushQueue brushQueue;
  InputController input;
  EditorView view;
  QVector<BrushQueue::RefreshRequest> tabRefreshes;
  QObject::connect(&brushQueue, &BrushQueue::refreshRequested,
                   [&tabRefreshes](BrushQueue::RefreshRequest request) { tabRefreshes.push_back(std::move(request)); });
  wireInput(input, session, selection, undoStack, brushQueue, &view);

  session.setMarkdownText(QStringLiteral("alpha"), false);
  setCursor(selection, blockAt(session, 0), 0);
  QKeyEvent shortcutTab(QEvent::ShortcutOverride, Qt::Key_Tab, Qt::NoModifier);
  require(!input.eventFilter(&view, &shortcutTab), "tab shortcut override should continue to keypress delivery");
  require(shortcutTab.isAccepted(), "tab shortcut override should reserve tab for rendered editor input");
  QKeyEvent tab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
  require(input.eventFilter(&view, &tab), "tab at paragraph start should insert a zero-width space");
  require(session.markdownText().toString() == QStringLiteral("​alpha"), "paragraph tab should insert U+200B");

  session.setMarkdownText(QStringLiteral("alphabeta"), false);
  setCursor(selection, blockAt(session, 0), 5);
  QKeyEvent middleTab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
  require(input.eventFilter(&view, &middleTab), "tab in middle of paragraph should insert a zero-width space");
  require(session.markdownText().toString() == QStringLiteral("alpha​beta"),
          "middle paragraph tab should insert U+200B");
  require(selection.cursorPosition().text.sourceOffset == QStringLiteral("alpha​").size(),
          "middle paragraph tab source offset mismatch");
  require(input.insertText(QStringLiteral("x")), "typing after middle paragraph tab should keep editing");
  require(session.markdownText().toString() == QStringLiteral("alpha​xbeta"),
          "typing after middle paragraph tab should preserve U+200B");

  session.setMarkdownText(QStringLiteral("## Title"), false);
  setCursor(selection, blockAt(session, 0), 2);
  QKeyEvent headingTab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
  require(input.eventFilter(&view, &headingTab), "tab in heading should insert a zero-width space");
  require(session.markdownText().toString() == QStringLiteral("## Ti​tle"),
          "heading tab should insert U+200B inside heading content");

  session.setMarkdownText(QStringLiteral("- alpha\n- beta"), false);
  setCursor(selection, listItemAt(session, 0, 1), 0);
  QKeyEvent listTab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
  require(input.eventFilter(&view, &listTab), "tab on list item should still indent structurally");
  require(session.markdownText().toString() == QStringLiteral("- alpha\n  - beta"),
          "list item tab should not fall back to plain spaces");
  require(!session.markdownText().toString().contains(QChar(0x200b)), "unordered list tab should not insert U+200B");
  brushQueue.flush();
  require(!tabRefreshes.isEmpty() && !tabRefreshes.last().fullLayoutDirty,
          "unordered list structural tab should not request full refresh");
  require(tabRefreshes.last().topLevelRangeDirty.isValid(),
          "unordered list structural tab should request top-level range refresh");

  session.setMarkdownText(QStringLiteral("- alpha\n- beta"), false);
  tabRefreshes.clear();
  setSourceCursor(selection, listItemAt(session, 0, 1), 2, QStringLiteral("- alpha\n- be").size());
  QKeyEvent listMiddleTab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
  require(input.eventFilter(&view, &listMiddleTab), "tab in middle of unordered list item should insert U+200B");
  require(session.markdownText().toString() == QStringLiteral("- alpha\n- be​ta"),
          "unordered list middle tab should not indent structurally");
  brushQueue.flush();
  require(maybeFirstChildOfType(listItemAt(session, 0, 0), BlockType::List) == nullptr,
          "unordered list middle tab should not create nested list structure");

  session.setMarkdownText(QStringLiteral("1. alpha\n2. beta"), false);
  tabRefreshes.clear();
  setSourceCursor(selection, listItemAt(session, 0, 1), 0, QStringLiteral("1. alpha\n2. ").size());
  QKeyEvent orderedListTab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
  require(input.eventFilter(&view, &orderedListTab), "tab on ordered list item should indent structurally");
  require(
      session.markdownText().toString() == QStringLiteral("1. alpha\n   1. beta"),
      "ordered list tab should nest under the previous item and restart numbering at 1 (3-space indent reaches the parent content column)");
  require(maybeFirstChildOfType(listItemAt(session, 0, 0), BlockType::List) != nullptr,
          "ordered list tab should create a real nested list, not a same-level sibling");
  require(!session.markdownText().toString().contains(QChar(0x200b)), "ordered list tab should not insert U+200B");
  brushQueue.flush();
  require(!tabRefreshes.isEmpty() && !tabRefreshes.last().fullLayoutDirty,
          "ordered list structural tab should not request full refresh");
  require(tabRefreshes.last().topLevelRangeDirty.isValid(),
          "ordered list structural tab should request top-level range refresh");

  session.setMarkdownText(QStringLiteral("1. alpha\n2. beta"), false);
  setSourceCursor(selection, listItemAt(session, 0, 1), 2, QStringLiteral("1. alpha\n2. be").size());
  QKeyEvent orderedListMiddleTab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
  require(input.eventFilter(&view, &orderedListMiddleTab), "tab in middle of ordered list item should insert U+200B");
  require(session.markdownText().toString() == QStringLiteral("1. alpha\n2. be​ta"),
          "ordered list middle tab should not indent structurally");

  session.setMarkdownText(QStringLiteral("- M0/M2 alpha\n- M3 beta"), false);
  tabRefreshes.clear();
  setSourceCursor(selection, listItemAt(session, 0, 0), 0, QStringLiteral("- ").size());
  QKeyEvent firstUnorderedListTab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
  require(input.eventFilter(&view, &firstUnorderedListTab),
          "tab at first unordered item content start should insert U+200B");
  require(session.markdownText().toString() == QStringLiteral("- ​M0/M2 alpha\n- M3 beta"),
          "first unordered item tab should fall back to content indentation");
  require(maybeFirstChildOfType(listItemAt(session, 0, 0), BlockType::List) == nullptr,
          "first unordered item tab should not create impossible nested list structure");

  session.setMarkdownText(QStringLiteral("1. M0/M2 alpha\n2. M3 beta"), false);
  setSourceCursor(selection, listItemAt(session, 0, 0), 0, QStringLiteral("1. ").size());
  QKeyEvent firstOrderedListTab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
  require(input.eventFilter(&view, &firstOrderedListTab),
          "tab at first ordered item content start should insert U+200B");
  require(session.markdownText().toString() == QStringLiteral("1. ​M0/M2 alpha\n2. M3 beta"),
          "first ordered item tab should fall back to content indentation");

  session.setMarkdownText(QStringLiteral("- alpha\n- beta"), false);
  setSourceCursor(selection, listItemAt(session, 0, 1), 1, QStringLiteral("- alpha\n- b").size());
  QKeyEvent unorderedVisualStartTab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
  require(input.eventFilter(&view, &unorderedVisualStartTab),
          "tab near unordered item visual start should indent structurally");
  require(session.markdownText().toString() == QStringLiteral("- alpha\n  - beta"),
          "unordered visual-start tab should indent item");

  session.setMarkdownText(QStringLiteral("1. alpha\n2. beta"), false);
  setSourceCursor(selection, listItemAt(session, 0, 1), 1, QStringLiteral("1. alpha\n2. b").size());
  QKeyEvent orderedVisualStartTab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
  require(input.eventFilter(&view, &orderedVisualStartTab),
          "tab near ordered item visual start should indent structurally");
  require(session.markdownText().toString() == QStringLiteral("1. alpha\n   1. beta"),
          "ordered visual-start tab should nest the item and restart at 1");

  DocumentSession realSession;
  EditorController controller;
  EditorView realView;
  realSession.setMarkdownText(QStringLiteral("alphabeta"), false);
  realView.resize(640, 360);
  realView.setDocument(realSession.document());
  controller.attach(&realSession, &realView);
  setSourceCursor(controller.selection(), blockAt(realSession, 0), 5, 5);
  QKeyEvent realShortcut(QEvent::ShortcutOverride, Qt::Key_Tab, Qt::NoModifier);
  QApplication::sendEvent(&realView, &realShortcut);
  require(realShortcut.isAccepted(), "real editor view should accept tab shortcut override");
  QKeyEvent realTab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
  QApplication::sendEvent(&realView, &realTab);
  require(realSession.markdownText().toString() == QStringLiteral("alpha​beta"),
          "real editor tab should insert U+200B in paragraph");
}

// testListTabFromRenderedClick (lines 1217-1310)
void testListTabFromRenderedClick() {
  DocumentSession session;
  EditorController controller;
  EditorView view;
  controller.attach(&session, &view);
  view.resize(720, 420);

  session.setMarkdownText(QStringLiteral("- alpha\n- beta"), false);
  view.setDocument(session.document());
  MarkdownNode* secondItem = listItemAt(session, 0, 1);
  const QRectF secondRect = view.nodeRect(secondItem->id());
  const QPointF unorderedStart(secondRect.left() + 4.0, secondRect.center().y());
  QMouseEvent unorderedPress(QEvent::MouseButtonPress, unorderedStart, QPointF(unorderedStart), Qt::LeftButton,
                             Qt::LeftButton, Qt::NoModifier);
  QApplication::sendEvent(view.viewport(), &unorderedPress);
  QMouseEvent unorderedRelease(QEvent::MouseButtonRelease, unorderedStart, QPointF(unorderedStart), Qt::LeftButton,
                               Qt::NoButton, Qt::NoModifier);
  QApplication::sendEvent(view.viewport(), &unorderedRelease);
  QKeyEvent unorderedTab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
  QApplication::sendEvent(&view, &unorderedTab);
  require(session.markdownText().toString() == QStringLiteral("- alpha\n  - beta"),
          "clicking unordered item start then tab should indent item");

  QKeyEvent unorderedBacktab(QEvent::KeyPress, Qt::Key_Backtab, Qt::ShiftModifier);
  QApplication::sendEvent(&view, &unorderedBacktab);
  require(session.markdownText().toString() == QStringLiteral("- alpha\n- beta"),
          "shift-tab after unordered indent should outdent item");

  session.setMarkdownText(QStringLiteral("1. alpha\n2. beta"), false);
  view.setDocument(session.document());
  MarkdownNode* orderedSecond = listItemAt(session, 0, 1);
  const QRectF orderedRect = view.nodeRect(orderedSecond->id());
  const QPointF orderedStart(orderedRect.left() + 4.0, orderedRect.center().y());
  QMouseEvent orderedPress(QEvent::MouseButtonPress, orderedStart, QPointF(orderedStart), Qt::LeftButton,
                           Qt::LeftButton, Qt::NoModifier);
  QApplication::sendEvent(view.viewport(), &orderedPress);
  QMouseEvent orderedRelease(QEvent::MouseButtonRelease, orderedStart, QPointF(orderedStart), Qt::LeftButton,
                             Qt::NoButton, Qt::NoModifier);
  QApplication::sendEvent(view.viewport(), &orderedRelease);
  QKeyEvent orderedTab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
  QApplication::sendEvent(&view, &orderedTab);
  require(session.markdownText().toString() == QStringLiteral("1. alpha\n   1. beta"),
          "clicking ordered item start then tab should nest and restart at 1");

  session.setMarkdownText(QStringLiteral("- alpha\n- beta"), false);
  view.setDocument(session.document());
  secondItem = listItemAt(session, 0, 1);
  const QRectF viewportRect = view.nodeRect(secondItem->id());
  const QPointF viewportStart(viewportRect.left() + 4.0, viewportRect.center().y());
  QMouseEvent viewportPress(QEvent::MouseButtonPress, viewportStart, QPointF(viewportStart), Qt::LeftButton,
                            Qt::LeftButton, Qt::NoModifier);
  QApplication::sendEvent(view.viewport(), &viewportPress);
  QMouseEvent viewportRelease(QEvent::MouseButtonRelease, viewportStart, QPointF(viewportStart), Qt::LeftButton,
                              Qt::NoButton, Qt::NoModifier);
  QApplication::sendEvent(view.viewport(), &viewportRelease);
  QKeyEvent viewportShortcut(QEvent::ShortcutOverride, Qt::Key_Tab, Qt::NoModifier);
  QApplication::sendEvent(view.viewport(), &viewportShortcut);
  require(viewportShortcut.isAccepted(), "viewport tab shortcut override should be accepted");
  QKeyEvent viewportTab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
  QApplication::sendEvent(view.viewport(), &viewportTab);
  require(session.markdownText().toString() == QStringLiteral("- alpha\n  - beta"),
          "viewport tab after list click should indent item");
  MarkdownNode* indentedViewportItem = listItemAt(session, 0, 0)->children().size() > 1
                                           ? childAt(firstChildOfType(listItemAt(session, 0, 0), BlockType::List), 0)
                                           : nullptr;
  require(indentedViewportItem != nullptr, "viewport tab should parse indented unordered item as nested list item");
  require(listDepthForItem(indentedViewportItem) == 2, "viewport tab should increase unordered list AST depth");
}

// Regression for a cmark-gfm divergence from CommonMark: a lone "-" that can be
// an empty list item must be parsed as a list item, not as a setext heading
// underline (commonmark-spec#95, commonmark.js#222).  Before the fix, pressing
// Tab on an empty middle list item turned the preceding item into a Setext H2.
void testIndentEmptyListItemDoesNotPromotePreviousToHeading() {
  DocumentSession session;
  SelectionController selection;
  UndoStack undoStack;
  BrushQueue brushQueue;
  InputController input;
  wireInput(input, session, selection, undoStack, brushQueue);

  // The user's exact scenario: an empty middle item is nested via Tab.
  session.setMarkdownText(QStringLiteral("- First item\n- \n- Second item with **bold** text"), false);
  setCursor(selection, listItemAt(session, 0, 1), 0);
  require(input.indentListItem(), "tab should indent the empty middle list item");
  require(session.markdownText().toString() == QStringLiteral("- First item\n  - \n- Second item with **bold** text"),
          "indenting an empty item should only add leading spaces");

  MarkdownNode* firstItem = listItemAt(session, 0, 0);
  require(maybeFirstChildOfType(firstItem, BlockType::Paragraph) != nullptr,
          "preceding item content must stay a paragraph after nesting an empty item");
  require(maybeFirstChildOfType(firstItem, BlockType::Heading) == nullptr,
          "preceding item must not be promoted to a setext heading");
  MarkdownNode* nestedList = maybeFirstChildOfType(firstItem, BlockType::List);
  require(nestedList != nullptr && nestedList->children().size() == 1, "nesting should create one empty child item");
  require(listDepthForItem(childAt(nestedList, 0)) == 2, "nested empty item should be at list depth 2");

  // The bug also reproduces when the source already contains a nested empty item
  // (e.g. re-opening a saved file) — the parser must not promote the parent.
  session.setMarkdownText(QStringLiteral("- First item\n  - \n- Second item with **bold** text\n- Third item"), false);
  MarkdownNode* parsedFirst = listItemAt(session, 0, 0);
  require(maybeFirstChildOfType(parsedFirst, BlockType::Heading) == nullptr,
          "parsed nested empty item must not promote its parent to a heading");
  require(maybeFirstChildOfType(parsedFirst, BlockType::List) != nullptr,
          "parsed nested empty item should be a nested list");

  // The empty nested item must remain editable: typing fills it instead of
  // re-triggering the misparse.
  setCursor(selection, childAt(maybeFirstChildOfType(parsedFirst, BlockType::List), 0), 0);
  require(input.insertText(QStringLiteral("nested")), "typing into the nested empty item should edit it");
  require(session.markdownText().toString() ==
              QStringLiteral("- First item\n  - nested\n- Second item with **bold** text\n- Third item"),
          "typing into nested empty item should keep the list structure");

  // Ordered lists share the bug shape: an empty nested "1." must not be turned
  // into a setext underline either (setext only uses "-" / "=", but guard the
  // structure regardless).
  session.setMarkdownText(QStringLiteral("1. First item\n2. \n3. Second item"), false);
  setCursor(selection, listItemAt(session, 0, 1), 0);
  require(input.indentListItem(), "tab should indent the empty ordered middle item");
  require(session.markdownText().toString() == QStringLiteral("1. First item\n   1. \n2. Second item"),
          "indenting empty ordered item should nest it and renumber the following sibling");
  require(maybeFirstChildOfType(listItemAt(session, 0, 0), BlockType::Heading) == nullptr,
          "ordered preceding item must not become a heading");

  // Multi-character setext underlines are NOT list markers and must keep working
  // (guards the cmark-gfm fix from weakening the Setext feature).
  session.setMarkdownText(QStringLiteral("Title\n====\n"), false);
  require(blockAt(session, 0)->type() == BlockType::Heading && blockAt(session, 0)->headingLevel() == 1,
          "'===' setext underline must still parse as a level-1 heading");
  session.setMarkdownText(QStringLiteral("Title\n----\n"), false);
  require(blockAt(session, 0)->type() == BlockType::Heading && blockAt(session, 0)->headingLevel() == 2,
          "'----' setext underline must still parse as a level-2 heading");
}

// Regression for the user-reported "press Tab on the trailing empty list item and its
// marker jumps onto the previous item's line" scenario. Historically an empty *trailing*
// item could be mis-resolved: cmark-gfm used to treat a bare "-" as a Setext H2 underline
// (fixed in 053dc90), which let the empty item's marker get absorbed by the preceding item.
// This locks in the corrected behaviour for the trailing case (the middle case is covered by
// testIndentEmptyListItemDoesNotPromotePreviousToHeading) and exercises the full pipeline:
// direct indent, real Tab key through the view, and typing into the newly nested item.
void testIndentTrailingEmptyListItem() {
  // --- "*" markers (the user's exact document: heading + 4-item list, 4th item empty) ---
  {
    DocumentSession session;
    SelectionController selection;
    UndoStack undoStack;
    BrushQueue brushQueue;
    InputController input;
    wireInput(input, session, selection, undoStack, brushQueue);

    session.setMarkdownText(QStringLiteral("# 123\n\n* 第一项\n* 第二项\n* 第三项\n* "), false);
    setCursor(selection, listItemAt(session, 1, 3), 0);
    require(input.indentListItem(), "tab should indent the trailing empty '*' list item");
    require(session.markdownText().toString() == QStringLiteral("# 123\n\n* 第一项\n* 第二项\n* 第三项\n  * "),
            "indenting trailing empty '*' item should only add leading spaces on its own line");
    require(!session.markdownText().toString().mid(0).contains(QStringLiteral("第三项*")),
            "trailing empty item marker must not be glued onto the previous item");

    MarkdownNode* thirdItem = listItemAt(session, 1, 2);
    require(maybeFirstChildOfType(thirdItem, BlockType::Heading) == nullptr,
            "preceding item must not become a heading after indenting the trailing empty item");
    MarkdownNode* nestedList = maybeFirstChildOfType(thirdItem, BlockType::List);
    require(nestedList != nullptr && nestedList->children().size() == 1,
            "indenting trailing empty '*' item should nest one empty child under the previous item");
    require(listDepthForItem(childAt(nestedList, 0)) == 2, "nested trailing empty item should be at list depth 2");

    // Typing into the now-nested empty item must land inside it, not in the previous item.
    setCursor(selection, childAt(nestedList, 0), 0);
    require(input.insertText(QStringLiteral("X")), "should be able to type into the nested empty item");
    require(session.markdownText().toString() == QStringLiteral("# 123\n\n* 第一项\n* 第二项\n* 第三项\n  * X"),
            "typing into nested trailing empty item should fill it in place");
  }

  // --- "-" markers (the variant the Setext fix targeted) ---
  {
    DocumentSession session;
    SelectionController selection;
    UndoStack undoStack;
    BrushQueue brushQueue;
    InputController input;
    wireInput(input, session, selection, undoStack, brushQueue);

    session.setMarkdownText(QStringLiteral("# 123\n\n- one\n- two\n- three\n- "), false);
    setCursor(selection, listItemAt(session, 1, 3), 0);
    require(input.indentListItem(), "tab should indent the trailing empty '-' list item");
    require(session.markdownText().toString() == QStringLiteral("# 123\n\n- one\n- two\n- three\n  - "),
            "indenting trailing empty '-' item should only add leading spaces on its own line");
    MarkdownNode* thirdItem = listItemAt(session, 1, 2);
    require(maybeFirstChildOfType(thirdItem, BlockType::Heading) == nullptr,
            "preceding '-' item must not become a Setext heading");
    require(maybeFirstChildOfType(thirdItem, BlockType::List) != nullptr,
            "indenting trailing empty '-' item should nest a child list");
  }

  // --- MIDDLE empty '*' item: the sibling of the trailing case.  Before the parser fix,
  //     empty "*"/"+" markers were non-interrupting, so indenting a middle empty "*" item
  //     was absorbed into the previous item just like the trailing case.  The existing
  //     middle-item regression test only covered "-", so cover "*" here. ---
  {
    DocumentSession session;
    SelectionController selection;
    UndoStack undoStack;
    BrushQueue brushQueue;
    InputController input;
    wireInput(input, session, selection, undoStack, brushQueue);

    session.setMarkdownText(QStringLiteral("* First item\n* \n* Second item"), false);
    setCursor(selection, listItemAt(session, 0, 1), 0);
    require(input.indentListItem(), "tab should indent the middle empty '*' list item");
    require(session.markdownText().toString() == QStringLiteral("* First item\n  * \n* Second item"),
            "indenting a middle empty '*' item should only add leading spaces on its own line");
    MarkdownNode* firstItem = listItemAt(session, 0, 0);
    require(maybeFirstChildOfType(firstItem, BlockType::Heading) == nullptr,
            "preceding '*' item must not become a Setext heading");
    MarkdownNode* nestedList = maybeFirstChildOfType(firstItem, BlockType::List);
    require(nestedList != nullptr && nestedList->children().size() == 1,
            "indenting a middle empty '*' item should nest one empty child");
    require(listDepthForItem(childAt(nestedList, 0)) == 2, "middle nested empty '*' item should be at list depth 2");
  }

  // --- Full pipeline: click the empty item in the rendered view and press a real Tab key ---
  {
    DocumentSession session;
    EditorController controller;
    EditorView view;
    controller.attach(&session, &view);
    view.resize(720, 420);
    session.setMarkdownText(QStringLiteral("# 123\n\n* 第一项\n* 第二项\n* 第三项\n* "), false);
    view.setDocument(session.document());

    MarkdownNode* emptyItem = listItemAt(session, 1, 3);
    const QRectF rect = view.nodeRect(emptyItem->id());
    require(rect.isValid(), "trailing empty list item should have a render rect");
    const QPointF pt(rect.left() + 6.0, rect.center().y());
    for (QEvent::Type t : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
      QMouseEvent me(t, pt, QPointF(pt), Qt::LeftButton, t == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton,
                     Qt::NoModifier);
      QApplication::sendEvent(view.viewport(), &me);
    }
    require(controller.selection().cursorPosition().blockId == emptyItem->id(),
            "clicking the trailing empty item should place the cursor in it, not the previous item");

    QKeyEvent tab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
    QApplication::sendEvent(&view, &tab);
    require(session.markdownText().toString() == QStringLiteral("# 123\n\n* 第一项\n* 第二项\n* 第三项\n  * "),
            "real Tab key on the rendered trailing empty item should nest it correctly");
    require(maybeFirstChildOfType(listItemAt(session, 1, 2), BlockType::List) != nullptr,
            "rendered Tab on trailing empty item should create a nested list");
  }
}

// Ordered-list Tab nests the item under its previous sibling (reaching the parent content column),
// restarts the child list at 1, and renumbers the now-vacated siblings that follow.
void testOrderedListTabNestsAndRestartsNumbering() {
  DocumentSession session;
  SelectionController selection;
  UndoStack undoStack;
  BrushQueue brushQueue;
  InputController input;
  wireInput(input, session, selection, undoStack, brushQueue);

  // Last item -> nested child; its "3." restarts at "1.".
  session.setMarkdownText(QStringLiteral("1. a\n2. b\n3. c"), false);
  setCursor(selection, listItemAt(session, 0, 2), 0);
  require(input.indentListItem(), "tab should indent the ordered item");
  require(session.markdownText().toString() == QStringLiteral("1. a\n2. b\n   1. c"),
          "ordered tab should nest the last item and restart its number at 1");
  require(maybeFirstChildOfType(listItemAt(session, 0, 1), BlockType::List) != nullptr,
          "ordered tab should create a nested list under the previous item");

  // Middle item -> vacated number refilled by renumbering the following sibling (3. -> 2.).
  session.setMarkdownText(QStringLiteral("1. a\n2. b\n3. c"), false);
  setCursor(selection, listItemAt(session, 0, 1), 0);
  require(input.indentListItem(), "tab should indent the middle ordered item");
  require(session.markdownText().toString() == QStringLiteral("1. a\n   1. b\n2. c"),
          "ordered tab on a middle item should nest it and renumber the following sibling to fill the gap");
}

// Shift+Tab outdents a nested ordered item back to the outer list's marker column and gives it the
// number that follows the outer item (the inverse of indent).
void testOrderedListShiftTabOutdentsAndRenumbers() {
  DocumentSession session;
  SelectionController selection;
  UndoStack undoStack;
  BrushQueue brushQueue;
  InputController input;
  wireInput(input, session, selection, undoStack, brushQueue);

  session.setMarkdownText(QStringLiteral("1. a\n   1. b"), false);
  MarkdownNode* nested = maybeFirstChildOfType(listItemAt(session, 0, 0), BlockType::List);
  require(nested != nullptr, "setup should have a nested ordered list");
  setCursor(selection, childAt(nested, 0), 0);
  require(input.outdentListItem(), "shift-tab should outdent the nested ordered item");
  require(session.markdownText().toString() == QStringLiteral("1. a\n2. b"),
          "ordered shift-tab should rejoin the outer list and take the next number");
}

// Backward-compat guard: unordered indent/outdent stay byte-identical to the historical behaviour
// (marker width 2 == default indentUnit, so delta = 2 either way; the max() changes nothing here).
void testUnorderedListIndentOutdentRoundTrip() {
  DocumentSession session;
  SelectionController selection;
  UndoStack undoStack;
  BrushQueue brushQueue;
  InputController input;
  wireInput(input, session, selection, undoStack, brushQueue);

  session.setMarkdownText(QStringLiteral("- alpha\n- beta"), false);
  setCursor(selection, listItemAt(session, 0, 1), 0);
  require(input.indentListItem(), "tab should indent the unordered item");
  require(session.markdownText().toString() == QStringLiteral("- alpha\n  - beta"),
          "unordered indent should remain a 2-space nested marker");
  MarkdownNode* nestedList = maybeFirstChildOfType(listItemAt(session, 0, 0), BlockType::List);
  require(nestedList != nullptr, "unordered indent should create a nested list");
  setCursor(selection, childAt(nestedList, 0), 0);
  require(input.outdentListItem(), "shift-tab should outdent the nested unordered item");
  require(session.markdownText().toString() == QStringLiteral("- alpha\n- beta"),
          "unordered outdent should restore the flat list");
}

// At the very start of a list item's content, Enter inserts an empty item above — but the caret
// must follow the original content into the NEXT item (the renumbered original), not land on the
// empty item above. The user's intent at content-start is "follow the content".
void testEnterAtListItemContentStartFollowsContent() {
  DocumentSession session;
  SelectionController selection;
  UndoStack undoStack;
  BrushQueue brushQueue;
  InputController input;
  wireInput(input, session, selection, undoStack, brushQueue);

  session.setMarkdownText(QStringLiteral("1. alpha\n2. beta\n3. gamma"), false);
  setCursor(selection, listItemAt(session, 0, 1), 0); // item "beta" content start
  require(input.insertParagraphBreak(), "enter at ordered item content start should insert an item above");
  require(session.markdownText().toString() == QStringLiteral("1. alpha\n2. \n3. beta\n4. gamma"),
          "ordered start-enter should renumber the following items");
  require(selection.cursorPosition().blockId == listItemAt(session, 0, 2)->id(),
          "cursor should follow the content into the next item (the renumbered original), not the empty item above");
  require(selection.cursorPosition().text.textOffset == 0, "cursor should sit at the next item's content start");

  session.setMarkdownText(QStringLiteral("- alpha\n- beta"), false);
  setCursor(selection, listItemAt(session, 0, 1), 0);
  require(input.insertParagraphBreak(), "enter at unordered item content start should insert an item above");
  require(session.markdownText().toString() == QStringLiteral("- alpha\n- \n- beta"),
          "unordered start-enter should keep the content in the following item");
  require(selection.cursorPosition().blockId == listItemAt(session, 0, 2)->id(),
          "cursor should follow the content into the next unordered item");
}

// Enter on an empty nested ordered item outdents one level, realigning to the outer marker column
// (not the old fixed-indentUnit removal that mis-nested ordered children) and renumbering the outer
// run after it (the same operation as Shift+Tab, shared via buildExitListItem -> buildOutdentListItem).
void testEnterOnEmptyNestedOrderedItemOutdentsAligned() {
  DocumentSession session;
  SelectionController selection;
  UndoStack undoStack;
  BrushQueue brushQueue;
  InputController input;
  wireInput(input, session, selection, undoStack, brushQueue);

  session.setMarkdownText(QStringLiteral("1. a\n   1. b\n   2. \n2. c"), false);
  MarkdownNode* nested = maybeFirstChildOfType(listItemAt(session, 0, 0), BlockType::List);
  require(nested != nullptr, "setup should have a nested ordered list under item 1");
  require(nested->children().size() >= 2, "nested list should have a content item and an empty item");
  setCursor(selection, childAt(nested, 1), 0); // empty nested item (the 2nd)
  require(input.insertParagraphBreak(), "enter on empty nested ordered item should outdent one level");
  require(
      session.markdownText().toString() == QStringLiteral("1. a\n   1. b\n2. \n3. c"),
      "empty nested ordered item Enter should rejoin the outer list aligned, renumbering the following '2. c' to '3. c'");
}

// Merging two adjacent list items must keep the previous item's child sublist. Regression: the
// delete range used to span the previous item's sublist, so backspace at "3." (after "2. / sub")
// deleted "2."'s entire sublist — the "whole child list vanishes" bug.
void testMergeListItemPreservesPreviousSublist() {
  DocumentSession session;
  SelectionController selection;
  UndoStack undoStack;
  BrushQueue brushQueue;
  InputController input;
  wireInput(input, session, selection, undoStack, brushQueue);

  session.setMarkdownText(QStringLiteral("1. 123\n2. 123\n   1. 282829\n3. 123\n   1. 123123\n   2. 123123\n   3. 123"),
                          false);
  setCursor(selection, listItemAt(session, 0, 2), 0); // top item 3, content start
  require(input.deleteBackward(), "backspace at item 3 start should merge it into item 2");
  const QString result = session.markdownText().toString();
  require(result.contains(QStringLiteral("282829")), "previous item's sublist (282829) must survive the merge");
  require(result.contains(QStringLiteral("123123")), "current item's sublist must survive the merge too");
  // The two top-level items (2. and 3.) merged into one, so the root list now has 2 items, not 3.
  const auto& rootKids = session.document().root().children();
  require(!rootKids.empty() && rootKids.at(0)->type() == BlockType::List, "root should hold one list");
  require(rootKids.at(0)->children().size() == 2, "top-level list should have 2 items after the merge");
}

// Backspacing an empty list item that follows a sibling with a multi-level sublist must retreat the
// caret to the END of that sibling's DEEPEST last line — walking down every nesting level — not stop
// at the sibling's own marker line. This is the recursive "find the deepest last item" behaviour.
void testBackspaceOnEmptySiblingRetreatsToDeepestSubItem() {
  DocumentSession session;
  SelectionController selection;
  UndoStack undoStack;
  BrushQueue brushQueue;
  InputController input;
  wireInput(input, session, selection, undoStack, brushQueue);

  // Item 1 owns a two-level sublist (sub a -> deep one / deep two); item 2 is empty.
  session.setMarkdownText(QStringLiteral("1. first\n   - sub a\n     - deep one\n     - deep two\n2. \n"), false);
  setCursor(selection, listItemAt(session, 0, 1), 0); // empty item 2, content start
  require(input.deleteBackward(), "backspace at empty item 2 should delete it");
  const QString result = session.markdownText().toString();
  require(result.contains(QStringLiteral("deep two")), "item 1's nested sublist must survive the delete");
  require(!result.contains(QStringLiteral("2. \n")), "the empty item 2 should be gone");

  MarkdownNode* subList = firstChildOfType(listItemAt(session, 0, 0), BlockType::List);
  require(subList != nullptr && !subList->children().empty(), "item 1 should still own its sublist");
  MarkdownNode* subSubList = firstChildOfType(subList->children().back().get(), BlockType::List);
  require(subSubList != nullptr && !subSubList->children().empty(), "sub-item should still own its sub-sublist");
  MarkdownNode* deepestLast = subSubList->children().back().get(); // "deep two"
  require(selection.cursorPosition().blockId == deepestLast->id(),
          "caret must retreat to item 1's deepest last sub-item, not its marker line");
}

// Merging adjacent list items must keep the current item's lazy continuation lines. Regression:
// the no-sublist delete range [curLineEnd, nextContentRealStart) spanned the continuation lines,
// so Delete at the end of "1. alpha /    beta" (merging with "2. gamma") permanently ate "beta".
void testMergeListItemPreservesLazyContinuation() {
  DocumentSession session;
  SelectionController selection;
  UndoStack undoStack;
  BrushQueue brushQueue;
  InputController input;
  wireInput(input, session, selection, undoStack, brushQueue);

  session.setMarkdownText(QStringLiteral("1. alpha\n   beta\n2. gamma"), false);

  // Delete at the end of item 1's last line merges item 2's text into the continuation line.
  // The item's lazy continuation makes visible != source offsets, so pin the source caret
  // (end of the "beta" line) the way a real click-to-position caret carries it.
  setSourceCursor(selection, listItemAt(session, 0, 0), QStringLiteral("alpha beta").size(),
                  QStringLiteral("1. alpha\n   beta").size());
  require(input.deleteForward(), "delete at item 1 end should merge item 2 into it");
  require(session.markdownText().toString() == QStringLiteral("1. alpha\n   beta gamma"),
          "forward merge must preserve the lazy continuation line 'beta'");

  // Backspace at item 2's start is the symmetric path (buildMergeWithPreviousListItem).
  session.setMarkdownText(QStringLiteral("1. alpha\n   beta\n2. gamma"), false);
  setCursor(selection, listItemAt(session, 0, 1), 0);
  require(input.deleteBackward(), "backspace at item 2 start should merge it into item 1");
  require(session.markdownText().toString() == QStringLiteral("1. alpha\n   beta gamma"),
          "backward merge must preserve the lazy continuation line 'beta'");
}

// Enter on an empty MIDDLE ordered item exits the item and splits the list in two; the following
// same-column run becomes a new list and must restart at 1 (it used to keep its literal numbers,
// rendering a second list starting at 4 right after a 2-item first list). The first Enter splits
// the item as usual (sibling, renumbered).
void testEnterEmptyMiddleOrderedItemSplitsListRestartsNumbering() {
  DocumentSession session;
  SelectionController selection;
  UndoStack undoStack;
  BrushQueue brushQueue;
  InputController input;
  wireInput(input, session, selection, undoStack, brushQueue);

  session.setMarkdownText(
      QStringLiteral(
          "1. First step\n2. Second step\n3. Third step\n   1. Nested ordered step\n   2. Another nested ordered step"),
      false);
  setCursor(selection, listItemAt(session, 0, 1), QStringLiteral("Second step").size());
  require(input.insertParagraphBreak(), "first enter should split item 2 into a new empty item");
  require(
      session.markdownText().toString() ==
          QStringLiteral(
              "1. First step\n2. Second step\n3. \n4. Third step\n   1. Nested ordered step\n   2. Another nested ordered step"),
      "first enter should insert an empty sibling and renumber the following run");
  require(input.insertParagraphBreak(), "second enter on the empty middle item should exit it");
  const QString split = session.markdownText().toString();
  require(
      split ==
          QStringLiteral(
              "1. First step\n2. Second step\n\n\n1. Third step\n   1. Nested ordered step\n   2. Another nested ordered step"),
      "exiting a middle empty ordered item must split into two lists with the second restarting at 1");
  // NOTE: cmark-gfm parses blank-line-separated same-marker ordered items as ONE loose list, so
  // the AST may hold a single List node here — the "two lists" contract is at the SOURCE level
  // (authored markers restart at 1), which the text assertion above locks. The nested sublist
  // under the renumbered item keeps its own 1-based numbering (also locked above).
  require(selection.cursorPosition().isValid(), "cursor should stay valid after exiting the item");

  // A following run already separated by a blank line keeps its authored numbers.
  session.setMarkdownText(QStringLiteral("1. a\n2. \n\n7. z"), false);
  setCursor(selection, listItemAt(session, 0, 1), 0);
  require(input.insertParagraphBreak(), "enter on empty item before a blank-separated run should exit");
  require(session.markdownText().toString() == QStringLiteral("1. a\n\n\n\n7. z"),
          "an already-separated following list must keep its authored number 7");
}

void testTopLevelShiftTabExitsListAndKeepsCaret() {
  const QString preceding = QStringLiteral("* 1\n* 2\n* 3\n* 4\n* 5\n");
  const QString original = preceding + QStringLiteral("* 123");
  for (const qsizetype offset : {0, 1, 3}) {
    DocumentSession session;
    EditorController controller;
    EditorView view;
    controller.attach(&session, &view);
    view.resize(640, 420);
    session.setMarkdownText(original, false);
    view.setDocument(session.document());
    setSourceCursor(controller.selection(), listItemAt(session, 0, 5), offset, preceding.size() + 2 + offset);
    QKeyEvent backtab(QEvent::KeyPress, Qt::Key_Backtab, Qt::ShiftModifier);
    QApplication::sendEvent(&view, &backtab);

    require(session.markdownText().toString() == preceding + QStringLiteral("\n123"),
            "top-level Shift+Tab must separate the paragraph from the preceding list");
    const auto& blocks = session.document().root().children();
    require(blocks.size() == 2 && blocks[0]->type() == BlockType::List && blocks[0]->children().size() == 5 &&
                blocks[1]->type() == BlockType::Paragraph,
            "outdented text must be a root paragraph rather than a lazy list continuation");
    require(controller.selection().cursorPosition().blockId == blocks[1]->id() &&
                controller.selection().cursorPosition().text.textOffset == offset,
            "Shift+Tab must retain the caret's position in the text");
    controller.undo();
    require(session.markdownText().toString() == original &&
                controller.selection().cursorPosition().text.textOffset == offset,
            "undo restores the list item and caret");
    controller.redo();
    require(session.markdownText().toString() == preceding + QStringLiteral("\n123") &&
                controller.selection().cursorPosition().text.textOffset == offset,
            "redo restores the paragraph and caret");

    QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    QApplication::sendEvent(&view, &enter);
    QString split = QStringLiteral("123");
    split.insert(offset, QStringLiteral("\n\n"));
    require(session.markdownText().toString() == preceding + QLatin1Char('\n') + split,
            "Enter at the retained caret splits plain text without continuing the list");
    controller.undo();

    // Follow the reported sequence: continue from the end of the plain text.
    setCursor(controller.selection(), blockAt(session, 1), 3);
    QApplication::sendEvent(&view, &enter);
    require(session.markdownText().toString() == preceding + QStringLiteral("\n123\n\n"),
            "Enter after leaving the list must create a paragraph without a list marker");
    require(controller.inputController().insertText(QStringLiteral("plain")), "typing after Enter remains editable");
    require(session.markdownText().toString() == preceding + QStringLiteral("\n123\n\nplain"),
            "typing after Enter must stay outside the list");
  }
}

void testTopLevelOutdentParagraphBoundaries() {
  struct Case {
    QString original;
    int item;
    QString expected;
    int paragraph;
  };
  const Case cases[] = {
      {"* 123", 0, "123", 0},
      {"* 123\n* after", 0, "123\n* after", 0},
      {"* before\n* 123\n* after", 1, "* before\n\n123\n* after", 1},
      {"* before\n\n* 123", 1, "* before\n\n123", 1},
      {"* before\n* 123\n", 1, "* before\n\n123\n", 1},
      {"1. before\n2. 123", 1, "1. before\n\n123", 1},
      {"1. 123\n2. after", 0, "123\n\n2. after", 0},
      {"1. before\n2. 123\n3. after", 1, "1. before\n\n123\n\n3. after", 1},
      {"1. before\n2. 123\n\n3. after", 1, "1. before\n\n123\n\n3. after", 1},
      {"- [x] before\n- [ ] 123", 1, "- [x] before\n\n123", 1},
      {"+ before\n+ **123**", 1, "+ before\n\n**123**", 1},
  };
  for (const auto& c : cases) {
    DocumentSession session;
    SelectionController selection;
    UndoStack undoStack;
    BrushQueue brushQueue;
    InputController input;
    wireInput(input, session, selection, undoStack, brushQueue);
    session.setMarkdownText(c.original, false);
    setSourceCursor(selection, listItemAt(session, 0, c.item), 1, c.original.indexOf("123") + 1);
    require(input.outdentListItem(), "top-level outdent handles each list position and marker");
    require(session.markdownText().toString() == c.expected,
            QStringLiteral("outdent paragraph separators mismatch for %1").arg(c.original));
    const auto* paragraph = blockAt(session, c.paragraph);
    require(paragraph->type() == BlockType::Paragraph && selection.cursorPosition().blockId == paragraph->id() &&
                selection.cursorPosition().text.textOffset == 1 &&
                selection.cursorPosition().text.sourceOffset == c.expected.indexOf("123") + 1,
            "outdent retains the visible and source caret within a standalone paragraph");
    require(input.insertText(QStringLiteral("X")), "outdented paragraph accepts inline editing");
    QString typed = c.expected;
    typed.insert(c.expected.indexOf("123") + 1, "X");
    require(session.markdownText().toString() == typed, "typing after outdent preserves surrounding text and markup");
  }
}

void testIndentOutdentMovesWholeItem() {
  struct Case {
    QString original;
    QString indented;
  };
  const Case cases[] = {
      {"- alpha\n- beta\n  - child\n- gamma", "- alpha\n  - beta\n    - child\n- gamma"},
      {"1. alpha\n2. beta\n   1. child\n3. gamma", "1. alpha\n   1. beta\n      1. child\n2. gamma"},
      {"9. alpha\n10. beta\n    1. child\n11. gamma", "9. alpha\n   1. beta\n      1. child\n10. gamma"},
      {"- [x] alpha\n- [ ] beta\n  - [x] child\n- [ ] gamma",
       "- [x] alpha\n  - [ ] beta\n    - [x] child\n- [ ] gamma"},
      {"- alpha\n- beta\n  continued\n- gamma", "- alpha\n  - beta\n    continued\n- gamma"},
      {"- alpha\n- **beta**\n- gamma", "- alpha\n  - **beta**\n- gamma"},
      {"- alpha\n- beta\n\n  second paragraph\n\n  ```txt\n  code\n  ```\n- gamma",
       "- alpha\n  - beta\n\n    second paragraph\n\n    ```txt\n    code\n    ```\n- gamma"},
  };
  for (const auto& c : cases) {
    DocumentSession session;
    EditorController controller;
    EditorView view;
    controller.attach(&session, &view);
    session.setMarkdownText(c.original, false);
    setSourceCursor(controller.selection(), listItemAt(session, 0, 1), 2, c.original.indexOf("beta") + 2);
    require(controller.inputController().indentListItem(), "Tab should indent the item");
    require(session.markdownText().toString() == c.indented,
            QStringLiteral("Tab must move the whole item, retaining its descendants: %1 -> %2")
                .arg(c.original, session.markdownText().toString()));
    const auto cursor = controller.selection().cursorPosition();
    require(cursor.text.textOffset == 2 && cursor.text.sourceOffset == c.indented.indexOf("beta") + 2,
            "Tab must retain the caret inside inline markup");
    require(controller.inputController().outdentListItem(), "Shift+Tab should move the entire item back");
    require(session.markdownText().toString() == c.original,
            "indent/outdent should preserve all child blocks and continuation lines");
    controller.undo();
    require(session.markdownText().toString() == c.indented, "undo outdent should restore the nested item");
    controller.undo();
    require(session.markdownText().toString() == c.original, "undo indent should restore the original item");
    controller.redo();
    require(session.markdownText().toString() == c.indented, "redo should move the whole item again");
  }
}

void testIndentOutdentRetainsMultilineCaret() {
  const QString original = QStringLiteral("- alpha\n- beta\n  continued\n- gamma");
  const QString indented = QStringLiteral("- alpha\n  - beta\n    continued\n- gamma");
  DocumentSession session;
  SelectionController selection;
  UndoStack undo;
  BrushQueue brush;
  InputController input;
  wireInput(input, session, selection, undo, brush);
  session.setMarkdownText(original, false);
  setSourceCursor(selection, listItemAt(session, 0, 1), 8, original.indexOf("continued") + 3);
  require(input.indentListItem(), "Tab should indent an item with the caret in its continuation line");
  require(session.markdownText().toString() == indented &&
              selection.cursorPosition().text.sourceOffset == indented.indexOf("continued") + 3,
          "Tab should keep the source caret at the same word in a continuation line");
  require(input.outdentListItem(), "Shift+Tab should outdent the multiline item");
  require(session.markdownText().toString() == original &&
              selection.cursorPosition().text.sourceOffset == original.indexOf("continued") + 3,
          "Shift+Tab should retain the multiline source caret");
}

void testTaskListEnterKeepsCaretAfterCheckboxAndTypingWorks() {
  DocumentSession session;
  EditorView view;
  EditorController controller;
  controller.attach(&session, &view);
  view.resize(800, 400);

  session.setMarkdownText(QStringLiteral("- [x] 待办事项\n- [ ] 待办事项2"), false);
  view.setDocument(session.document());
  MarkdownNode* second = listItemAt(session, 0, 1);
  require(second && second->isTaskItem(), "second item should be a task item");

  const qsizetype endOffset = session.markdownText().size();
  setSourceCursor(controller.selection(), second, 5, endOffset);
  view.setSelectionRange(controller.selection().selection());

  require(controller.inputController().insertParagraphBreak(),
          "Enter at end of task item should create a new unchecked task item");
  const QString afterEnter = QStringLiteral("- [x] 待办事项\n- [ ] 待办事项2\n- [ ] ");
  require(session.markdownText().toString() == afterEnter, "Enter should append '- [ ] '");

  MarkdownNode* third = listItemAt(session, 0, 2);
  require(third && third->isTaskItem(), "new empty task item should parse as task item");
  const CursorPosition caret = controller.selection().cursorPosition();
  require(!caret.afterBlock, "caret must stay inside the new task item, not jump out of the list");
  require(caret.blockId == third->id(), "caret blockId must be the newly created task item");
  require(caret.text.sourceOffset == afterEnter.size(),
          "caret sourceOffset must sit after '- [ ] ', not before '[ ] '");

  const BlockLayout* thirdLayout = view.blockLayoutForNode(third->id());
  if (!thirdLayout) {
    QApplication::processEvents();
    thirdLayout = view.blockLayoutForNode(third->id());
  }
  require(thirdLayout && thirdLayout->contentSourceStart() == afterEnter.size(),
          QStringLiteral("empty task item layout contentSourceStart=%1 expected=%2")
              .arg(thirdLayout ? thirdLayout->contentSourceStart() : -1)
              .arg(afterEnter.size()));

  // Typing immediately after Enter must insert text after '- [ ] ', never between '- ' and '[ ] '.
  require(controller.inputController().insertText(QStringLiteral("待办事项3")),
          "typing into newly created task item should succeed");
  require(session.markdownText().toString() == QStringLiteral("- [x] 待办事项\n- [ ] 待办事项2\n- [ ] 待办事项3"),
          "typed text must appear after '- [ ] '");

  // Backspace on a sole empty task item should remove the whole '- [ ] ', leaving no stray '[ ] '.
  session.setMarkdownText(QStringLiteral("- [ ] "), false);
  view.setDocument(session.document());
  MarkdownNode* sole = listItemAt(session, 0, 0);
  require(sole && sole->isTaskItem(), "sole empty task item should parse as task item");
  setSourceCursor(controller.selection(), sole, 0, 6);
  require(controller.inputController().deleteBackward(), "Backspace on sole empty task item should exit list");
  require(session.markdownText().toString().isEmpty(),
          "Backspace on sole empty task item must remove '- [ ] ' completely without leaving '[ ] '");
}

int main(int argc, char** argv) {
  if (qgetenv("QT_QPA_PLATFORM").isEmpty()) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
  }
  QApplication app(argc, argv);
#define RUN_TEST(test) runTest(#test, test)
  RUN_TEST(testTopLevelShiftTabExitsListAndKeepsCaret);
  RUN_TEST(testTopLevelOutdentParagraphBoundaries);
  RUN_TEST(testIndentOutdentMovesWholeItem);
  RUN_TEST(testIndentOutdentRetainsMultilineCaret);
  RUN_TEST(testListItemInput);
  RUN_TEST(testListItemEditingCommands);
  RUN_TEST(testExitLastEmptyListItem);
  RUN_TEST(testListKeyboardBehavior);
  RUN_TEST(testTabInRenderedTextInsertsZeroWidthSpace);
  RUN_TEST(testListTabFromRenderedClick);
  RUN_TEST(testIndentEmptyListItemDoesNotPromotePreviousToHeading);
  RUN_TEST(testIndentTrailingEmptyListItem);
  RUN_TEST(testOrderedListTabNestsAndRestartsNumbering);
  RUN_TEST(testOrderedListShiftTabOutdentsAndRenumbers);
  RUN_TEST(testUnorderedListIndentOutdentRoundTrip);
  RUN_TEST(testEnterAtListItemContentStartFollowsContent);
  RUN_TEST(testEnterOnEmptyNestedOrderedItemOutdentsAligned);
  RUN_TEST(testEnterEmptyMiddleOrderedItemSplitsListRestartsNumbering);
  RUN_TEST(testMergeListItemPreservesPreviousSublist);
  RUN_TEST(testMergeListItemPreservesLazyContinuation);
  RUN_TEST(testBackspaceOnEmptySiblingRetreatsToDeepestSubItem);
  RUN_TEST(testTaskListEnterKeepsCaretAfterCheckboxAndTypingWorks);
#undef RUN_TEST
  QApplication::clipboard()->clear();
  return 0;
}
