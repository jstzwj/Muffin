#include "EditorViewTestUtils.h"
#include "math/MathRenderer.h"
#include "document/BlockPredicates.h"
#include "editor/BlockEditContext.h"
#include "render/BlockLayout.h"

#include <QElapsedTimer>

using namespace muffin;

void testIndentedParagraphProjectionCoordinates() {
  const QVector<QPair<QString, QString>> cases = {
      {QStringLiteral("**标题**\n正文。"), QStringLiteral("标题\n正文。")},
      {QStringLiteral("重复 **重复**，**粗 *斜***与[重复](https://example.com)。"),
       QStringLiteral("重复 重复，粗 斜与重复。")},
      {QStringLiteral("** 3. 自定义位置放入设置：**"), QStringLiteral("** 3. 自定义位置放入设置：**")},
      {QStringLiteral("一个**“功能菜单”**。"), QStringLiteral("一个**“功能菜单”**。")},
      {QStringLiteral("一个“**快捷键**”，而不是“**功能菜单**”。"), QStringLiteral("一个“快捷键”，而不是“功能菜单”。")},
  };
  for (const QString& newline : {QStringLiteral("\n"), QStringLiteral("\r\n")}) {
    for (int indent = 0; indent <= 3; ++indent) {
      const QString spaces(indent, QLatin1Char(' '));
      for (const auto& entry : cases) {
        const QString source = spaces + QString(entry.first).replace("\n", newline + spaces);
        const QString expected = spaces + QString(entry.second).replace("\n", "\n" + spaces);
        const QString prefix = QStringLiteral("前言。") + newline + newline;
        DocumentSession session;
        session.setMarkdownText(prefix + source + newline, false);
        const auto* node = blockAt(session, 1);
        require(paragraphContentStartIncludingCommonMarkIndent(session.markdownText(), node->sourceRange().byteStart) ==
                    prefix.size(),
                "editable content includes the paragraph's original indentation");
        const qsizetype base = prefix.size() - node->sourceRange().byteStart;
        require(base == -indent, "paragraph indentation precedes its block-relative AST origin");
        InlineProjection projection(node->inlines(), source, {}, base, 16, 0, {}, true);
        require(QString(projection.displayText()).remove('\r') == expected,
                QStringLiteral("indent %1 (%2): display [%3], expected [%4]")
                    .arg(indent)
                    .arg(newline.size())
                    .arg(projection.displayText(), expected));
        require(QString(projection.visibleText()).remove('\r') == expected,
                "visible and display text share the same signed mapping");
        for (const auto& span : projection.spans()) {
          if (span.kind != InlineSpanKind::Text ||
              span.contentSourceEnd - span.contentSourceStart != span.displayEnd - span.displayStart)
            continue;
          // Collapsed delimiter boundaries intentionally admit multiple source positions.
          for (qsizetype i = 1; i < span.displayEnd - span.displayStart; ++i) {
            qsizetype sourceOffset = -1, displayOffset = -1;
            require(projection.sourceOffsetForDisplayOffset(span.displayStart + i, sourceOffset) &&
                        sourceOffset == span.contentSourceStart + i,
                    "each displayed character maps to its original source, including repeated Chinese text");
            require(projection.displayOffsetForSourceOffset(sourceOffset, displayOffset) &&
                        displayOffset == span.displayStart + i,
                    "source/display offsets round-trip without indentation drift");
          }
        }
      }
    }
  }
}

void testIndentedParagraphPreviewAndEditing() {
  for (const QString& newline : {QStringLiteral("\n"), QStringLiteral("\r\n")}) {
    for (int indent = 0; indent <= 3; ++indent) {
      const QString spaces(indent, QLatin1Char(' '));
      const QString prefix = QStringLiteral("前言。") + newline + newline;
      const QString content =
          spaces + QStringLiteral("**标题**") + newline + spaces + QStringLiteral("正文 **重复词**，重复词。");
      const QString source = prefix + content + newline;
      const QString visible = spaces + QStringLiteral("标题\n") + spaces + QStringLiteral("正文 重复词，重复词。");
      DocumentSession session;
      session.setMarkdownText(source, false);
      EditorView view;
      view.resize(900, 600);
      view.setLivePreview(true);
      view.setEditingLocked(true);
      view.setDocument(session.document());
      view.show();
      QElapsedTimer ready;
      ready.start();
      while (view.isLayoutPending() && ready.elapsed() < 5000)
        QApplication::processEvents();
      require(!view.isLayoutPending(), "cooperative split-preview layout completes");
      const auto* node = blockAt(session, 1);
      const auto* block = view.blockLayoutForNode(node->id());
      require(block && block->inlineLayout(), "split preview builds the indented paragraph");
      const auto* layout = block->inlineLayout();
      require(layout->displayText() == visible, "read-only preview has no extra markers or repeated punctuation");
      require(layout->plainText() == visible, "selectable text includes the common paragraph indentation");
      const qsizetype localSource = content.indexOf(QStringLiteral("重复"));
      const qsizetype textOffset = layout->visibleText().indexOf(QStringLiteral("重复"));
      const auto caret = layout->cursorRectForSourceOffset(localSource + 1);
      require(layout->hitTestSourceOffset({caret.left(), caret.center().y()}) == localSource + 1,
              "clicking preview text retains exact source coordinates");
      require(!layout->selectionRectsForSourceOffsets(localSource, localSource + 2).isEmpty(),
              "the bold word has selectable geometry");

      EditorController controller;
      view.setLivePreview(false);
      view.setEditingLocked(false);
      controller.attach(&session, &view);
      auto* editable = blockAt(session, 1);
      setSourceCursor(controller.selection(), editable, textOffset + 1, prefix.size() + localSource + 1);
      BlockEditContext context;
      require(BlockEditContextResolver(&session, &controller.selection()).current(context), "resolve editing source");
      require(QString(context.visibleText).remove('\r').replace('\n', ' ') == QString(visible).replace('\n', ' '),
              "editing and preview share offsets regardless of the soft-break display policy");
      require(context.cursorSourceOffset == prefix.size() + localSource + 1, "caret stays inside the selected word");
      // Exercise visible-only selection as well as source-anchored selections used by the view.
      setSourceSelection(controller.selection(), editable, editable, textOffset + 1, prefix.size() + localSource + 1,
                         textOffset + 2, prefix.size() + localSource + 2);
      require(selectedPlainText(session, controller.selection()) == QStringLiteral("复"),
              "source-anchored copy keeps exactly the selected character");
      setSelection(controller.selection(), editable, textOffset + 1, textOffset + 2);
      require(selectedPlainText(session, controller.selection()) == QStringLiteral("复"),
              QStringLiteral("indent %1: copy uses the same paragraph origin as rendering and editing: %2")
                  .arg(indent)
                  .arg(selectedPlainText(session, controller.selection())));
      require(controller.inputController().insertText(QStringLiteral("改")), "replace bold text");
      QString expected = source;
      expected.replace(prefix.size() + localSource + 1, 1, QStringLiteral("改"));
      require(session.markdownText().toString() == expected, "replacement touches only the intended occurrence");
      controller.undo();
      require(session.markdownText().toString() == source, "undo restores exact Markdown and indentation");
      controller.redo();
      require(session.markdownText().toString() == expected, "redo preserves delimiters and repeated text");
    }
  }
}

