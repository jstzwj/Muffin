#include "EditorViewTestUtils.h"

#include "render/TextLayout.h"
#include "theme/CssThemeMapper.h"
#include <QPainter>
#include <QTextOption>
#include <QScrollBar>
#include <QEventLoop>
#include <QTimer>

using namespace muffin;

void testWrappedParagraphMarginHits() {
  DocumentSession session;
  EditorView view;
  view.resize(540, 600);
  const QString text = QStringLiteral("本测试段落用于验证长文本自动折行后的光标位置。").repeated(8);
  session.setMarkdownText(text + QStringLiteral("\n\nNext"), false);
  view.setDocument(session.document());
  const auto* block = view.blockLayoutForNode(blockAt(session, 0)->id());
  const auto* next = view.blockLayoutForNode(blockAt(session, 1)->id());
  const auto* layout = block->inlineLayout();
  require(layout->visualLineCount() >= 3, "fixture must wrap");
  const auto hit = [&](qreal x, qreal y) { return view.hitTest(view.mapDocumentToViewport(QPointF(x, y))); };
  const qreal left = block->rect().left() - 3;
  const qreal right = block->rect().right() + 8;
  for (int i = 0; i < layout->visualLineCount(); ++i) {
    const qreal y = block->inlineTextOrigin().y() + layout->visualLineRect(i).center().y();
    for (const qreal x : {left, right}) {
      const auto result = hit(x, y);
      require(result.blockId == block->nodeId() &&
                  result.sourceOffset == layout->sourceOffsetAtVisualLineX(i, x - block->inlineTextOrigin().x()),
              "a margin hit must stay on the clicked visual line");
      require(qAbs(result.cursorRect.center().y() - y) < 1, "the painted caret must stay on the clicked row");
    }
  }
  const qreal gap = next->rect().top() - block->rect().bottom();
  require(gap > 0, "fixture must have an inter-paragraph gap");
  require(hit(right, block->rect().bottom() + gap / 4).sourceOffset == text.size(),
          "upper gap belongs to the last row of the long paragraph");
  require(hit(left, next->rect().top() - gap / 4).blockId == next->nodeId(), "lower gap belongs to the next paragraph");
}