void testInlineProjectionEntityDisplayAfterEdit() {
  DocumentSession session;
  const QString markdown = QStringLiteral("Entities are decoded by renderers: &amp; &lt; &gt; &copy;.");
  session.setMarkdownText(markdown, false);
  MarkdownNode* block = blockAt(session, 0);

  // Check initial projection
  InlineProjection initialProjection(block->inlines(), markdown, InlineProjectionState{}, 0);
  require(initialProjection.isValid(), "initial entity projection should be valid");
  require(initialProjection.visibleText() == QString::fromUtf8("Entities are decoded by renderers: & < > ©."),
          QStringLiteral("initial entity visible text mismatch: %1").arg(initialProjection.visibleText()));

  // Insert 'a' at the beginning (source offset 0)
  require(session.applyTextEdit(0, 0, QStringLiteral("a")) != muffin::TextEditResult::Rejected,
          "entity edit should apply");

  const QString editedMarkdown = session.markdownText().toString();
  require(editedMarkdown == QStringLiteral("aEntities are decoded by renderers: &amp; &lt; &gt; &copy;."),
          QStringLiteral("entity edited text mismatch: %1").arg(editedMarkdown));

  block = blockAt(session, 0);
  require(block != nullptr, "block should exist after edit");

  // Extract source text the way the layout builder does it
  const SourceRange range = block->sourceRange();
  const qsizetype contentStart = sourceOffsetForLineColumn(editedMarkdown, range.lineStart, qMax(1, range.columnStart));
  const qsizetype contentEnd = sourceOffsetForLineEnd(editedMarkdown, range.lineEnd);
  const QString contentText = contentStart >= 0 && contentEnd > contentStart
                                  ? editedMarkdown.mid(contentStart, contentEnd - contentStart)
                                  : editedMarkdown;

  InlineProjection editProjection(block->inlines(), contentText, InlineProjectionState{}, contentStart);
  require(editProjection.isValid(), "post-edit entity projection should be valid");
  require(editProjection.visibleText() == QString::fromUtf8("aEntities are decoded by renderers: & < > ©."),
          QStringLiteral("post-edit entity visible text mismatch: %1").arg(editProjection.visibleText()));
}

void testInlineProjectionEntityRevealsRawSyntaxWhenActive() {
  DocumentSession session;
  const QString markdown = QStringLiteral("before &amp; &lt; after");
  session.setMarkdownText(markdown, false);
  MarkdownNode* block = blockAt(session, 0);

  // Inactive: show decoded characters
  InlineProjection inactive(block->inlines(), markdown, InlineProjectionState{}, 0);
  require(inactive.isValid(), "entity projection should be valid");
  require(inactive.visibleText() == QString::fromUtf8("before & < after"),
          QStringLiteral("inactive entity visible text mismatch: %1").arg(inactive.visibleText()));
  require(inactive.displayText() == QString::fromUtf8("before & < after"),
          QStringLiteral("inactive entity display text mismatch: %1").arg(inactive.displayText()));

  // Active on source syntax: reveal only the touched entity's raw syntax in gray.
  InlineProjectionState activeState;
  activeState.cursorSourceOffset = markdown.indexOf(QStringLiteral("&amp;"));
  InlineProjection active(block->inlines(), markdown, activeState, 0);
  require(active.isValid(), "active entity projection should be valid");
  require(active.visibleText() == QString::fromUtf8("before & < after"),
          QStringLiteral("active entity visible text mismatch: %1").arg(active.visibleText()));
  require(active.displayText() == QString::fromUtf8("before &&amp; < after"),
          QStringLiteral("active entity display text mismatch: %1").arg(active.displayText()));

  int hiddenCount = 0;
  int entityContentCount = 0;
  for (const InlineProjectionSpan& span : active.spans()) {
    if (span.kind == InlineSpanKind::HiddenSyntax && span.type == InlineType::Text) {
      ++hiddenCount;
    }
    // Entity content spans: source range is shorter than display length (decoded char)
    if (span.kind == InlineSpanKind::Text && span.type == InlineType::Text) {
      const QString display = active.displayText().mid(static_cast<int>(span.displayStart),
                                                       static_cast<int>(span.displayEnd - span.displayStart));
      // Entity decoded chars: source range is wider than 1 char display
      if (span.sourceEnd - span.sourceStart > 1 && display.size() == 1) {
        ++entityContentCount;
      }
    }
  }
  require(hiddenCount == 1, QStringLiteral("expected 1 hidden entity span, got %1").arg(hiddenCount));
  require(entityContentCount == 2, QStringLiteral("expected 2 entity content spans, got %1").arg(entityContentCount));

  InlineProjectionState visibleActiveState;
  visibleActiveState.cursorVisibleOffset = QStringLiteral("before & ").size();
  InlineProjection visibleActive(block->inlines(), markdown, visibleActiveState, 0);
  require(visibleActive.isValid(), "visible-active entity projection should be valid");
  require(visibleActive.displayText() == QString::fromUtf8("before & <&lt; after"),
          QStringLiteral("visible-active entity display text mismatch: %1").arg(visibleActive.displayText()));
}

void testInlineProjectionKeepsValidEntitiesDecodedAfterBrokenEntityEdit() {
  DocumentSession session;
  const QString original = QStringLiteral("Entities are decoded by renderers: &amp; &lt; &gt; &copy;.");
  session.setMarkdownText(original, false);
  const qsizetype copyAmp = original.indexOf(QStringLiteral("&copy;"));
  require(copyAmp >= 0, "copy entity ampersand should exist");
  require(session.applyTextEdit(copyAmp, 1, QString()) != muffin::TextEditResult::Rejected,
          "copy entity ampersand delete should apply");

  const QString markdown = QStringLiteral("Entities are decoded by renderers: &amp; &lt; &gt; copy;.");
  require(session.markdownText().toString() == markdown,
          QStringLiteral("broken trailing entity markdown mismatch: %1").arg(session.markdownText().toString()));
  MarkdownNode* block = blockAt(session, 0);

  InlineProjection projection(block->inlines(), markdown, InlineProjectionState{}, 0);
  require(projection.isValid(), "broken trailing entity projection should be valid");
  require(projection.visibleText() == QString::fromUtf8("Entities are decoded by renderers: & < > copy;."),
          QStringLiteral("broken trailing entity visible text mismatch: %1").arg(projection.visibleText()));
  require(projection.displayText() == QString::fromUtf8("Entities are decoded by renderers: & < > copy;."),
          QStringLiteral("broken trailing entity display text mismatch: %1").arg(projection.displayText()));
}

void testInlineProjectionEntityDisplayAfterEditMultiParagraph() {
  DocumentSession session;
  const QString markdown = QStringLiteral("First paragraph.\n\nEntities: &amp; &lt; &gt; &copy;.");
  session.setMarkdownText(markdown, false);

  MarkdownNode* block = blockAt(session, 1);
  require(block != nullptr, "entity block should exist");
  require(block->type() == BlockType::Paragraph, "entity block should be paragraph");

  const SourceRange range = block->sourceRange();
  const qsizetype contentStart = sourceOffsetForLineColumn(markdown, range.lineStart, qMax(1, range.columnStart));
  const qsizetype contentEnd = sourceOffsetForLineEnd(markdown, range.lineEnd);
  require(contentStart >= 0 && contentEnd > contentStart, "entity block content range should be valid");
  const QString contentText = markdown.mid(contentStart, contentEnd - contentStart);

  InlineProjection initialProjection(block->inlines(), contentText, InlineProjectionState{},
                                     contentStart - range.byteStart);
  require(initialProjection.isValid(), "initial multi-paragraph entity projection should be valid");
  require(initialProjection.visibleText() == QString::fromUtf8("Entities: & < > \xC2\xA9."),
          QStringLiteral("initial visible text mismatch: %1").arg(initialProjection.visibleText()));

  // Edit the first paragraph to trigger local re-parse of a slice containing the second paragraph
  require(session.applyTextEdit(0, 0, QStringLiteral("x")) != muffin::TextEditResult::Rejected,
          "multi-paragraph entity edit should apply");

  const QString editedMarkdown = session.markdownText().toString();
  require(editedMarkdown == QStringLiteral("xFirst paragraph.\n\nEntities: &amp; &lt; &gt; &copy;."),
          QStringLiteral("multi-paragraph edited text mismatch: %1").arg(editedMarkdown));

  block = blockAt(session, 1);
  require(block != nullptr, "entity block should still exist after edit");
  require(block->type() == BlockType::Paragraph, "entity block should still be paragraph");

  const SourceRange editedRange = block->sourceRange();
  const qsizetype editedStart =
      sourceOffsetForLineColumn(editedMarkdown, editedRange.lineStart, qMax(1, editedRange.columnStart));
  const qsizetype editedEnd = sourceOffsetForLineEnd(editedMarkdown, editedRange.lineEnd);
  require(editedStart >= 0 && editedEnd > editedStart, "post-edit content range should be valid");
  const QString editedContentText = editedMarkdown.mid(editedStart, editedEnd - editedStart);

  InlineProjection editProjection(block->inlines(), editedContentText, InlineProjectionState{},
                                  editedStart - editedRange.byteStart);
  require(editProjection.isValid(), "post-edit multi-paragraph entity projection should be valid");
  require(editProjection.visibleText() == QString::fromUtf8("Entities: & < > \xC2\xA9."),
          QStringLiteral("post-edit visible text mismatch: %1").arg(editProjection.visibleText()));
}