void testClickAfterTextStopsBeforeLineBreak() {
  SettingsOverride singleNewline("markdown/breakOnSingleNewline", true);
  const QString first = QStringLiteral(
      "Markdown paragraphs are separated by blank lines. Soft line breaks normally stay inside the same paragraph.");
  const QString second = QStringLiteral("This line follows a soft break.");
  for (const QString& separator : {QStringLiteral("\n"), QStringLiteral("  \n"), QStringLiteral("\\\n")}) {
    DocumentSession session;
    EditorController controller;
    EditorView view;
    controller.attach(&session, &view);
    view.resize(700, 400);
    view.show();
    session.setMarkdownText(first + separator + second + QStringLiteral("\n\nNext paragraph."), false);
    view.setDocument(session.document());
    QApplication::processEvents();
    MarkdownNode* paragraph = blockAt(session, 0);
    SelectionRange selected;
    selected.anchor.blockId = selected.focus.blockId = paragraph->id();
    selected.anchor.text.nodeId = selected.focus.text.nodeId = paragraph->id();
    selected.anchor.text.textOffset = selected.anchor.text.sourceOffset = 0;
    selected.focus.text.textOffset = selected.focus.text.sourceOffset = first.size();
    controller.selection().setSelection(selected);
    const auto* block = view.blockLayoutForNode(paragraph->id());
    const auto* text = block->inlineLayout();
    require(text->visualLineCount() >= 3, "first source line wraps before the following source line");
    const qsizetype nextLineStart = first.size() + separator.size();
    const QRectF nextLine = text->cursorRectForSourceOffset(nextLineStart).translated(block->inlineTextOrigin());
    const auto nextLineHit = view.hitTest(view.mapDocumentToViewport(nextLine.center()));
    require(nextLineHit.sourceOffset == nextLineStart, "clicking the following row still reaches its first character");
    const QRectF lineEnd = text->cursorRectForSourceOffset(first.size()).translated(block->inlineTextOrigin());
    const QPointF point = view.mapDocumentToViewport(QPointF(lineEnd.left() + 90, lineEnd.center().y()));
    const auto hit = view.hitTest(point);
    require(hit.sourceOffset == first.size(),
            QStringLiteral("line-end click before break %1: source=%2 expected=%3 caretY=%4 expectedY=%5")
                .arg(separator.toHtmlEscaped())
                .arg(hit.sourceOffset)
                .arg(first.size())
                .arg(hit.cursorRect.top())
                .arg(lineEnd.top()));
    require(qAbs(hit.cursorRect.top() - lineEnd.top()) < 0.01, "hit caret stays on the clicked row");
    const auto restored = view.hitForCursorPosition(hit.cursorPosition());
    require(qAbs(restored.cursorRect.top() - lineEnd.top()) < 0.01,
            "restoring the clicked caret must not jump to the next row");
    QMouseEvent press(QEvent::MouseButtonPress, point, point, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(view.viewport(), &press);
    QMouseEvent release(QEvent::MouseButtonRelease, point, point, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(view.viewport(), &release);
    require(controller.selection().selection().isCollapsed(), "line-end click clears the old selection");
    require(controller.inputController().insertText(QStringLiteral("!")), "typing at clicked line end succeeds");
    require(session.markdownText().toString() ==
                first + QStringLiteral("!") + separator + second + QStringLiteral("\n\nNext paragraph."),
            "typing after line-end click appends to the clicked line and preserves its break");
  }
}

void testCrossBlockClickPreservesScreenPosition() {
  DocumentSession session;
  EditorController controller;
  EditorView view;
  controller.attach(&session, &view);
  view.resize(700, 400);
  view.show();
  session.setMarkdownText(QStringLiteral("before **").append(QStringLiteral("wide ").repeated(25)) +
                              QStringLiteral("** after\n\n") + QStringLiteral("target ").repeated(40) +
                              QStringLiteral("\n\n") + QStringLiteral("tail\n\n").repeated(30),
                          false);
  view.setDocument(session.document());
  QApplication::processEvents();
  MarkdownNode* a = blockAt(session, 0);
  MarkdownNode* b = blockAt(session, 1);
  setCursor(controller.selection(), a, 15);
  const BlockLayout* block = view.blockLayoutForNode(b->id());
  const QPointF click =
      view.mapDocumentToViewport(block->rect().topLeft() + block->inlineLayout()->cursorRect(25).center());
  const auto before = view.hitTest(click);
  QMouseEvent press(QEvent::MouseButtonPress, click, click, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
  QApplication::sendEvent(view.viewport(), &press);
  const QPointF after = view.mapDocumentToViewport(view.effectiveCursorRect().center());
  require(qAbs(after.y() - click.y()) < 2, "cross-block plain-text caret should remain on the clicked line");
  require(controller.selection().cursorPosition().text.sourceOffset == before.sourceOffset,
          "cross-block click should preserve the clicked source offset");

  // Clicking a visible line near the top edge must not invoke keyboard comfort-margin scrolling.
  setCursor(controller.selection(), a, 15);
  const QRectF target = view.hitForCursorPosition(before.cursorPosition()).cursorRect;
  view.verticalScrollBar()->setValue(qRound(target.top() - 4));
  const QPointF edgeClick = view.mapDocumentToViewport(target.center());
  const int scrollBefore = view.verticalScrollBar()->value();
  QMouseEvent release(QEvent::MouseButtonRelease, click, click, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
  QApplication::sendEvent(view.viewport(), &release);
  QMouseEvent edgePress(QEvent::MouseButtonPress, edgeClick, edgeClick, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
  QApplication::sendEvent(view.viewport(), &edgePress);
  require(view.verticalScrollBar()->value() == scrollBefore,
          "clicking a visible line near the viewport edge must not scroll it away from the pointer");
  QApplication::processEvents();
  require(view.effectiveCursorRect() == view.hitForCursorPosition(view.cursorPosition()).cursorRect,
          "cached caret geometry should match the final layout after a cross-block click");
}

void testFirstClickInFormattedParagraphsAndLists() {
  const QStringList targets = {
      QStringLiteral("中文 **TARGET 加粗文字** 和 [链接](https://example.com/long/path) 后文。"),
      QStringLiteral("中文 **加粗文字** 和 [TARGET 链接](https://example.com/long/path) 后文。"),
      QStringLiteral("中文 **加粗文字** 和 [链接](https://example.com/long/path) TARGET 后文。"),
      QStringLiteral("- 中文 **TARGET 加粗文字** 和 [链接](https://example.com/long/path) 后文。"),
      QStringLiteral("12. 中文 **加粗文字** 和 [TARGET 链接](https://example.com/long/path) 后文。"),
      QStringLiteral("- 外层列表\n  - 中文 **TARGET 加粗文字** 和 [链接](https://example.com/long/path) 后文。"),
      QStringLiteral("12. 外层列表\n    1. 中文 **加粗文字** 和 [TARGET 链接](https://example.com/long/path) 后文。"),
      QStringLiteral("> - 中文 **TARGET 加粗文字** 和 [链接](https://example.com/long/path) 后文。"),
      QStringLiteral("- 多行列表的第一行\n  第二行 **加粗文字** [TARGET 链接](https://example.com/long/path)。"),
  };
  for (const QString& prefix : {QStringLiteral("previous **formatted** paragraph\n\n"),
                                QStringLiteral("- previous **formatted** paragraph\n\n"),
                                QStringLiteral("1. previous **formatted** paragraph\n\n")}) {
    for (const bool flushRefresh : {false, true}) {
      for (const QString& target : targets) {
        DocumentSession session;
        EditorController controller;
        EditorView view;
        controller.attach(&session, &view);
        view.resize(520, 600);
        view.show();
        session.setMarkdownText(prefix + target + QStringLiteral("\n\n") + QStringLiteral("tail\n\n").repeated(30),
                                false);
        view.setDocument(session.document());
        QApplication::processEvents();
        const auto targetCursor =
            controller.cursorForSourceOffset(session.markdownText().toString().indexOf(QStringLiteral("TARGET")) + 3);
        const auto* block = view.blockLayoutForNode(targetCursor.blockId);
        require(block && block->inlineLayout(), "formatted click target has an inline layout");
        const auto* text = block->inlineLayout();
        const qsizetype visibleOffset = text->visibleText().indexOf(QStringLiteral("TARGET")) + 3;
        require(visibleOffset >= 3, "click target is visible");
        const QPointF click =
            view.mapDocumentToViewport(text->cursorRect(visibleOffset).translated(block->inlineTextOrigin()).center());
        controller.selection().setCursorPosition(
            controller.cursorForSourceOffset(prefix.indexOf(QStringLiteral("formatted")) + 3));
        require(controller.inputController().insertText(QStringLiteral("中文X")), "edit preceding formatted block");
        if (flushRefresh)
          QApplication::processEvents();
        const QString beforeText = session.markdownText().toString();
        const qsizetype expectedSource = beforeText.indexOf(QStringLiteral("TARGET")) + 3;
        const auto hit = view.hitTest(click);
        require(hit.sourceOffset == expectedSource,
                QStringLiteral("initial hit prefix=%1 flush=%2 target=%3 source=%4 expected=%5")
                    .arg(prefix)
                    .arg(flushRefresh)
                    .arg(target)
                    .arg(hit.sourceOffset)
                    .arg(expectedSource));
        QMouseEvent press(QEvent::MouseButtonPress, click, click, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(view.viewport(), &press);
        QMouseEvent release(QEvent::MouseButtonRelease, click, click, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(view.viewport(), &release);
        QApplication::processEvents();
        require(controller.selection().cursorPosition().text.sourceOffset == expectedSource,
                QStringLiteral("first click keeps source in %1").arg(target));
        require(controller.inputController().insertText(QStringLiteral("!")), "typing after first click succeeds");
        QString expectedText = beforeText;
        expectedText.insert(expectedSource, QStringLiteral("!"));
        require(session.markdownText().toString() == expectedText,
                QStringLiteral("first click inserts at clicked character in %1").arg(target));
        controller.undo();
        require(session.markdownText().toString() == beforeText, "undo restores text after first-click insertion");
        controller.redo();
        require(session.markdownText().toString() == expectedText, "redo restores first-click insertion");
      }
    }
  }
}

void testReferenceDefinitionsReflowAndKeepSourcePositions() {
  const QString title =
      QStringLiteral("不再动原来的主词库，除非发现一些很没有必要的词才会进行删除操作，不会进行添加操作。");
  const QString url = QStringLiteral("https://example.org/") + QString(90, QLatin1Char('a'));
  struct Example {
    QString name;
    QString source;
    QString field;
    BlockType type;
  };
  const QVector<Example> examples{
      {QStringLiteral("paragraph control"), QStringLiteral("[//]# (%1)").arg(title), title, BlockType::Paragraph},
      {QStringLiteral("reference title"), QStringLiteral("[//]: # (%1)").arg(title), title, BlockType::LinkDefinition},
      {QStringLiteral("reference URL"), QStringLiteral("[ref]: %1 (url)").arg(url), url, BlockType::LinkDefinition}};
  QStringList failures;
  for (const Example& example : examples) {
    DocumentSession session;
    EditorView view;
    EditorController controller;
    controller.attach(&session, &view);
    view.resize(1200, 500);
    view.show();
    session.setMarkdownText(example.source, false);
    view.setDocument(session.document());
    QApplication::processEvents();
    const auto* node = blockAt(session, 0);
    require(node->type() == example.type, example.name + " parsed as unexpected block");
    const NodeId id = node->id();
    const qreal wideHeight = requireViewBlock(view, id, example.name)->rect().height();
    view.resize(340, 500);
    QApplication::processEvents();
    const QRectF narrow = requireViewBlock(view, id, example.name)->rect();
    if (narrow.height() <= wideHeight) {
      failures << QStringLiteral("%1: narrowing the view to %2 px left block height at %3 (wide: %4)")
                      .arg(example.name)
                      .arg(narrow.width())
                      .arg(narrow.height())
                      .arg(wideHeight);
      continue;
    }

    const qsizetype start = example.source.indexOf(example.field) + 1;
    auto caret = [&](qsizetype offset) {
      CursorPosition position;
      position.blockId = position.text.nodeId = id;
      position.text.sourceOffset = position.text.textOffset = offset;
      return view.hitForCursorPosition(position).cursorRect;
    };
    const QRectF first = caret(start);
    qsizetype second = start;
    while (second < start + example.field.size() - 3 && caret(second).top() <= first.top())
      ++second;
    ++second; // An interior character on the next row avoids the ambiguous shared wrap boundary.
    const QRectF next = caret(second);
    require(!first.isEmpty() && next.top() > first.top() && narrow.contains(next.center()),
            example.name + " must expose a wrapped caret inside the content");
    if (example.type == BlockType::LinkDefinition) {
      QImage image(narrow.toAlignedRect().size(), QImage::Format_ARGB32_Premultiplied);
      image.fill(Qt::transparent);
      QPainter painter(&image);
      painter.translate(-narrow.topLeft());
      requireViewBlock(view, id, example.name)->paint(painter, view.theme(), 0);
      painter.end();
      const QRect row = next.translated(-narrow.topLeft()).toAlignedRect();
      const QImage rowInk = image.copy(0, row.top(), image.width(), row.height());
      QImage blank(rowInk.size(), rowInk.format());
      blank.fill(Qt::transparent);
      require(rowInk != blank, example.name + " must paint text on the second row");
    }
    auto mouse = [&](QEvent::Type type, const QRectF& rect) {
      const QPointF point = view.mapDocumentToViewport(rect.center());
      const auto button = type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton;
      const auto buttons = type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton;
      QMouseEvent event(type, point, view.viewport()->mapToGlobal(point), button, buttons, Qt::NoModifier);
      QApplication::sendEvent(view.viewport(), &event);
    };
    mouse(QEvent::MouseButtonPress, first);
    mouse(QEvent::MouseMove, next);
    mouse(QEvent::MouseButtonRelease, next);
    const auto selection = controller.selection().selection();
    require(selection.anchor.text.sourceOffset == start && selection.focus.text.sourceOffset == second,
            example.name + " drag must select the source characters under the pointer");
    const auto rects = requireViewBlock(view, id, example.name)->selectionRects(selection, view.theme());
    require(rects.size() >= 2 && rects.first().top() < rects.last().top(),
            example.name + " selection highlight must span both rows");

    mouse(QEvent::MouseButtonPress, next);
    mouse(QEvent::MouseButtonRelease, next);
    require(controller.selection().cursorPosition().text.sourceOffset == second, example.name + " second-row click");
    require(controller.inputController().insertText(QStringLiteral("X")), example.name + " insertion");
    QString expected = example.source;
    expected.insert(second, QLatin1Char('X'));
    require(session.markdownText().toString() == expected, example.name + " insertion at clicked source character");
    controller.undo();
    view.resize(1200, 500);
    QApplication::processEvents();
    const auto* restored = blockAt(session, 0);
    require(session.markdownText().toString() == example.source &&
                requireViewBlock(view, restored->id(), example.name)->rect().height() == wideHeight,
            example.name + " widening must restore the original layout and preserve the source");
  }
  require(failures.isEmpty(), failures.join(QLatin1Char('\n')));
}

void testDefinitionPlaceholderHitKeepsCursorInSlot() {
  DocumentSession session;
  EditorController controller;
  EditorView view;
  controller.attach(&session, &view);

  session.setMarkdownText(QStringLiteral("[]: "), false);
  view.resize(800, 240);
  view.setDocument(session.document());

  MarkdownNode* link = blockAt(session, 0);
  const DefinitionBlock definition = link->definition();
  CursorPosition focusedCursor;
  focusedCursor.blockId = link->id();
  focusedCursor.text.nodeId = link->id();
  focusedCursor.text.textOffset = definition.destinationRange.start - definition.markerRange.start;
  focusedCursor.text.sourceOffset = definition.destinationRange.start;
  SelectionRange focusedSelection;
  focusedSelection.anchor = focusedCursor;
  focusedSelection.focus = focusedCursor;
  view.setSelectionRange(focusedSelection);

  const BlockLayout* block = requireViewBlock(view, link->id(), QStringLiteral("definition"));
  const auto& definitionSlotLayouts = block->definitionSlots();
  const BlockLayout::DefinitionSlotLayout* destination = nullptr;
  for (const BlockLayout::DefinitionSlotLayout& slot : definitionSlotLayouts) {
    if (slot.field == BlockLayout::DefinitionSlotLayout::Field::Destination) {
      destination = &slot;
      break;
    }
  }
  require(destination != nullptr, "definition destination slot should exist");

  const QPointF clickPoint(destination->rect.right() - 2.0, destination->rect.center().y());
  HitTestResult hit = view.hitTest(clickPoint);
  require(hit.blockId == link->id(), "definition placeholder hit block mismatch");
  require(hit.sourceOffset == definition.destinationRange.start,
          "definition placeholder hit should target destination slot");
  require(hit.definitionField == HitTestResult::DefinitionField::Destination,
          "definition placeholder hit should target destination field");
  require(hit.cursorRect.left() >= destination->rect.left(),
          "definition placeholder hit cursor should stay in destination slot");
  require(hit.cursorRect.left() < destination->rect.right(),
          "definition placeholder hit cursor should not jump to optional title end");
  require(!block->definitionCursorRectForSourceOffset(hit.sourceOffset, RenderTheme::defaultTheme()).isEmpty(),
          "definition source cursor rect should rebuild from source offset");

  controller.activateHit(hit);
  require(controller.inputController().insertText(QStringLiteral("123")),
          "typing after definition placeholder hit should insert destination");
  require(session.markdownText().toString() == QStringLiteral("[]: 123"),
          "definition placeholder input markdown mismatch");
}

void testEmptyLinkDefinitionTitlePlaceholderOnlyWhenFocused() {
  DocumentSession session;
  EditorView view;
  EditorController controller;
  controller.attach(&session, &view);

  session.setMarkdownText(QStringLiteral("[1]: url"), false);
  view.resize(800, 240);
  view.setDocument(session.document());

  MarkdownNode* link = blockAt(session, 0);
  const BlockLayout* block = requireViewBlock(view, link->id(), QStringLiteral("unfocused link definition"));
  bool hasTitleSlot = false;
  for (const BlockLayout::DefinitionSlotLayout& slot : block->definitionSlots()) {
    if (slot.field == BlockLayout::DefinitionSlotLayout::Field::Title) {
      hasTitleSlot = true;
    }
  }
  require(!hasTitleSlot, "unfocused empty link definition should hide optional title slot");

  session.setMarkdownText(QStringLiteral("[1]: url"), false);
  view.setDocument(session.document());
  link = blockAt(session, 0);
  block = requireViewBlock(view, link->id(), QStringLiteral("unfocused no-title link definition"));
  hasTitleSlot = false;
  for (const BlockLayout::DefinitionSlotLayout& slot : block->definitionSlots()) {
    if (slot.field == BlockLayout::DefinitionSlotLayout::Field::Title) {
      hasTitleSlot = true;
    }
  }
  require(!hasTitleSlot, "unfocused no-title link definition should hide optional title slot");

  session.setMarkdownText(QStringLiteral("[1]: url \"\""), false);
  view.setDocument(session.document());
  link = blockAt(session, 0);
  block = requireViewBlock(view, link->id(), QStringLiteral("unfocused empty-title link definition"));
  const BlockLayout::DefinitionSlotLayout* emptyTitle = nullptr;
  for (const BlockLayout::DefinitionSlotLayout& slot : block->definitionSlots()) {
    if (slot.field == BlockLayout::DefinitionSlotLayout::Field::Title) {
      emptyTitle = &slot;
      break;
    }
  }
  require(emptyTitle != nullptr, "unfocused explicit empty-title definition should expose title slot");
  const auto& tokens = block->definitionTokens();
  const BlockLayout::DefinitionTokenLayout* titleToken = nullptr;
  for (const BlockLayout::DefinitionTokenLayout& token : tokens) {
    if (token.editable && token.field == BlockLayout::DefinitionSlotLayout::Field::Title) {
      titleToken = &token;
      break;
    }
  }
  require(titleToken != nullptr, "empty-title definition should expose editable title token");
  require(titleToken->text.isEmpty(), "empty-title token text should be empty");
  require(titleToken->placeholder.isEmpty(), "explicit empty title should not render placeholder between quotes");
  require(titleToken->rect.width() <= 1.1, "explicit empty title should be a caret-width slot between quotes");
  const HitTestResult titleHit = view.hitTest(emptyTitle->rect.center());
  require(titleHit.blockId == link->id(), "empty-title hit block mismatch");
  require(titleHit.definitionField == HitTestResult::DefinitionField::Title,
          "empty-title hit should target title field");
  require(titleHit.sourceOffset == link->definition().titleRange.start,
          "empty-title hit should place cursor in title range");
  require(std::abs(titleHit.cursorRect.left() - titleToken->rect.left()) < 0.01,
          "empty-title hit cursor should render inside the quotes");
  controller.activateHit(titleHit);
  view.setCursorPosition(controller.selection().cursorPosition());
  block = requireViewBlock(view, link->id(), QStringLiteral("empty-title link definition after cursor restore"));
  titleToken = nullptr;
  for (const BlockLayout::DefinitionTokenLayout& token : block->definitionTokens()) {
    if (token.editable && token.field == BlockLayout::DefinitionSlotLayout::Field::Title) {
      titleToken = &token;
      break;
    }
  }
  require(titleToken != nullptr, "empty-title cursor restore should keep editable title token");
  const QRectF restoredCursor = block->definitionCursorRectForSourceOffset(
      controller.selection().cursorPosition().text.sourceOffset, RenderTheme::defaultTheme());
  require(restoredCursor.left() >= titleToken->rect.left() - 0.01 &&
              restoredCursor.left() <= titleToken->rect.right() + 0.01,
          "empty-title cursor restored from source offset should stay inside the quotes");

  const DefinitionBlock definition = link->definition();
  CursorPosition cursor;
  cursor.blockId = link->id();
  cursor.text.nodeId = link->id();
  cursor.text.textOffset = definition.titleRange.start - definition.markerRange.start;
  cursor.text.sourceOffset = definition.titleRange.start;
  SelectionRange selection;
  selection.anchor = cursor;
  selection.focus = cursor;
  view.setSelectionRange(selection);

  block = requireViewBlock(view, link->id(), QStringLiteral("focused link definition"));
  hasTitleSlot = false;
  for (const BlockLayout::DefinitionSlotLayout& slot : block->definitionSlots()) {
    if (slot.field == BlockLayout::DefinitionSlotLayout::Field::Title) {
      hasTitleSlot = true;
      require(slot.text.isEmpty(), "focused optional title slot should be empty");
      require(slot.placeholder.isEmpty(), "focused explicit empty title should keep caret slot between quotes");
    }
  }
  require(hasTitleSlot, "focused empty link definition should show optional title slot");
}

void testDefinitionBoundaryHitPlacesCursorAtSourceEdges() {
  DocumentSession session;
  EditorView view;

  const QString markdown = QStringLiteral("[1]: 测试 \"标题\"");
  session.setMarkdownText(markdown, false);
  view.resize(800, 240);
  view.setDocument(session.document());

  MarkdownNode* link = blockAt(session, 0);
  const DefinitionBlock definition = link->definition();
  const BlockLayout* block = requireViewBlock(view, link->id(), QStringLiteral("definition edge"));
  const QRectF startCursor =
      block->definitionCursorRectForSourceOffset(definition.sourceRange.start, RenderTheme::defaultTheme());
  const QRectF endCursor =
      block->definitionCursorRectForSourceOffset(definition.sourceRange.end, RenderTheme::defaultTheme());
  require(!startCursor.isEmpty(), "definition start cursor rect should exist");
  require(!endCursor.isEmpty(), "definition end cursor rect should exist");

  const HitTestResult startHit = view.hitTest(QPointF(startCursor.left() - 3.0, startCursor.center().y()));
  require(startHit.sourceOffset == definition.sourceRange.start, "definition left edge hit should target source start");
  require(startHit.cursorRect.left() == startCursor.left(), "definition left edge cursor rect mismatch");

  const HitTestResult endHit = view.hitTest(QPointF(endCursor.left() + 3.0, endCursor.center().y()));
  require(endHit.sourceOffset == definition.sourceRange.end, "definition right edge hit should target source end");
  require(endHit.cursorRect.left() == endCursor.left(), "definition right edge cursor rect mismatch");
}

void testNoTitleDefinitionRightEdgeHasNoInvisibleQuote() {
  DocumentSession session;
  EditorView view;

  session.setMarkdownText(QStringLiteral("[1]: url"), false);
  view.resize(800, 240);
  view.setDocument(session.document());

  MarkdownNode* link = blockAt(session, 0);
  const DefinitionBlock definition = link->definition();
  const BlockLayout* block = requireViewBlock(view, link->id(), QStringLiteral("definition without title"));

  const BlockLayout::DefinitionSlotLayout* destination = nullptr;
  for (const BlockLayout::DefinitionSlotLayout& slot : block->definitionSlots()) {
    if (slot.field == BlockLayout::DefinitionSlotLayout::Field::Destination) {
      destination = &slot;
      break;
    }
  }
  require(destination != nullptr, "definition destination slot should exist");

  const QRectF endCursor =
      block->definitionCursorRectForSourceOffset(definition.sourceRange.end, RenderTheme::defaultTheme());
  require(!endCursor.isEmpty(), "definition end cursor rect should exist");
  require(std::abs(endCursor.left() - destination->rect.right()) < 0.01,
          "no-title definition end cursor should not include invisible quote width");
}

void testDefinitionTokenModelDrivesSyntaxAndSlots() {
  DocumentSession session;
  EditorView view;

  session.setMarkdownText(QStringLiteral("[1]: url \"Title\""), false);
  view.resize(800, 240);
  view.setDocument(session.document());

  MarkdownNode* link = blockAt(session, 0);
  const BlockLayout* block = requireViewBlock(view, link->id(), QStringLiteral("tokenized link definition"));
  const auto& tokens = block->definitionTokens();
  require(!tokens.isEmpty(), "definition tokens should exist");
  require(tokens.first().kind == BlockLayout::DefinitionTokenLayout::Kind::Syntax,
          "first definition token should be syntax");
  require(tokens.first().text == QStringLiteral("["), "first syntax token should be opening bracket");
  require(tokens.last().kind == BlockLayout::DefinitionTokenLayout::Kind::Syntax,
          "last titled link token should be syntax");
  require(tokens.last().text == QStringLiteral("\""), "last titled link syntax token should be quote");

  int editableCount = 0;
  int syntaxCount = 0;
  for (const BlockLayout::DefinitionTokenLayout& token : tokens) {
    editableCount += token.editable ? 1 : 0;
    syntaxCount += token.kind == BlockLayout::DefinitionTokenLayout::Kind::Syntax ? 1 : 0;
    if (token.editable) {
      require(token.kind == BlockLayout::DefinitionTokenLayout::Kind::Slot,
              "editable definition token should be a slot");
    }
  }
  require(editableCount == block->definitionSlots().size(), "definition editable tokens should mirror slot count");
  require(syntaxCount >= 4, "definition should include syntax tokens");
}

void testDefinitionSyntaxHitChoosesNearestEditableSlot() {
  DocumentSession session;
  EditorView view;

  session.setMarkdownText(QStringLiteral("[1]: url"), false);
  view.resize(800, 240);
  view.setDocument(session.document());

  MarkdownNode* link = blockAt(session, 0);
  const BlockLayout* block = requireViewBlock(view, link->id(), QStringLiteral("syntax hit definition"));
  const auto& tokens = block->definitionTokens();
  const BlockLayout::DefinitionTokenLayout* marker = nullptr;
  for (const BlockLayout::DefinitionTokenLayout& token : tokens) {
    if (!token.editable && token.text == QStringLiteral("]:")) {
      marker = &token;
      break;
    }
  }
  require(marker != nullptr, "definition marker syntax token should exist");

  const HitTestResult hit = view.hitTest(marker->rect.center());
  require(hit.blockId == link->id(), "definition syntax hit block mismatch");
  require(hit.zone == HitTestResult::Zone::Text, "definition syntax hit should remain text zone");
  require(hit.definitionField == HitTestResult::DefinitionField::Label ||
              hit.definitionField == HitTestResult::DefinitionField::Destination,
          "definition syntax hit should choose nearest editable field");
  require(hit.sourceOffset >= link->definition().labelRange.start &&
              hit.sourceOffset <= link->definition().destinationRange.end,
          "definition syntax hit should resolve to editable source range");
}

void testFootnoteWhileTyping() {
  DocumentSession session;
  EditorController controller;
  EditorView view;
  controller.attach(&session, &view);
  view.resize(700, 420);
  view.show();
  const QString prefix = QStringLiteral("先写一句正常的话吧");
  const QString ref = prefix + "[^1]";
  session.setMarkdownText(prefix + "[^]\n\nother", false);
  view.setDocument(session.document());
  controller.setCursorForSourceOffset(prefix.size() + 2);
  auto& input = controller.inputController();
  require(input.insertText("1"), "type label before auto-paired closing bracket");
  const auto display = [&] {
    QApplication::processEvents();
    const auto* block = requireViewBlock(view, blockAt(session, 0)->id(), "footnote paragraph");
    require(block->inlineLayout(), "footnote paragraph has inline layout");
    return block->inlineLayout()->displayText();
  };
  require(session.markdownText().toString() == ref + "\n\nother" && display() == ref,
          "typing inside an unresolved footnote shows exactly one editable paragraph");
  controller.undo();
  require(display() == prefix + "[^]", "undo restores the empty marker");
  controller.redo();
  controller.setCursorForSourceOffset(session.markdownText().size());
  require(display() == prefix + "1", "leaving a pending footnote renders its label");
  const QString note = QStringLiteral("[^1]:这里是脚注1的脚注。");
  require(input.insertText("\n\n" + note), "add a footnote without a space after the colon");
  controller.setCursorForSourceOffset(0);
  require(display() == prefix + "1", "new definition updates the existing reference");
  auto* def = blockAt(session, 2);
  const auto* block = requireViewBlock(view, def->id(), "resolved definition");
  const auto tokens = block->definitionTokens();
  require(tokens.front().text == "[1]" && tokens.back().kind == BlockLayout::DefinitionTokenLayout::Kind::Backlink,
          "an inactive definition shows its ordinal and return arrow");
  const auto hit = view.hitTest(view.mapDocumentToViewport(tokens.front().rect.center()));
  require(hit.sourceOffset == def->definition().labelRange.start, "clicking the displayed number edits its label");
  controller.activateHit(hit);
  require(input.insertText("2"), "edit the revealed definition label");
  require(session.markdownText().toString().endsWith(QStringLiteral("[^21]:这里是脚注1的脚注。")),
          "rendered number has no effect on label source coordinates");
  require(blockAt(session, 0)->inlines().back().href().isEmpty(), "renaming detaches the old reference");
  controller.undo();
  require(blockAt(session, 0)->inlines().back().href() == "#fn:1", "undo relinks the original footnote");
}

void testFootnoteDefinitionUsesTokenPath() {
  DocumentSession session;
  EditorView view;

  session.setMarkdownText(QStringLiteral("[^1]: note"), false);
  view.resize(800, 240);
  view.setDocument(session.document());

  MarkdownNode* footnote = blockAt(session, 0);
  const BlockLayout* block = requireViewBlock(view, footnote->id(), QStringLiteral("tokenized footnote"));
  bool sawCaret = false;
  bool sawNote = false;
  for (const BlockLayout::DefinitionTokenLayout& token : block->definitionTokens()) {
    sawCaret = sawCaret || (!token.editable && token.text == QStringLiteral("^"));
    sawNote = sawNote || (token.editable && token.field == BlockLayout::DefinitionSlotLayout::Field::Note);
  }
  require(sawCaret, "footnote definition should include caret syntax token");
  require(sawNote, "footnote definition should include editable note token");

  const DefinitionBlock definition = footnote->definition();
  const QRectF noteCursor =
      block->definitionCursorRectForSourceOffset(definition.noteRange.start, RenderTheme::defaultTheme());
  require(!noteCursor.isEmpty(), "footnote note cursor should come from token path");
  const HitTestResult hit = view.hitTest(noteCursor.center());
  require(hit.definitionField == HitTestResult::DefinitionField::Note, "footnote token hit should target note field");
}

void testFocusedEmptyFootnoteDefinitionSlotSuppressesPlaceholder() {
  DocumentSession session;
  EditorView view;
  const RenderTheme theme = RenderTheme::defaultTheme();
  const TextFontMetrics metrics(theme.paragraphFont());

  session.setMarkdownText(QStringLiteral("[^]: "), false);
  MarkdownNode* footnote = blockAt(session, 0);
  const DefinitionBlock definition = footnote->definition();
  CursorPosition cursor;
  cursor.blockId = footnote->id();
  cursor.text.nodeId = footnote->id();
  cursor.text.textOffset = definition.labelRange.start - definition.markerRange.start;
  cursor.text.sourceOffset = definition.labelRange.start;
  SelectionRange selection;
  selection.anchor = cursor;
  selection.focus = cursor;

  view.resize(800, 240);
  view.setDocument(session.document());
  view.setSelectionRange(selection);

  const BlockLayout* block = requireViewBlock(view, footnote->id(), QStringLiteral("focused footnote"));
  bool sawFocusedLabel = false;
  bool sawFocusedNote = false;
  for (const BlockLayout::DefinitionSlotLayout& slot : block->definitionSlots()) {
    if (slot.field == BlockLayout::DefinitionSlotLayout::Field::Label) {
      sawFocusedLabel = slot.focused && slot.text.isEmpty();
      require(slot.rect.width() < metrics.horizontalAdvance(QStringLiteral("name")),
              "focused empty footnote label slot should collapse placeholder width");
    }
    if (slot.field == BlockLayout::DefinitionSlotLayout::Field::Note) {
      sawFocusedNote = slot.focused;
    }
  }
  require(sawFocusedLabel, "focused empty footnote label slot should suppress placeholder");
  require(!sawFocusedNote, "unfocused empty footnote note slot should keep placeholder");

  cursor.text.textOffset = definition.noteRange.start - definition.markerRange.start;
  cursor.text.sourceOffset = definition.noteRange.start;
  selection.anchor = cursor;
  selection.focus = cursor;
  view.setSelectionRange(selection);
  block = requireViewBlock(view, footnote->id(), QStringLiteral("focused footnote note"));
  sawFocusedNote = false;
  for (const BlockLayout::DefinitionSlotLayout& slot : block->definitionSlots()) {
    if (slot.field == BlockLayout::DefinitionSlotLayout::Field::Note) {
      sawFocusedNote = slot.focused && slot.text.isEmpty();
      require(slot.rect.width() < metrics.horizontalAdvance(QStringLiteral("input description here")),
              "focused empty footnote note slot should collapse placeholder width");
    }
  }
  require(sawFocusedNote, "focused empty footnote note slot should suppress placeholder");
}

// testClickBelowLastBlockHitsBlockAfterWithDistinctCursorRect
// Clicking below the last block lands on the virtual trailing paragraph with a
// caret that reads as a fresh empty line (paragraph line height, sitting a
// block-spacing below the last block — not glued to its bottom edge).
void testClickBelowLastBlockHitsBlockAfterWithDistinctCursorRect() {
  DocumentSession session;
  EditorView view;
  EditorController controller;
  controller.attach(&session, &view);

  session.setMarkdownText(QStringLiteral("alpha"), false);
  view.resize(800, 600);
  view.setDocument(session.document());

  MarkdownNode* paragraph = blockAt(session, 0);
  const QRectF blockRect = view.nodeRect(paragraph->id());
  require(!blockRect.isEmpty(), "paragraph block rect should exist");

  const RenderTheme theme = view.theme();
  const QPointF clickPoint(blockRect.left(), blockRect.bottom() + theme.blockSpacing() + 5.0);
  const HitTestResult hit = view.hitTest(clickPoint);
  require(hit.zone == HitTestResult::Zone::BlockAfter, "click below last block should hit BlockAfter zone");
  require(hit.cursorRect.top() >= blockRect.bottom() + theme.blockSpacing() - 0.5,
          "trailing caret should sit a block-spacing below the last block");
  const qreal expectedLineHeight = TextFontMetrics(theme.paragraphFont()).height();
  require(qAbs(hit.cursorRect.height() - expectedLineHeight) < 0.5,
          "trailing caret should use paragraph line height, not code line height");

  // The virtual trailing line should always be reachable: total height must
  // reserve room for it plus a click margin below the last block.
  const qreal expectedFloor = blockRect.bottom() + theme.bottomMargin() + theme.blockSpacing() + expectedLineHeight;
  require(view.layoutTotalHeight() >= expectedFloor - 0.5,
          "layout height should reserve trailing virtual-paragraph space");
}

// testBlockAfterCursorSurvivesRebuild
// Regression guard: a caret placed on the virtual trailing paragraph must stay
// there across a layout rebuild (here triggered by resize). Before the fix,
// hitForCursorPosition recomputed from a CursorPosition and snapped the caret
// back inside the last block.
void testBlockAfterCursorSurvivesRebuild() {
  DocumentSession session;
  EditorView view;
  EditorController controller;
  controller.attach(&session, &view);

  session.setMarkdownText(QStringLiteral("alpha"), false);
  view.resize(800, 600);
  view.setDocument(session.document());

  MarkdownNode* paragraph = blockAt(session, 0);
  const QRectF blockRect = view.nodeRect(paragraph->id());
  const RenderTheme theme = view.theme();
  const QPointF clickPoint(blockRect.left(), blockRect.bottom() + theme.blockSpacing() + 5.0);
  const HitTestResult hit = view.hitTest(clickPoint);
  require(hit.zone == HitTestResult::Zone::BlockAfter, "click below last block should hit BlockAfter zone");

  view.setCursorHit(hit);
  require(view.cursorHit().zone == HitTestResult::Zone::BlockAfter,
          "caret should be on the trailing paragraph after click");
  require(view.cursorPosition().afterBlock, "stored cursor position should carry afterBlock");

  // Trigger a full layout rebuild (page width changes → rebuildLayout path,
  // which recomputes cursorHit_ via hitForCursorPosition).
  view.resize(640, 480);
  require(view.cursorHit().zone == HitTestResult::Zone::BlockAfter,
          "trailing caret should survive a layout rebuild (regression: it used to snap back into the last block)");
  const QRectF newBlockRect = view.nodeRect(paragraph->id());
  require(view.cursorHit().cursorRect.top() >= newBlockRect.bottom() + theme.blockSpacing() - 0.5,
          "trailing caret should still sit below the last block after rebuild");
}

// When the last block is already an empty paragraph, the virtual trailing
// paragraph must NOT appear — the empty paragraph itself is the append target.
// Clicking below it lands inside the empty paragraph instead of BlockAfter.
void testNoVirtualTrailingParagraphBelowEmptyLastParagraph() {
  // Trailing empty paragraph (document ends with a blank line).
  {
    DocumentSession session;
    EditorView view;
    EditorController controller;
    controller.attach(&session, &view);

    session.setMarkdownText(QStringLiteral("alpha\n\n"), false);
    view.resize(800, 600);
    view.setDocument(session.document());
    require(session.document().root().children().size() == 2, "fixture should have alpha + empty paragraph");
    MarkdownNode* emptyParagraph = blockAt(session, 1);
    require(emptyParagraph->type() == BlockType::Paragraph, "last block should be a paragraph");

    const QRectF emptyRect = view.nodeRect(emptyParagraph->id());
    require(!emptyRect.isEmpty(), "empty trailing paragraph rect should exist");
    const RenderTheme theme = view.theme();
    const QPointF belowEmpty(emptyRect.left(), emptyRect.bottom() + theme.blockSpacing() + 5.0);
    const HitTestResult hit = view.hitTest(belowEmpty);
    require(hit.zone != HitTestResult::Zone::BlockAfter, "no virtual trailing paragraph below an empty last paragraph");
    require(hit.blockId == emptyParagraph->id(), "click below empty trailing paragraph should land in that paragraph");
  }

  // Empty document: the parser inserts one virtual empty paragraph, which is
  // the type target — no second virtual trailing line below it.
  {
    DocumentSession session;
    EditorView view;
    EditorController controller;
    controller.attach(&session, &view);

    session.setMarkdownText(QString(), false);
    view.resize(800, 600);
    view.setDocument(session.document());
    require(session.document().root().children().size() == 1, "empty document should have one virtual empty paragraph");
    MarkdownNode* emptyParagraph = blockAt(session, 0);

    const QRectF emptyRect = view.nodeRect(emptyParagraph->id());
    require(!emptyRect.isEmpty(), "empty document paragraph rect should exist");
    const RenderTheme theme = view.theme();
    const QPointF belowEmpty(emptyRect.left(), emptyRect.bottom() + theme.blockSpacing() + 5.0);
    const HitTestResult hit = view.hitTest(belowEmpty);
    require(hit.zone != HitTestResult::Zone::BlockAfter,
            "no virtual trailing paragraph below empty document's paragraph");
    require(hit.blockId == emptyParagraph->id(), "click below empty document paragraph should land in that paragraph");
  }
}

// testNoWrapCodeFenceCursorStaysOnSingleRow
// Regression: with markdown/codeBlockWrap OFF, a caret at the end of a long code
// line must stay on that single visual row when recomputed from a CursorPosition
// (rebuildLayout → editor_geometry::hitForCursorPosition → BlockLayout::literalVisualCursorRect).
// Before the fix the caret-geometry path hardcoded soft-wrap, so the caret dropped
// onto a phantom second (wrapped) row even though the line renders unwrapped —
// typing then appeared to insert after the first line while the caret sat below it.
void testNoWrapCodeFenceCursorStaysOnSingleRow() {
  SettingsOverride wrapOff("markdown/codeBlockWrap", false);
  DocumentSession session;
  EditorView view;
  EditorController controller;
  controller.attach(&session, &view);

  const QString longLine(400, QLatin1Char('a'));
  session.setMarkdownText(QStringLiteral("```\n") + longLine + QStringLiteral("\n```"), false);
  view.resize(640, 320);
  view.setDocument(session.document());

  MarkdownNode* code = blockAt(session, 0);
  require(code->type() == BlockType::CodeFence, "fixture block should be a code fence");
  const BlockLayout* block = requireViewBlock(view, code->id(), QStringLiteral("long-line code fence"));
  const RenderTheme theme = view.theme();
  const QRectF contentRect = block->literalContentRect(theme);
  require(block->codeMaxLineWidth() > contentRect.width() + 0.5,
          "the long line should overflow the content width so the fence is horizontally scrollable");

  // Place the caret at the very end of the long line.
  CursorPosition endCursor;
  endCursor.blockId = code->id();
  endCursor.text.nodeId = code->id();
  endCursor.text.textOffset = longLine.size();
  view.setCursorPosition(endCursor);

  // A resize forces rebuildLayout, which recomputes cursorHit_ from cursorPosition_
  // via editor_geometry::hitForCursorPosition — the exact path that used to hardcode wrap.
  view.resize(720, 320);

  const BlockLayout* rebuiltBlock = requireViewBlock(view, code->id(), QStringLiteral("rebuilt long-line code fence"));
  const QRectF rebuiltContent = rebuiltBlock->literalContentRect(theme);
  const HitTestResult caret = view.cursorHit();
  require(caret.zone == HitTestResult::Zone::Code, "recomputed caret should still be in the code zone");
  // The caret must remain on the FIRST content row (its top == content top), not wrapped down to a
  // phantom second row. Under the bug the caret sat ~8 wrapped rows lower.
  require(qAbs(caret.cursorRect.top() - rebuiltContent.top()) < 0.5,
          "NoWrap code caret should stay on the single content row, not wrap to a phantom second row");
  // And its x is the line's natural advance (well past the visible window), proving the layout used
  // NoWrap rather than wrapping the long line inside the content width.
  require(caret.cursorRect.left() - rebuiltContent.left() > rebuiltContent.width(),
          "NoWrap code caret x should be the natural advance, beyond the wrap width");
}

// testScrollableCodeFenceHitRespectsHorizontalOffset
// paintCodeFence draws a NoWrap line with painter.translate(-offset); a click at view-space x must
// therefore resolve to the character whose advance is ~viewX+offset, i.e. the hit must ADD the
// horizontal scroll offset (undoing the paint's leftward translate). A sign flip here mapped any
// scrolled-right click back toward the line start (right-edge click → offset 0), which surfaced as
// the drag-selection caret jumping left on drag-start.
void testScrollableCodeFenceHitRespectsHorizontalOffset() {
  SettingsOverride wrapOff("markdown/codeBlockWrap", false);
  DocumentSession session;
  EditorView view;
  EditorController controller;
  controller.attach(&session, &view);

  const QString longLine(400, QLatin1Char('a'));
  session.setMarkdownText(QStringLiteral("```\n") + longLine + QStringLiteral("\n```"), false);
  view.resize(640, 320);
  view.setDocument(session.document());

  MarkdownNode* code = blockAt(session, 0);
  require(code->type() == BlockType::CodeFence, "fixture block should be a code fence");
  const BlockLayout* block = requireViewBlock(view, code->id(), QStringLiteral("scrollable code fence"));
  const RenderTheme theme = view.theme();
  const QRectF content = block->literalContentRect(theme);
  require(block->codeMaxLineWidth() > content.width() + 0.5, "line should overflow");
  const qreal maxOffset = block->codeMaxLineWidth() - content.width();
  controller.codeFenceScroll().setOffset(code->id(), maxOffset);

  // Scrolled to show the line's END: a click at the right edge must map near the end, and the left
  // edge must map near the start of the visible span (well into the line, not back to offset 0).
  const QPointF clickAtEnd(content.right() - 6.0, content.top() + theme.codeLineHeight() * 0.5);
  const HitTestResult hit = view.hitTest(clickAtEnd);
  require(hit.blockId == code->id(), "click should hit the code fence");
  require(hit.textOffset > longLine.size() - 12,
          QStringLiteral("right-edge click in the scrolled-to-end window should map near the line end, got %1")
              .arg(hit.textOffset));

  const QPointF clickAtStart(content.left() + 6.0, content.top() + theme.codeLineHeight() * 0.5);
  const HitTestResult hitStart = view.hitTest(clickAtStart);
  require(hitStart.textOffset > 0 && hitStart.textOffset < hit.textOffset,
          QStringLiteral("left-edge click should map before the right-edge click within the scrolled span, got %1 < %2")
              .arg(hitStart.textOffset)
              .arg(hit.textOffset));
}

// testScrollableCodeFenceDragAnchorStaysUnderPress
// Empirical drag simulation: in a wrap-OFF code fence scrolled to the right, press then drag-select.
// The selection anchor must stay where the mouse pressed (a high offset in the right half of the
// long line) — not jump back toward the line start. Decides whether the drag symptom is a real bug
// or a stale running process: drag uses the same hitTest as click, so once the offset-sign is fixed
// both must be correct.
void testScrollableCodeFenceDragAnchorStaysUnderPress() {
  SettingsOverride wrapOff("markdown/codeBlockWrap", false);
  DocumentSession session;
  EditorView view;
  EditorController controller;
  controller.attach(&session, &view);

  const QString longLine(400, QLatin1Char('a'));
  session.setMarkdownText(QStringLiteral("```\n") + longLine + QStringLiteral("\n```"), false);
  view.resize(640, 320);
  view.setDocument(session.document());

  MarkdownNode* code = blockAt(session, 0);
  const BlockLayout* block = requireViewBlock(view, code->id(), QStringLiteral("scrollable code fence"));
  const RenderTheme theme = view.theme();
  const QRectF content = block->literalContentRect(theme);
  require(block->codeMaxLineWidth() > content.width() + 0.5, "line should overflow");
  const qreal maxOffset = block->codeMaxLineWidth() - content.width();
  controller.codeFenceScroll().setOffset(code->id(), maxOffset);

  SelectionRange captured;
  QObject::connect(&view, &EditorView::selectionChanged, &view,
                   [&captured](SelectionRange s, HitTestResult) { captured = s; });

  // Press in the right third of the visible window (showing the line's end), then drag a bit further right.
  const qreal y = content.top() + theme.codeLineHeight() * 0.5;
  const QPointF pressPos(content.right() - content.width() * 0.25, y);
  const QPointF dragPos(content.right() - content.width() * 0.10, y);
  QMouseEvent press(QEvent::MouseButtonPress, pressPos, pressPos, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
  QApplication::sendEvent(view.viewport(), &press);
  QMouseEvent move(QEvent::MouseMove, dragPos, dragPos, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
  QApplication::sendEvent(view.viewport(), &move);

  require(captured.anchor.text.nodeId.isValid(), "drag should have produced a selection");
  require(
      captured.anchor.text.textOffset > longLine.size() / 2,
      QStringLiteral(
          "drag anchor should stay in the pressed (right) region, not jump to the line start; got anchor=%1 focus=%2")
          .arg(captured.anchor.text.textOffset)
          .arg(captured.focus.text.textOffset));
}

// testCodeFenceClickDoesNotScrollAwayFromPress
// Root cause of the drag-jump symptom: ensureCodeFenceCursorVisible used to margin-scroll on a click
// whose caret was already visible. That changed the horizontal offset AFTER the drag anchor had been
// captured from the (pre-scroll) hit, but BEFORE the drag focus was resolved (post-scroll offset) —
// so the anchor no longer sat under the pressed pixel and the caret visibly jumped sideways the
// instant the drag began. Now the follow only scrolls when the caret is genuinely off-screen, so a
// click leaves the offset untouched and the drag anchor stays exactly where the mouse pressed.
// The 75%-press test above never tripped the old margin-scroll (both branches clamp at maxOffset),
// so it passed while the real bug survived — this test parks the offset just shy of the end so a
// right-edge click used to fire the un-clamped scroll.
void testCodeFenceClickDoesNotScrollAwayFromPress() {
  SettingsOverride wrapOff("markdown/codeBlockWrap", false);
  DocumentSession session;
  EditorView view;
  EditorController controller;
  controller.attach(&session, &view);

  const QString longLine(400, QLatin1Char('a'));
  session.setMarkdownText(QStringLiteral("```\n") + longLine + QStringLiteral("\n```"), false);
  view.resize(640, 320);
  view.setDocument(session.document());

  MarkdownNode* code = blockAt(session, 0);
  const BlockLayout* block = requireViewBlock(view, code->id(), QStringLiteral("scrollable code fence"));
  const RenderTheme theme = view.theme();
  const QRectF content = block->literalContentRect(theme);
  const qreal maxOffset = block->codeMaxLineWidth() - content.width();
  require(maxOffset > 40.0, "line should overflow enough to scroll well past a margin");
  // Park just shy of the far-right end so a right-edge click used to trip the (un-clamped)
  // margin-scroll — exactly the user's "scrolled near the end" scenario.
  const qreal parkedOffset = maxOffset - 40.0;
  controller.codeFenceScroll().setOffset(code->id(), parkedOffset);

  SelectionRange captured;
  QObject::connect(&view, &EditorView::selectionChanged, &view,
                   [&captured](SelectionRange s, HitTestResult) { captured = s; });

  const TextFontMetrics metrics(theme.codeFont());
  const qreal charWidth = metrics.horizontalAdvance(QLatin1Char('a'));
  const qreal y = content.top() + theme.codeLineHeight() * 0.5;
  // Press near the RIGHT edge of the visible window. Under the bug the offset increased and the
  // content shifted left, so the drag anchor ended up left of the pressed pixel ("jumped left").
  const QPointF pressPos(content.right() - charWidth * 1.5, y);
  QMouseEvent press(QEvent::MouseButtonPress, pressPos, pressPos, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
  QApplication::sendEvent(view.viewport(), &press);

  // The caret was placed at a visible spot, so the offset must be untouched — this is the fix.
  require(qAbs(controller.codeFenceScroll().offsetFor(code->id()) - parkedOffset) < 0.5,
          QStringLiteral(
              "clicking a visible code-fence position must not scroll the content away from the click; offset=%1")
              .arg(controller.codeFenceScroll().offsetFor(code->id())));

  // Drag a little further right; the anchor must stay under the press, not jump sideways.
  const QPointF dragPos(content.right() - charWidth * 0.5, y);
  QMouseEvent move(QEvent::MouseMove, dragPos, dragPos, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
  QApplication::sendEvent(view.viewport(), &move);

  require(captured.anchor.text.nodeId.isValid(), "drag should have produced a selection");
  const qreal anchorAdvance = metrics.horizontalAdvance(longLine.left(captured.anchor.text.textOffset));
  const qreal anchorViewportX = anchorAdvance - controller.codeFenceScroll().offsetFor(code->id());
  const qreal pressViewportX = pressPos.x() - content.left();
  require(
      qAbs(anchorViewportX - pressViewportX) < charWidth * 1.5,
      QStringLiteral(
          "drag anchor should stay under the press position (no sideways jump); anchorViewportX=%1 pressViewportX=%2")
          .arg(anchorViewportX)
          .arg(pressViewportX));
}

// testCodeFenceCaretRectFollowsHorizontalScroll
// paintInsertionCursor (and the IME cursor rectangle) consume effectiveCursorRect, which subtracts a
// scrollable code fence's horizontal offset. Before the fix both used cursorHit_.cursorRect directly
// (the natural advance), so in a scrolled code fence the caret sat at ~line width — far outside the
// viewport — while the text had scrolled left underneath it.
void testCodeFenceCaretRectFollowsHorizontalScroll() {
  SettingsOverride wrapOff("markdown/codeBlockWrap", false);
  DocumentSession session;
  EditorView view;
  EditorController controller;
  controller.attach(&session, &view);

  const QString longLine(400, QLatin1Char('a'));
  session.setMarkdownText(QStringLiteral("```\n") + longLine + QStringLiteral("\n```"), false);
  view.resize(640, 320);
  view.setDocument(session.document());

  MarkdownNode* code = blockAt(session, 0);
  const BlockLayout* block = requireViewBlock(view, code->id(), QStringLiteral("scrollable code fence"));
  const RenderTheme theme = view.theme();
  const QRectF content = block->literalContentRect(theme);
  const qreal maxOffset = block->codeMaxLineWidth() - content.width();
  require(maxOffset > 1.0, "line should overflow enough to scroll");
  controller.codeFenceScroll().setOffset(code->id(), maxOffset); // scrolled to the far-right end

  const TextFontMetrics metrics(theme.codeFont());
  const qreal charWidth = metrics.horizontalAdvance(QLatin1Char('a'));
  const qreal y = content.top() + theme.codeLineHeight() * 0.5;
  // Press near the right edge so the caret lands near the line end (visible only because we scrolled).
  const QPointF pressPos(content.right() - charWidth * 1.5, y);
  QMouseEvent press(QEvent::MouseButtonPress, pressPos, pressPos, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
  QApplication::sendEvent(view.viewport(), &press);

  const QRectF caret = view.effectiveCursorRect();
  require(!caret.isEmpty(), "caret rect should be valid after a click");
  // The caret must land INSIDE the content's visible span (offset-adjusted). Before the fix it sat at
  // x≈natural advance (~line width), well past the right edge and off-screen.
  require(caret.left() >= content.left() - 1.0 && caret.left() <= content.right() + 1.0,
          QStringLiteral("scrolled code-fence caret should be inside the viewport (offset-adjusted), got x=%1")
              .arg(caret.left()));
  // And specifically at the pressed character, not at the natural advance.
  require(qAbs(caret.left() - pressPos.x()) < charWidth * 2.0,
          QStringLiteral("caret should follow the horizontal scroll to the pressed character; caretX=%1 pressX=%2")
              .arg(caret.left())
              .arg(pressPos.x()));
}

// testCodeFenceScrollableSelectionRectAlignsWithDrag
// The selection HIGHLIGHT (not just the logical anchor) must land under the mouse in a scrolled
// code fence. The rects come back in document space at the content's natural advance; paint shifts
// them by -offset to match the translated text. Asserting the offset-adjusted span equals the
// press/drag viewport span guards against a highlight that drifts off the characters it covers
// (e.g. from a TextFontMetrics-vs-TextLayout divergence, a double offset, or a stale offset).
void testCodeFenceScrollableSelectionRectAlignsWithDrag() {
  SettingsOverride wrapOff("markdown/codeBlockWrap", false);
  DocumentSession session;
  EditorView view;
  EditorController controller;
  controller.attach(&session, &view);

  const QString longLine(400, QLatin1Char('a'));
  session.setMarkdownText(QStringLiteral("```\n") + longLine + QStringLiteral("\n```"), false);
  view.resize(640, 320);
  view.setDocument(session.document());

  MarkdownNode* code = blockAt(session, 0);
  const RenderTheme theme = view.theme();
  const TextFontMetrics metrics(theme.codeFont());
  const qreal charWidth = metrics.horizontalAdvance(QLatin1Char('a'));
  const BlockLayout* block = view.blockLayoutForNode(code->id());
  require(block != nullptr && block->type() == BlockType::CodeFence, "code fence block should resolve");
  const QRectF content = block->literalContentRect(theme);
  const qreal maxOffset = block->codeMaxLineWidth() - content.width();
  controller.codeFenceScroll().setOffset(code->id(), maxOffset);

  SelectionRange captured;
  QObject::connect(&view, &EditorView::selectionChanged, &view,
                   [&captured](SelectionRange s, HitTestResult) { captured = s; });
  const qreal y = content.top() + theme.codeLineHeight() * 0.5;
  const QPointF pressPos(content.left() + 120.0, y);
  const QPointF dragPos(content.left() + 420.0, y);
  QMouseEvent press(QEvent::MouseButtonPress, pressPos, pressPos, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
  QApplication::sendEvent(view.viewport(), &press);
  QMouseEvent move(QEvent::MouseMove, dragPos, dragPos, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
  QApplication::sendEvent(view.viewport(), &move);

  const BlockLayout* blk = view.blockLayoutForNode(code->id());
  const QVector<QRectF> rects = blk->selectionRects(captured, theme);
  require(!rects.isEmpty(), "drag should produce at least one selection rect");
  const qreal offset = controller.codeFenceScroll().offsetFor(code->id());
  const qreal rectLeftVx = rects.first().left() - offset - content.left();
  const qreal rectRightVx = rects.last().right() - offset - content.left();
  const qreal spanLeft = qMin(rectLeftVx, rectRightVx);
  const qreal spanRight = qMax(rectLeftVx, rectRightVx);
  const qreal pressVx = pressPos.x() - content.left();
  const qreal dragVx = dragPos.x() - content.left();
  require(qAbs(spanLeft - qMin(pressVx, dragVx)) < charWidth * 1.5,
          QStringLiteral("selection span left should sit under the drag start; spanLeft=%1 expected=%2")
              .arg(spanLeft)
              .arg(qMin(pressVx, dragVx)));
  require(qAbs(spanRight - qMax(pressVx, dragVx)) < charWidth * 1.5,
          QStringLiteral("selection span right should sit under the drag end; spanRight=%1 expected=%2")
              .arg(spanRight)
              .arg(qMax(pressVx, dragVx)));
}

// testCodeFenceHitKeepsScrollControllerAcrossLayoutReset
// Regression for the "drag selection shifts left, more the further I scroll" bug. rebuildLayout's
// no-document branch (reached e.g. when the app applies theme/zoom before a file is open) handed
// back a fresh DocumentLayout, dropping the CodeFenceScrollController that attach() had wired onto
// the previous one. The paint path reads the controller from the EditorView directly (so the text
// scrolled correctly), but DocumentLayout::hitTest forwards its OWN stored member — which was now
// null — so clicks mapped at offset 0. Drag selections therefore landed on characters offset by
// the full scroll amount from where the user pointed. The fix re-wires the controller onto any
// (re)created layout in rebuildLayout.
void testCodeFenceHitKeepsScrollControllerAcrossLayoutReset() {
  SettingsOverride wrapOff("markdown/codeBlockWrap", false);
  DocumentSession session;
  EditorView view;
  EditorController controller;
  controller.attach(&session, &view);

  // Force a rebuild with no document yet (mimics setTheme/setZoom applied before a file is opened):
  // pre-fix this replaced layout_ and dropped the controller.
  view.setTheme(view.theme());

  const QString longLine(400, QLatin1Char('a'));
  session.setMarkdownText(QStringLiteral("```\n") + longLine + QStringLiteral("\n```"), false);
  view.resize(640, 320);
  view.setDocument(session.document());

  MarkdownNode* code = blockAt(session, 0);
  const BlockLayout* block = view.blockLayoutForNode(code->id());
  require(block != nullptr && block->type() == BlockType::CodeFence, "code fence block should resolve");
  const RenderTheme theme = view.theme();
  const QRectF content = block->literalContentRect(theme);
  const qreal maxOffset = block->codeMaxLineWidth() - content.width();
  require(maxOffset > 1.0, "line should overflow enough to scroll");
  controller.codeFenceScroll().setOffset(code->id(), maxOffset); // scrolled to the far-right end

  // A click at the right edge of the visible window must map near the line END. Under the bug the
  // hit saw a null controller (offset 0), so a right-edge click resolved to offset ~0 (the start).
  const QPointF clickAtEnd(content.right() - 6.0, content.top() + theme.codeLineHeight() * 0.5);
  const HitTestResult hit = view.hitTest(clickAtEnd);
  require(hit.blockId == code->id(), "click should hit the code fence");
  require(
      hit.textOffset > longLine.size() - 12,
      QStringLiteral("scrolled-to-end right-edge click should map near the line end (hit must see the offset); got %1")
          .arg(hit.textOffset));
}

// A click in the gap below a NON-last block must NOT resolve to the trailing BlockAfter zone.
// hitTest used to return BlockAfter(nearestBlock) for ANY click below a block's bottom (not just
// the last block), so clicking the gap after a block — and typing — called insertBlockAfterCurrentBlock
// and inserted a brand-new paragraph (the user's "empty line I can click into and type" between a
// heading and the following text). BlockAfter is only valid below the LAST block. To reproduce
// deterministically (independent of inter-block gap size), we click below a SHORT block that is
// followed by a TALLER block: the tall block's centre sits far enough below that the short block
// stays the nearest-by-centre for clicks just below its bottom, exercising exactly the buggy branch.
void testGapClickBelowNonLastBlockIsNotTrailingBlockAfter() {
  DocumentSession session;
  EditorView view;
  EditorController controller;
  controller.attach(&session, &view);
  session.setMarkdownText(QStringLiteral("Intro paragraph.\n\n# A Heading Line\n\nFinal paragraph."), false);
  view.resize(800, 600);
  view.setDocument(session.document());

  MarkdownNode* intro = blockAt(session, 0);
  MarkdownNode* heading = blockAt(session, 1);
  MarkdownNode* finalPara = blockAt(session, 2);
  const BlockLayout* introBlock = requireViewBlock(view, intro->id(), QStringLiteral("intro"));
  const BlockLayout* headingBlock = requireViewBlock(view, heading->id(), QStringLiteral("heading"));
  const BlockLayout* finalBlock = requireViewBlock(view, finalPara->id(), QStringLiteral("final"));

  const qreal windowTop = introBlock->rect().bottom();
  const qreal windowBottom = (introBlock->rect().center().y() + headingBlock->rect().center().y()) / 2.0;
  require(windowBottom > windowTop + 1.0,
          QStringLiteral("test setup expects a gap below the intro block where it is the nearest block"));
  const QPointF gapClick(introBlock->rect().left() + 8.0, (windowTop + windowBottom) / 2.0);
  const HitTestResult gapHit = view.hitTest(gapClick);
  require(gapHit.isValid(), QStringLiteral("gap click should resolve to a valid hit"));
  require(gapHit.zone != HitTestResult::Zone::BlockAfter,
          QStringLiteral("clicking the gap below a non-last block must NOT be the trailing BlockAfter zone"));
  require(gapHit.blockId == intro->id() || gapHit.blockId == heading->id(),
          QStringLiteral("gap click should snap to the intro or the heading, not signal a new block"));

  // Typing at that hit must not spawn a new top-level block.
  controller.activateHit(gapHit);
  require(controller.inputController().insertText(QStringLiteral("1")),
          QStringLiteral("typing after the gap click should be handled"));
  require(session.document().root().children().size() == 3,
          QStringLiteral("typing in the gap must not insert a new paragraph (still 3 top-level blocks)"));

  // The trailing position below the LAST block is unchanged: still BlockAfter.
  const QPointF trailingClick(finalBlock->rect().left() + 8.0, finalBlock->rect().bottom() + 60.0);
  const HitTestResult trailingHit = view.hitTest(trailingClick);
  require(trailingHit.zone == HitTestResult::Zone::BlockAfter,
          QStringLiteral("clicking below the last block should still be the trailing BlockAfter zone"));
}

void testCssContentOriginSharedByHitCursorAndSelection() {
  DocumentSession session;
  EditorView view;
  view.resize(800, 600);
  const RenderTheme theme = RenderTheme::fromDefinition(
      CssThemeMapper::fromCss(QStringLiteral("p, h1, li { padding: 17px 23px; border: 3px solid black; }"),
                              QStringLiteral("geometry-origin"), QString()));
  view.setTheme(theme);
  session.setMarkdownText(QStringLiteral("Paragraph text\n\n# Heading text\n\n- List item text\n"), false);
  view.setDocument(session.document());
  const QVector<MarkdownNode*> nodes{blockAt(session, 0), blockAt(session, 1), listItemAt(session, 2, 0)};
  for (const auto* node : nodes) {
    const auto* block = view.blockLayoutForNode(node->id());
    require(block != nullptr, "CSS geometry block should exist");
    require(block->inlineLayout() != nullptr, "CSS geometry block should have text");
    const auto localCaret = block->inlineLayout()->cursorRect(3);
    const auto expectedCaret = localCaret.translated(block->inlineTextOrigin());
    const auto hit = view.hitTest(view.mapDocumentToViewport(expectedCaret.center()));
    require(hit.blockId == node->id(), "CSS content click should hit its block");
    const auto restored = view.hitForCursorPosition(hit.cursorPosition());
    require(qAbs(restored.cursorRect.x() - hit.cursorRect.x()) < 0.01 &&
                qAbs(restored.cursorRect.y() - hit.cursorRect.y()) < 0.01,
            "restoring a CSS content caret must use the same origin as hit testing");
    const auto localRects = block->inlineLayout()->selectionRects(0, 3);
    const auto documentRects = block->selectionRectsSelfForOffsets(0, 3, theme);
    require(!localRects.isEmpty() && localRects.size() == documentRects.size(),
            "CSS content should expose selection geometry");
    require(qAbs(documentRects.front().top() - localRects.front().translated(block->inlineTextOrigin()).top()) < 0.01,
            "selection must use the same CSS content origin as the caret");
  }
}

void testSwitchingHtmlSourceKeepsTheClickedBlockInPlace() {
  DocumentSession session;
  EditorView view;
  EditorController controller;
  controller.attach(&session, &view);
  const QString before = QStringLiteral("Before\n\n").repeated(30);
  session.setMarkdownText(before + QStringLiteral("<div style=\"height: 240px;\">First block.</div>\n\n") +
                              QStringLiteral("<div>Second block.</div>\n\n") + QStringLiteral("After\n\n").repeated(30),
                          false);
  view.resize(700, 400);
  view.setDocument(session.document());
  view.show();
  QApplication::processEvents();
  const auto* first = blockAt(session, 30);
  const auto* second = blockAt(session, 31);
  view.restoreViewportPosition({before.size(), 20, 0, true, false}, {});
  const auto clickBlock = [&](NodeId id) {
    const auto* block = view.blockLayoutForNode(id);
    require(block != nullptr, "HTML switch fixture must have a block layout");
    const auto point = view.mapDocumentToViewport(block->rect().topLeft() + QPointF(30, 8));
    require(view.viewport()->rect().contains(point.toPoint()), "HTML switch click must be visible");
    QMouseEvent press(QEvent::MouseButtonPress, point, point, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(view.viewport(), &press);
    QMouseEvent release(QEvent::MouseButtonRelease, point, point, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(view.viewport(), &release);
  };
  clickBlock(first->id());
  const auto beforeSwitch = view.mapDocumentToViewport(view.blockLayoutForNode(second->id())->rect().topLeft());
  clickBlock(second->id());
  require(controller.htmlLiteral().currentBlockId() == second->id(), "the clicked HTML block must become editable");
  const auto afterSwitch = view.mapDocumentToViewport(view.blockLayoutForNode(second->id())->rect().topLeft());
  require(qAbs(beforeSwitch.y() - afterSwitch.y()) <= 1,
          "switching HTML source must pin the clicked block before collapsing the old source");
  const auto paragraph = blockAt(session, 32)->id();
  const auto paragraphTop = view.mapDocumentToViewport(view.blockLayoutForNode(paragraph)->rect().topLeft()).y();
  clickBlock(paragraph);
  require(!controller.htmlLiteral().isEditing() && controller.selection().cursorPosition().blockId == paragraph,
          "clicking a paragraph must leave HTML editing and activate the clicked text");
  require(qAbs(view.mapDocumentToViewport(view.blockLayoutForNode(paragraph)->rect().topLeft()).y() - paragraphTop) <=
              1,
          "leaving HTML editing must retain the clicked paragraph's position");
  const auto unchanged = session.markdownText().toString();
  require(controller.inputController().insertText("X"), "typing after leaving HTML editing must work");
  controller.undo();
  require(session.markdownText().toString() == unchanged, "typing after switching blocks must remain undoable");
}

void testNestedHtmlSourceSwitchKeepsTheClickedChildInPlace() {
  DocumentSession session;
  EditorView view;
  EditorController controller;
  controller.attach(&session, &view);
  const QString before = QStringLiteral("Before\n\n").repeated(30);
  const QString containers = QStringLiteral("<div class=\"outer\">\n\n<section>\n\n");
  const QString markdown = before + containers +
                           QStringLiteral("<div style=\"height: 240px;\">First child.</div>\n\n") +
                           QStringLiteral("<div>Second child.</div>\n\nChild paragraph.\n\n</section>\n\n</div>\n\n") +
                           QStringLiteral("After\n\n").repeated(30);
  session.setMarkdownText(markdown, false);
  view.resize(700, 500);
  view.setDocument(session.document());
  view.show();
  QApplication::processEvents();
  const auto outer = blockAt(session, 30)->id();
  const auto first = blockAt(session, 32)->id();
  const auto second = blockAt(session, 33)->id();
  const auto paragraph = blockAt(session, 34)->id();
  view.restoreViewportPosition({before.size() + containers.size(), 40, 0, true, false}, {});
  const auto screenTop = [&](NodeId id) {
    const auto* block = view.blockLayoutForNode(id);
    require(block != nullptr, "nested HTML fixture must have a block layout");
    return view.mapDocumentToViewport(block->rect().topLeft()).y();
  };
  const auto clickBlock = [&](NodeId id) {
    const auto* block = view.blockLayoutForNode(id);
    require(block && block->rect().height() > 8, "nested HTML click target must have visible content");
    const auto point = view.mapDocumentToViewport(block->rect().topLeft() + QPointF(30, 8));
    require(view.viewport()->rect().contains(point.toPoint()), "nested HTML click must be inside the viewport");
    QMouseEvent press(QEvent::MouseButtonPress, point, point, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(view.viewport(), &press);
    QMouseEvent release(QEvent::MouseButtonRelease, point, point, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(view.viewport(), &release);
  };
  require(view.blockLayoutForNode(outer)->rect().contains(view.blockLayoutForNode(second)->rect().center()),
          "HTML children must be laid out inside their shared outer container");
  clickBlock(first);
  const auto secondTop = screenTop(second);
  clickBlock(second);
  require(controller.htmlLiteral().currentBlockId() == second, "the nested clicked HTML child must become editable");
  require(
      qAbs(screenTop(second) - secondTop) <= 1,
      QStringLiteral("nested source switching must pin the child rather than its outer container: before=%1 after=%2")
          .arg(secondTop)
          .arg(screenTop(second)));
  QEventLoop pendingEvents;
  QTimer::singleShot(350, &pendingEvents, &QEventLoop::quit);
  pendingEvents.exec();
  require(qAbs(screenTop(second) - secondTop) <= 1, "deferred layout must retain the nested child anchor");
  const auto paragraphTop = screenTop(paragraph);
  clickBlock(paragraph);
  require(!controller.htmlLiteral().isEditing() && controller.selection().cursorPosition().blockId == paragraph,
          "clicking nested Markdown must exit HTML editing at that paragraph");
  require(qAbs(screenTop(paragraph) - paragraphTop) <= 1,
          "collapsing nested HTML source must retain the clicked Markdown child");
  require(session.markdownText().toString() == markdown && !controller.undoStack().canUndo(),
          "nested representation switches must preserve source and undo history");
  require(controller.inputController().insertText("X"), "nested Markdown must accept typing after source switching");
  controller.undo();
  require(session.markdownText().toString() == markdown, "typing after nested source switching must undo exactly");
  controller.redo();
  require(session.markdownText().toString() != markdown, "typing after nested source switching must redo");
  controller.undo();
  require(session.markdownText().toString() == markdown, "nested source history must remain repeatable");
}

void testHtmlActivationRetainsMeasuredSurroundingBlocks() {
  DocumentSession session;
  EditorView view;
  EditorController controller;
  controller.attach(&session, &view);
  view.resize(700, 400);
  view.setTheme(RenderTheme::fromDefinition(
      CssThemeMapper::fromCss("#write{max-width:640px;padding:20px}p{font-size:16px;margin:12px 0}"
                              "p:nth-child(even){font-size:24px;margin:30px 0}",
                              "html-transition", {})));
  const QString before = (QStringLiteral("Paragraph **with** words ").repeated(20) + "\n\n").repeated(60);
  session.setMarkdownText(before + "<div>Editable HTML.</div>\n\n" + before, false);
  view.setDocument(session.document());
  view.show();
  QApplication::processEvents();
  const auto id = blockAt(session, 60)->id();
  view.restoreViewportPosition({before.size(), 140, 0, true, false}, {});
  QApplication::processEvents();
  const auto* block = view.blockLayoutForNode(id);
  const auto screenTop = view.mapDocumentToViewport(block->rect().topLeft()).y();
  const auto point = view.mapDocumentToViewport(block->rect().topLeft() + QPointF(30, 8));
  QMouseEvent press(QEvent::MouseButtonPress, point, point, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
  QApplication::sendEvent(view.viewport(), &press);
  QMouseEvent release(QEvent::MouseButtonRelease, point, point, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
  QApplication::sendEvent(view.viewport(), &release);
  QEventLoop pendingEvents;
  QTimer::singleShot(350, &pendingEvents, &QEventLoop::quit);
  pendingEvents.exec();
  const auto finalTop = view.mapDocumentToViewport(view.blockLayoutForNode(id)->rect().topLeft()).y();
  require(qAbs(screenTop - finalTop) <= 1,
          QStringLiteral("HTML activation must retain measured surroundings: before=%1 after=%2")
              .arg(screenTop)
              .arg(finalTop));
}

void testHtmlSourceActivationPublishesOnlyTheFinalCaret() {
  for (const QString& html : {QStringLiteral("<div style=\"text-align: center;\">Centered text.</div>\n"),
                              QStringLiteral("<div>\nfirst row\nsecond row\n</div>\n"),
                              QStringLiteral("<div>\n") + QStringLiteral("<p>Another row.</p>\n").repeated(100) +
                                  QStringLiteral("</div>\n")}) {
    DocumentSession session;
    EditorView view;
    EditorController controller;
    controller.attach(&session, &view);
    const QString before = QStringLiteral("Before\n\n").repeated(30);
    const QString markdown = before + html + QStringLiteral("\nAfter\n").repeated(30);
    session.setMarkdownText(markdown, false);
    view.resize(700, 400);
    const auto* node = blockAt(session, 30);
    require(node->type() == BlockType::HtmlBlock, "HTML activation fixture must contain a literal HTML block");
    // A previous caret can be far away from the HTML under the pointer.
    CursorPosition previous;
    previous.blockId = blockAt(session, 60)->id();
    previous.text.nodeId = previous.blockId;
    controller.selection().setCursorPosition(previous);
    view.setDocument(session.document());
    view.show();
    QApplication::processEvents();
    view.restoreViewportPosition({before.size(), 20, 0, true, false}, {});
    QApplication::processEvents();
    const auto* rendered = view.blockLayoutForNode(node->id());
    require(rendered != nullptr, "rendered HTML must have a block layout");
    const qreal blockScreenY = view.mapDocumentToViewport(rendered->rect().topLeft()).y();
    const auto click = view.mapDocumentToViewport(rendered->rect().topLeft() + QPointF(30, 8)).toPoint();
    int published = 0;
    const auto changed =
        QObject::connect(&controller.selection(), &SelectionController::selectionChanged, &view,
                         [&](SelectionRange selection, HitTestResult) {
                           ++published;
                           const auto* block = view.blockLayoutForNode(selection.focus.blockId);
                           require(controller.htmlLiteral().isEditing() && block && block->literalEditing(),
                                   "HTML source activation must not publish a caret against preview geometry");
                         });
    QMouseEvent press(QEvent::MouseButtonPress, click, click, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(view.viewport(), &press);
    QMouseEvent release(QEvent::MouseButtonRelease, click, click, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(view.viewport(), &release);
    require(published == 1, "HTML source activation must publish only one final selection");
    const auto cursor = controller.selection().cursorPosition();
    const auto* source = view.blockLayoutForNode(node->id());
    require(source != nullptr, "editable HTML source must have a block layout");
    const auto caret = view.hitForCursorPosition(cursor).cursorRect;
    require(cursor.blockId == node->id() && cursor.text.textOffset == 0,
            "clicking rendered HTML should start editing at its source entry, not the trailing newline");
    require(source->literalContentRect(view.theme()).contains(caret.center()),
            "the HTML edit caret must stay inside its measured source box");
    require(qAbs(view.mapDocumentToViewport(source->rect().topLeft()).y() - blockScreenY) <= 1,
            "activating HTML source must preserve the clicked block's screen position");
    QEventLoop pendingEvents;
    QTimer::singleShot(80, &pendingEvents, &QEventLoop::quit);
    pendingEvents.exec();
    require(view.hitForCursorPosition(cursor).cursorRect == caret,
            "the HTML edit caret must not drift after queued layout and paint events");
    require(session.markdownText().toString() == markdown && !controller.undoStack().canUndo(),
            "opening the HTML source must not modify the document or create history");
    QObject::disconnect(changed);
    auto inside = cursor;
    inside.text.textOffset = 5;
    inside.text.sourceOffset = 5;
    controller.selection().setCursorPosition(inside);
    require(controller.exitHtmlEditMode() && controller.enterHtmlEditMode(),
            "the HTML edit command must allow leaving and reopening its source");
    require(SelectionRange{controller.selection().cursorPosition(), inside}.isCollapsed(),
            "reopening HTML source from a command must retain the existing source caret");
  }
}

int main(int argc, char** argv) {
  if (qgetenv("QT_QPA_PLATFORM").isEmpty()) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
  }
  QApplication app(argc, argv);
  // codeBlockWrapEnabled() reads a default-constructed QSettings(); without org/app names the
  // SettingsOverride below writes to a location the production code reads inconsistently, so the
  // wrap setting never takes effect (the markdown-prefs gotcha).
  QCoreApplication::setOrganizationName(QStringLiteral("MuffinTest"));
  QCoreApplication::setApplicationName(QStringLiteral("EditorViewHitTestTest"));
#define RUN_TEST(test) runTest(#test, test)
  RUN_TEST(testNestedHtmlSourceSwitchKeepsTheClickedChildInPlace);
  RUN_TEST(testHtmlActivationRetainsMeasuredSurroundingBlocks);
  RUN_TEST(testSwitchingHtmlSourceKeepsTheClickedBlockInPlace);
  RUN_TEST(testHtmlSourceActivationPublishesOnlyTheFinalCaret);
  RUN_TEST(testClickAfterTextStopsBeforeLineBreak);
  RUN_TEST(testWrappedParagraphMarginHits);
  RUN_TEST(testCssContentOriginSharedByHitCursorAndSelection);
  RUN_TEST(testCrossBlockClickPreservesScreenPosition);
  RUN_TEST(testFirstClickInFormattedParagraphsAndLists);
  RUN_TEST(testGapClickBelowNonLastBlockIsNotTrailingBlockAfter);
  RUN_TEST(testDefinitionPlaceholderHitKeepsCursorInSlot);
  RUN_TEST(testReferenceDefinitionsReflowAndKeepSourcePositions);
  RUN_TEST(testEmptyLinkDefinitionTitlePlaceholderOnlyWhenFocused);
  RUN_TEST(testDefinitionBoundaryHitPlacesCursorAtSourceEdges);
  RUN_TEST(testNoTitleDefinitionRightEdgeHasNoInvisibleQuote);
  RUN_TEST(testDefinitionTokenModelDrivesSyntaxAndSlots);
  RUN_TEST(testDefinitionSyntaxHitChoosesNearestEditableSlot);
  RUN_TEST(testFootnoteWhileTyping);
  RUN_TEST(testFootnoteDefinitionUsesTokenPath);
  RUN_TEST(testFocusedEmptyFootnoteDefinitionSlotSuppressesPlaceholder);
  RUN_TEST(testClickBelowLastBlockHitsBlockAfterWithDistinctCursorRect);
  RUN_TEST(testBlockAfterCursorSurvivesRebuild);
  RUN_TEST(testNoVirtualTrailingParagraphBelowEmptyLastParagraph);
  RUN_TEST(testNoWrapCodeFenceCursorStaysOnSingleRow);
  RUN_TEST(testScrollableCodeFenceHitRespectsHorizontalOffset);
  RUN_TEST(testScrollableCodeFenceDragAnchorStaysUnderPress);
  RUN_TEST(testCodeFenceClickDoesNotScrollAwayFromPress);
  RUN_TEST(testCodeFenceCaretRectFollowsHorizontalScroll);
  RUN_TEST(testCodeFenceScrollableSelectionRectAlignsWithDrag);
  RUN_TEST(testCodeFenceHitKeepsScrollControllerAcrossLayoutReset);
#undef RUN_TEST
  QApplication::clipboard()->clear();
  return 0;
}