void testInlineMathOpeningMarkerHitEntersContent() {
  DocumentSession session;
  const QString markdown = QStringLiteral("inline math $E = mc^2$.");
  session.setMarkdownText(markdown, false);
  MarkdownNode* block = blockAt(session, 0);
  const qsizetype mathStart = markdown.indexOf(QLatin1Char('$'));

  InlineLayout::BuildOptions options;
  options.sourceBase = 0;
  options.projectionState.cursorSourceOffset = mathStart + 1;
  InlineLayout layout;
  const RenderTheme theme = RenderTheme::defaultTheme();
  layout.build(block->inlines(), markdown, theme, 900.0, theme.paragraphFont(), options);
  require(layout.mathAtomCount() == 0, "active inline math should not collapse to atom");

  const QRectF markerStart = layout.cursorRectForSourceOffset(mathStart);
  const QRectF contentStart = layout.cursorRectForSourceOffset(mathStart + 1);
  const QPointF markerPoint((markerStart.left() + contentStart.left()) / 2.0, markerStart.center().y());
  const qsizetype hitSourceOffset = layout.hitTestSourceOffset(markerPoint);
  require(hitSourceOffset == mathStart + 1,
          QStringLiteral("inline math opening marker hit should enter content: %1 vs %2")
              .arg(hitSourceOffset)
              .arg(mathStart + 1));
}

void testDoubleDollarMathDisplayAndCoordinates() {
  const QString tex = QStringLiteral("\\sum_{i=1}^n \\frac{1}{i}");
  const QString prefix = QStringLiteral("\u4e2d\u6587\U0001f600 ");
  const QString markdown = prefix + QStringLiteral("$$") + tex + QStringLiteral("$$ after");
  DocumentSession session;
  session.setMarkdownText(markdown, false);
  const auto* block = blockAt(session, 0);
  const qsizetype start = prefix.size(), contentStart = start + 2, contentEnd = contentStart + tex.size();
  const RenderTheme theme = RenderTheme::defaultTheme();
  InlineLayout::BuildOptions options;
  options.sourceBase = 0;
  InlineLayout collapsed;
  collapsed.build(block->inlines(), markdown, theme, 900.0, theme.paragraphFont(), options);
  require(collapsed.mathAtomCount() == 1 && !collapsed.displayText().contains(tex),
          "inactive double-dollar math should render as one native atom");
  const auto rects = collapsed.mathAtomRects({});
  const auto displayMath = math::MathRenderer().render(tex, theme, true, 900.0);
  const auto textMath = math::MathRenderer().render(tex, theme, false, 900.0);
  require(rects.size() == 1 && displayMath.valid() && textMath.valid(), "formula geometries should exist");
  require(qAbs(rects.front().width() - displayMath.size.width()) < 0.01 &&
              qAbs(rects.front().height() - displayMath.size.height()) < 0.01 &&
              displayMath.size.height() > textMath.size.height(),
          "double dollars should use display-style fractions and operator limits");
  for (qreal ratio : {0.1, 0.5, 0.9}) {
    const QPointF point(rects.front().left() + rects.front().width() * ratio, rects.front().center().y());
    const qsizetype hit = collapsed.hitTestSourceOffset(point);
    require(hit >= contentStart && hit <= contentEnd, "collapsed formula hits should enter TeX content");
  }

  options.projectionState.cursorSourceOffset = contentStart;
  InlineLayout active;
  active.build(block->inlines(), markdown, theme, 900.0, theme.paragraphFont(), options);
  require(active.mathAtomCount() == 0 && active.displayText() == markdown,
          "active double-dollar math should reveal both delimiters");
  for (qsizetype offset = start; offset < contentStart; ++offset) {
    const auto left = active.cursorRectForSourceOffset(offset);
    const auto right = active.cursorRectForSourceOffset(offset + 1);
    require(active.hitTestSourceOffset({(left.left() + right.left()) / 2, left.center().y()}) == contentStart,
            "clicking either opening dollar should enter formula content");
  }
  for (qsizetype offset = contentStart; offset <= contentEnd; ++offset) {
    require(active.hitTestSourceOffset(active.cursorRectForSourceOffset(offset).center()) == offset,
            QStringLiteral("double-dollar caret should round-trip UTF-16 offset %1").arg(offset));
  }

  // Programmatically created AST nodes have no parser coordinates to fall back on.
  InlineLayout synthesized;
  synthesized.build({InlineNode::inlineMath(tex, QStringLiteral("$$"))},
                    QStringLiteral("$$") + tex + QStringLiteral("$$"), theme, 900.0, theme.paragraphFont(),
                    InlineLayout::BuildOptions{});
  require(synthesized.mathAtomCount() == 1 &&
              qAbs(synthesized.mathAtomRects({}).front().height() - displayMath.size.height()) < 0.01,
          "synthesized math should retain its delimiter and display style");
}

void testInlineProjectionForwardBiasAtInlineEnd() {
  QVector<InlineNode> inlines;
  inlines.push_back(InlineNode::text(QStringLiteral("vendored ")));
  inlines.push_back(InlineNode::code(QStringLiteral("cmark-gfm")));

  const QString markdown = QStringLiteral("vendored `cmark-gfm`");
  InlineProjectionState state;
  state.cursorSourceOffset = markdown.size();
  InlineProjection projection(inlines, markdown, state);

  qsizetype displayOffset = -1;
  require(projection.displayOffsetForSourceOffset(markdown.size(), InlineProjectionBias::Forward, displayOffset),
          "projection forward display mapping should succeed at inline end");
  require(displayOffset == projection.displayText().size(),
          "projection forward display offset should reach inline end");

  qsizetype sourceOffset = -1;
  require(projection.sourceOffsetForDisplayOffset(displayOffset, InlineProjectionBias::Forward, sourceOffset),
          "projection forward source mapping should succeed at inline end");
  require(sourceOffset == markdown.size(), "projection forward source offset should reach inline end");
}

void testInlineProjectionSpanContracts() {
  InlineProjectionState inactive;
  InlineProjectionState activeStrong;
  activeStrong.cursorSourceOffset = 2;
  requireProjectionSpans({InlineNode::strong(QStringLiteral("**"), {InlineNode::text(QStringLiteral("x"))})},
                         QStringLiteral("**x**"), activeStrong,
                         {
                             {InlineType::Strong, InlineSpanKind::OpenMarker, 0, 2, 0, 2, 0, 2, 0, 0},
                             {InlineType::Text, InlineSpanKind::Text, 2, 3, 2, 3, 2, 3, 0, 1},
                             {InlineType::Strong, InlineSpanKind::CloseMarker, 3, 5, 3, 5, 3, 5, 1, 1},
                         },
                         QStringLiteral("**x**"), QStringLiteral("x"), "active strong span contract");
  requireProjectionSpans({InlineNode::strong(QStringLiteral("**"), {InlineNode::text(QStringLiteral("x"))})},
                         QStringLiteral("**x**"), inactive,
                         {
                             {InlineType::Text, InlineSpanKind::Text, 0, 5, 2, 3, 0, 1, 0, 1},
                         },
                         QStringLiteral("x"), QStringLiteral("x"), "inactive strong span contract");

  InlineProjectionState activeCode;
  activeCode.cursorSourceOffset = 1;
  requireProjectionSpans({InlineNode::code(QStringLiteral("#"))}, QStringLiteral("`#`"), activeCode,
                         {
                             {InlineType::Code, InlineSpanKind::OpenMarker, 0, 1, 0, 1, 0, 1, 0, 0},
                             {InlineType::Code, InlineSpanKind::Text, 1, 2, 1, 2, 1, 2, 0, 1},
                             {InlineType::Code, InlineSpanKind::CloseMarker, 2, 3, 2, 3, 2, 3, 1, 1},
                         },
                         QStringLiteral("`#`"), QStringLiteral("#"), "active code span contract");
  requireProjectionSpans({InlineNode::code(QStringLiteral("#"))}, QStringLiteral("`#`"), inactive,
                         {
                             {InlineType::Code, InlineSpanKind::Text, 0, 3, 1, 2, 0, 1, 0, 1},
                         },
                         QStringLiteral("#"), QStringLiteral("#"), "inactive code span contract");

  InlineProjectionState activeMath;
  activeMath.cursorSourceOffset = 1;
  requireProjectionSpans({InlineNode::inlineMath(QStringLiteral("x"))}, QStringLiteral("$x$"), activeMath,
                         {
                             {InlineType::InlineMath, InlineSpanKind::OpenMarker, 0, 1, 0, 1, 0, 1, 0, 0},
                             {InlineType::InlineMath, InlineSpanKind::Text, 1, 2, 1, 2, 1, 2, 0, 1},
                             {InlineType::InlineMath, InlineSpanKind::CloseMarker, 2, 3, 2, 3, 2, 3, 1, 1},
                         },
                         QStringLiteral("$x$"), QStringLiteral("x"), "active inline math span contract");
  requireProjectionSpans({InlineNode::inlineMath(QStringLiteral("x"))}, QStringLiteral("$x$"), inactive,
                         {
                             {InlineType::InlineMath, InlineSpanKind::Text, 0, 3, 1, 2, 0, 1, 0, 1},
                         },
                         QStringLiteral("x"), QStringLiteral("x"), "inactive inline math span contract");

  // Link-ness is an orthogonal wrapping attribute (span.link), decoupled from span.type: the link's
  // own structural markers (OpenMarker/HiddenSyntax) carry the Link type, but the WRAPPED content
  // keeps its real type (Text here) and is flagged link=true. This is what lets an image-link
  // [![alt](img)](url) keep type=Image so it renders, instead of being clobbered to Link.
  InlineProjectionState activeLink;
  activeLink.cursorSourceOffset = 1;
  requireProjectionSpans({InlineNode::link(QStringLiteral("u"), QString(), {InlineNode::text(QStringLiteral("x"))})},
                         QStringLiteral("[x](u)"), activeLink,
                         {
                             {InlineType::Link, InlineSpanKind::OpenMarker, 0, 1, 0, 1, 0, 1, 0, 0},
                             {InlineType::Text, InlineSpanKind::Text, 1, 2, 1, 2, 1, 2, 0, 1},
                             {InlineType::Link, InlineSpanKind::HiddenSyntax, 2, 6, 2, 6, 2, 6, 1, 1},
                         },
                         QStringLiteral("[x](u)"), QStringLiteral("x"), "active link span contract");
  requireProjectionSpans({InlineNode::link(QStringLiteral("u"), QString(), {InlineNode::text(QStringLiteral("x"))})},
                         QStringLiteral("[x](u)"), inactive,
                         {
                             {InlineType::Text, InlineSpanKind::Text, 1, 2, 1, 2, 0, 1, 0, 1},
                         },
                         QStringLiteral("x"), QStringLiteral("x"), "inactive link span contract");

  InlineProjectionState activeImage;
  activeImage.cursorSourceOffset = 2;
  requireProjectionSpans({InlineNode::image(QStringLiteral("u"), QStringLiteral("x"), QString())},
                         QStringLiteral("![x](u)"), activeImage,
                         {
                             {InlineType::Image, InlineSpanKind::OpenMarker, 0, 2, 0, 2, 0, 2, 0, 0},
                             {InlineType::Image, InlineSpanKind::Atom, 0, 7, 2, 3, 2, 3, 0, 1},
                             {InlineType::Image, InlineSpanKind::HiddenSyntax, 3, 7, 3, 7, 3, 7, 1, 1},
                         },
                         QStringLiteral("![x](u)"), QStringLiteral("x"), "active image span contract");
  requireProjectionSpans({InlineNode::image(QStringLiteral("u"), QStringLiteral("x"), QString())},
                         QStringLiteral("![x](u)"), inactive,
                         {
                             {InlineType::Image, InlineSpanKind::Atom, 0, 7, 0, 7, 0, 1, 0, 1},
                         },
                         QStringLiteral("x"), QStringLiteral("x"), "inactive image span contract");
}

void testInlineHtmlImageProjectionContract() {
  DocumentSession session;
  const QString markdown = QStringLiteral(
      "<a href=\"LICENSE\"><img src=\"license.svg\" alt=\"License\"><img src=\"platform.svg\" alt=\"Platform\"></a>");
  session.setMarkdownText(markdown, false);
  MarkdownNode* block = blockAt(session, 0);

  InlineProjection projection(block->inlines(), markdown, InlineProjectionState{}, 0);
  require(projection.isValid(), "inline html image projection should be valid");

  int imageAtomCount = 0;
  bool foundLicense = false;
  bool foundPlatform = false;
  for (const InlineProjectionSpan& span : projection.spans()) {
    if (span.type != InlineType::Image || span.kind != InlineSpanKind::Atom) {
      continue;
    }
    ++imageAtomCount;
    foundLicense = foundLicense || span.href == QStringLiteral("license.svg");
    foundPlatform = foundPlatform || span.href == QStringLiteral("platform.svg");
  }
  require(imageAtomCount == 2, "inline html image projection should emit both image atoms");
  require(foundLicense, "inline html image projection should keep first image src");
  require(foundPlatform, "inline html image projection should keep second image src");
  require(projection.visibleText() == QStringLiteral("LicensePlatform"),
          QStringLiteral("inline html image visible text mismatch: %1").arg(projection.visibleText()));
}

void testCjkPunctuationProjection() {
  DocumentSession session;
  const QString phrase = QStringLiteral("格式");
  const QString following = QStringLiteral("紧接中文");
  for (const QString& marker :
       {QStringLiteral("*"), QStringLiteral("**"), QStringLiteral("_"), QStringLiteral("__"), QStringLiteral("***")}) {
    for (const QString& punctuation : {QStringLiteral("："), QStringLiteral("……"), QStringLiteral("..."),
                                       QStringLiteral("。"), QStringLiteral("，"), QStringLiteral(".")}) {
      const QString formatted = phrase + punctuation;
      const QString source = marker + formatted + marker + following;
      session.setMarkdownText(source, false);
      const auto& inlines = blockAt(session, 0)->inlines();
      requireProjectionRoundTrip(inlines, source, marker.size() + 1, formatted + following, source,
                                 "reveal and edit CJK emphasis without adding whitespace");
      const InlineProjection collapsed(inlines, source, {});
      require(collapsed.displayText() == formatted + following &&
                  collapsed.spans().front().bold == (marker.size() >= 2) &&
                  collapsed.spans().front().italic == (marker.size() != 2) && !collapsed.spans().back().bold &&
                  !collapsed.spans().back().italic,
              QStringLiteral("style should apply only inside the markers in [%1]").arg(source));
    }
  }

  const QString prefix = QStringLiteral("打开");
  const QString suffix = QStringLiteral("。然后我又使用");
  for (const QString& address : {QStringLiteral("http://127.0.0.1:3080"), QStringLiteral("https://example.org/中文"),
                                 QStringLiteral("www.example.org/中文")}) {
    const QString source = (address.startsWith(QStringLiteral("www.")) ? prefix + u' ' : prefix) + address + suffix;
    session.setMarkdownText(source, false);
    auto* block = blockAt(session, 0);
    const InlineProjection projection(block->inlines(), source, {});
    const qsizetype linkEnd = source.size() - suffix.size();
    require(block->inlines().at(1).sourceEnd() == linkEnd && projection.displayText() == source &&
                projection.spans().at(1).link && projection.spans().at(1).sourceEnd == linkEnd &&
                !projection.spans().back().link,
            QStringLiteral("the link must stop before the sentence punctuation in [%1]").arg(source));
  }

  const QString adjacentSource = QStringLiteral("打开https://example.org/%E3%80%82。https://example.net/路径，正文");
  session.setMarkdownText(adjacentSource, false);
  const auto& adjacentLinks = blockAt(session, 0)->inlines();
  QStringList destinations;
  for (const auto& node : adjacentLinks) {
    if (node.type() == InlineType::Link)
      destinations.push_back(node.href());
  }
  require(destinations == QStringList{QStringLiteral("https://example.org/%E3%80%82"),
                                      QStringLiteral("https://example.net/路径")} &&
              InlineProjection(adjacentLinks, adjacentSource, {}).displayText() == adjacentSource,
          "each bare URL stops at the first unencoded sentence separator");

  const QString explicitLink = QStringLiteral("[链接](https://example.org/中文，正文)");
  session.setMarkdownText(explicitLink, false);
  require(blockAt(session, 0)->inlines().front().href() == QStringLiteral("https://example.org/中文，正文"),
          "explicit link destinations may contain CJK punctuation");
}

void testParsedNestedEmphasisProjection() {
  DocumentSession session;
  for (const QString& marker : {QStringLiteral("***"), QStringLiteral("___")}) {
    const QString content = QStringLiteral("粗斜体");
    const QString source = marker + content + marker;
    session.setMarkdownText(source, false);
    const auto& inlines = blockAt(session, 0)->inlines();

    InlineProjectionState after;
    after.cursorSourceOffset = source.size();
    InlineProjection collapsed(inlines, source, after);
    require(collapsed.displayText() == content && collapsed.visibleText() == content,
            QStringLiteral("collapsed nested emphasis displayed [%1]").arg(collapsed.displayText()));
    require(collapsed.spans().size() == 1 && collapsed.spans().front().bold && collapsed.spans().front().italic,
            "the rendered characters should have both styles");

    requireProjectionRoundTrip(inlines, source, marker.size() + 1, content, source,
                               "active nested emphasis should reveal each marker exactly once");
  }

  const QVector<QPair<QString, QString>> cases = {
      {QStringLiteral("***粗斜体**"), QStringLiteral("*粗斜体")},
      {QStringLiteral("**粗斜体***"), QStringLiteral("粗斜体*")},
      {QStringLiteral("**粗***斜*"), QStringLiteral("粗斜")},
      {QStringLiteral("🧁 ***粗斜体*** \\*"), QStringLiteral("🧁 粗斜体 *")},
  };
  for (const auto& [source, expected] : cases) {
    session.setMarkdownText(source, false);
    InlineProjection projection(blockAt(session, 0)->inlines(), source, {});
    require(
        projection.displayText() == expected,
        QStringLiteral("source [%1] displayed [%2], expected [%3]").arg(source, projection.displayText(), expected));
  }
}

void testInlineProjectionMappingMatrix() {
  requireProjectionRoundTrip({InlineNode::emphasis(QStringLiteral("*"), {InlineNode::text(QStringLiteral("x"))})},
                             QStringLiteral("*x*"), 1, QStringLiteral("x"), QStringLiteral("*x*"),
                             "emphasis projection should be valid");
  requireProjectionRoundTrip({InlineNode::strong(QStringLiteral("**"), {InlineNode::text(QStringLiteral("x"))})},
                             QStringLiteral("**x**"), 2, QStringLiteral("x"), QStringLiteral("**x**"),
                             "strong projection should be valid");
  requireProjectionRoundTrip({InlineNode::strikethrough(QStringLiteral("~~"), {InlineNode::text(QStringLiteral("x"))})},
                             QStringLiteral("~~x~~"), 2, QStringLiteral("x"), QStringLiteral("~~x~~"),
                             "strikethrough projection should be valid");
  requireProjectionRoundTrip({InlineNode::code(QStringLiteral("x"))}, QStringLiteral("`x`"), 1, QStringLiteral("x"),
                             QStringLiteral("`x`"), "code projection should be valid");
  requireProjectionRoundTrip({InlineNode::inlineMath(QStringLiteral("x"))}, QStringLiteral("$x$"), 1,
                             QStringLiteral("x"), QStringLiteral("$x$"), "inline math projection should be valid");
  requireProjectionRoundTrip(
      {InlineNode::link(QStringLiteral("https://example.com"), QString(), {InlineNode::text(QStringLiteral("label"))})},
      QStringLiteral("[label](https://example.com)"), 2, QStringLiteral("label"),
      QStringLiteral("[label](https://example.com)"), "link projection should be valid");
  requireProjectionRoundTrip(
      {InlineNode::image(QStringLiteral("https://example.com/image.png"), QStringLiteral("alt"), QString())},
      QStringLiteral("![alt](https://example.com/image.png)"), 2, QStringLiteral("alt"),
      QStringLiteral("![alt](https://example.com/image.png)"), "image projection should be valid");
  requireProjectionRoundTrip(
      {InlineNode::strong(QStringLiteral("**"),
                          {InlineNode::text(QStringLiteral("bold ")),
                           InlineNode::emphasis(QStringLiteral("*"), {InlineNode::text(QStringLiteral("em"))})})},
      QStringLiteral("**bold *em***"), 9, QStringLiteral("bold em"), QStringLiteral("**bold *em***"),
      "nested inline projection should be valid");
  requireProjectionRoundTrip({InlineNode::text(QStringLiteral("alpha"))}, QStringLiteral("  alpha"), 0,
                             QStringLiteral("  alpha"), QStringLiteral("  alpha"),
                             "leading spaces omitted by CommonMark AST should remain editable text");
}

void testInlineCodeCaretLeftAndBackspaceAfterCjk() {
  DocumentSession session;
  EditorView view;
  EditorController controller;
  controller.attach(&session, &view);
  view.resize(900, 400);

  // User repro: CJK character immediately preceding inline code (`如`#`、` and `（`Cmd+Shift+E`）`).
  const QString markdown = QStringLiteral("如`#`、`##`、`###`");
  session.setMarkdownText(markdown, false);
  view.setDocument(session.document());
  MarkdownNode* para = blockAt(session, 0);
  require(para != nullptr, "paragraph should exist");

  // Place caret right after opening backtick (before '#'), sourceOffset = 2.
  CursorPosition inside;
  inside.blockId = para->id();
  inside.text.nodeId = para->id();
  inside.text.sourceOffset = 2;
  controller.selection().setCursorPosition(inside);
  view.setSelectionRange(controller.selection().selection());
  const BlockLayout* block = view.blockLayoutForNode(para->id());
  require(block && block->inlineLayout(), "inline layout should exist");
  const QRectF afterOpenTick = block->inlineLayout()->cursorRectForSourceOffset(2);
  const QRectF beforeOpenTick = block->inlineLayout()->cursorRectForSourceOffset(1);
  // Before the fix, active Code Text overlapped OpenMarker so sourceOffset 1 and 2 resolved to
  // the exact same display position and painted identical caret rects.
  require(beforeOpenTick != afterOpenTick,
          "caret before opening backtick must not collapse onto caret after opening backtick");

  // Verify strict monotonic projection mapping across `如` + `` `#` `` + `、`.
  {
    InlineProjectionState activeState;
    activeState.cursorSourceOffset = 2;
    InlineProjection activeProj(para->inlines(), markdown, activeState);
    for (qsizetype offset = 0; offset <= 4; ++offset) {
      qsizetype displayOffset = -1;
      require(activeProj.displayOffsetForSourceOffset(offset, InlineProjectionBias::Forward, displayOffset),
              "active code projection forward display mapping should succeed");
      require(
          displayOffset == offset,
          QStringLiteral("active code forward mapping mismatch at offset %1 (got %2)").arg(offset).arg(displayOffset));
    }
  }

  // One Left press moves from after '`' (offset 2) to directly before '`' (offset 1), NOT past '如'.
  require(pressKey(controller.inputController(), &view, Qt::Key_Left), "first Left should succeed");
  require(controller.selection().cursorPosition().text.sourceOffset == 1,
          "first Left from after opening backtick should land before opening backtick");
  const BlockLayout* afterLeft1 = view.blockLayoutForNode(para->id());
  require(afterLeft1 && afterLeft1->inlineLayout(), "inline layout should remain valid after Left");
  require(afterLeft1->inlineLayout()->displayText().contains(QLatin1Char('`')),
          "inline code markers should stay revealed at opening backtick boundary");
  require(afterLeft1->inlineLayout()->cursorRectForSourceOffset(1) != afterOpenTick,
          "visual caret must move off the post-backtick position on first Left press");

  // Second Left press moves one character to before '如' (offset 0).
  require(pressKey(controller.inputController(), &view, Qt::Key_Left), "second Left should succeed");
  require(controller.selection().cursorPosition().text.sourceOffset == 0,
          "second Left should move before preceding CJK character");

  // Backspace from right after opening backtick (offset 2) must delete '`' itself, not '如'.
  controller.selection().setCursorPosition(inside);
  view.setSelectionRange(controller.selection().selection());
  require(controller.inputController().deleteBackward(), "Backspace after opening backtick should succeed");
  require(session.markdownText().toString() == QStringLiteral("如#`、`##`、`###`"),
          "Backspace after opening backtick must delete the backtick, not the preceding CJK char");

  // Active inline math must stay un-collapsed (no math atom) while its markers are revealed.
  session.setMarkdownText(QStringLiteral("值$x+1$后"), false);
  view.setDocument(session.document());
  MarkdownNode* mathPara = blockAt(session, 0);
  const BlockLayout* inactiveMathBlock = view.blockLayoutForNode(mathPara->id());
  require(inactiveMathBlock && inactiveMathBlock->inlineLayout() &&
              inactiveMathBlock->inlineLayout()->mathAtomCount() > 0,
          "inactive inline math should render as a math atom");
  CursorPosition insideMath;
  insideMath.blockId = mathPara->id();
  insideMath.text.nodeId = mathPara->id();
  insideMath.text.sourceOffset = 2;
  controller.selection().setCursorPosition(insideMath);
  view.setSelectionRange(controller.selection().selection());
  const BlockLayout* activeMathBlock = view.blockLayoutForNode(mathPara->id());
  require(activeMathBlock && activeMathBlock->inlineLayout() && activeMathBlock->inlineLayout()->mathAtomCount() == 0,
          "active inline math must reveal raw TeX without collapsing into a math atom");
}

int main(int argc, char** argv) {
  if (qgetenv("QT_QPA_PLATFORM").isEmpty()) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
  }
  QApplication app(argc, argv);
#define RUN_TEST(test) runTest(#test, test)
  RUN_TEST(testIndentedParagraphProjectionCoordinates);
  RUN_TEST(testIndentedParagraphPreviewAndEditing);
  RUN_TEST(testInlineProjectionEntityDisplayAfterEdit);
  RUN_TEST(testInlineProjectionEntityRevealsRawSyntaxWhenActive);
  RUN_TEST(testInlineProjectionKeepsValidEntitiesDecodedAfterBrokenEntityEdit);
  RUN_TEST(testInlineProjectionEntityDisplayAfterEditMultiParagraph);
  RUN_TEST(testInlineMathOpeningMarkerHitEntersContent);
  RUN_TEST(testDoubleDollarMathDisplayAndCoordinates);
  RUN_TEST(testInlineProjectionForwardBiasAtInlineEnd);
  RUN_TEST(testInlineProjectionSpanContracts);
  RUN_TEST(testInlineHtmlImageProjectionContract);
  RUN_TEST(testCjkPunctuationProjection);
  RUN_TEST(testParsedNestedEmphasisProjection);
  RUN_TEST(testInlineProjectionMappingMatrix);
  RUN_TEST(testInlineCodeCaretLeftAndBackspaceAfterCjk);
#undef RUN_TEST
  QApplication::clipboard()->clear();
  return 0;
}
