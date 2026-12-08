#include "editor/TextBlockCommandBuilder.h"

#include "document/MarkdownNode.h"
#include "document/BlockPredicates.h"
#include "document/GraphemeDeletion.h"
#include "document/NodeNavigation.h"
#include "document/PendingBlockMarker.h"
#include "document/SourceRangeUtil.h"
#include "document/ListItemSource.h"
#include "editor/InlineSplit.h"

#include <QSettings>
#include <QStringList>

#include <utility>

namespace muffin {
namespace {

bool hasBlockQuoteAncestor(const MarkdownNode* node) {
  for (const MarkdownNode* parent = node ? node->parent() : nullptr; parent; parent = parent->parent()) {
    if (parent->type() == BlockType::BlockQuote) {
      return true;
    }
  }
  return false;
}

int blockQuoteDepth(const MarkdownNode* node) {
  int depth = 0;
  for (const MarkdownNode* parent = node ? node->parent() : nullptr; parent; parent = parent->parent()) {
    if (parent->type() == BlockType::BlockQuote) {
      ++depth;
    }
  }
  return depth;
}

template <typename Text> qsizetype lineStartForOffset(const Text& text, qsizetype offset) {
  qsizetype lineStart = qBound<qsizetype>(0, offset, text.size());
  while (lineStart > 0 && text.at(lineStart - 1) != QLatin1Char('\n')) {
    --lineStart;
  }
  return lineStart;
}

QString blockQuotePrefixForLine(const QString& line) {
  QString prefix;
  qsizetype index = 0;
  while (index < line.size()) {
    const qsizetype markerStart = index;
    while (index < line.size() && line.at(index) == QLatin1Char(' ')) {
      ++index;
    }
    if (index >= line.size() || line.at(index) != QLatin1Char('>')) {
      break;
    }
    ++index;
    if (index < line.size() && line.at(index) == QLatin1Char(' ')) {
      ++index;
    }
    prefix += line.mid(markerStart, index - markerStart);
  }
  return prefix;
}

struct BlockQuoteMarkerRange {
  qsizetype start = -1;
  qsizetype end = -1;
  bool valid = false;
};

BlockQuoteMarkerRange nthBlockQuoteMarkerRange(const QString& line, int depth) {
  BlockQuoteMarkerRange range;
  if (depth <= 0) {
    return range;
  }

  qsizetype index = 0;
  int currentDepth = 0;
  while (index < line.size()) {
    while (index < line.size() && line.at(index) == QLatin1Char(' ')) {
      ++index;
    }
    if (index >= line.size() || line.at(index) != QLatin1Char('>')) {
      return range;
    }

    const qsizetype markerStart = index;
    ++index;
    if (index < line.size() && line.at(index) == QLatin1Char(' ')) {
      ++index;
    }
    ++currentDepth;
    if (currentDepth == depth) {
      range.start = markerStart;
      range.end = index;
      range.valid = true;
      return range;
    }
  }
  return range;
}

QString leadingSpaces(qsizetype count) {
  return QString(qMax<qsizetype>(0, count), QLatin1Char(' '));
}

// editor/indentSize is stored as a combo INDEX (PrefsEditorPage shows "2"/"4"/"8" at rows 0/1/2),
// not the literal indent count. This is the single place that maps index -> space count, so a future
// author can never accidentally read the raw int and silently break indentation.
int indentUnit() {
  static const int units[] = {2, 4, 8};
  const int idx = QSettings().value(QStringLiteral("editor/indentSize"), 0).toInt();
  return units[qBound(0, idx, 2)];
}

bool alignIndentEnabled() {
  return QSettings().value(QStringLiteral("editor/alignIndent"), false).toBool();
}

// markdown/orderedList: 0 = sequential (1. 2. 3.), 1 = every item starts at 1 (1. 1. 1.).
bool orderedListSequential() {
  return QSettings().value(QStringLiteral("markdown/orderedList"), 0).toInt() != 1;
}

template <typename Text> qsizetype lineEndForOffset(const Text& text, qsizetype offset) {
  qsizetype lineEnd = qBound<qsizetype>(0, offset, text.size());
  while (lineEnd < text.size() && text.at(lineEnd) != QLatin1Char('\n')) {
    ++lineEnd;
  }
  return lineEnd;
}

// The previous ITEM sibling. Authored-split VEPs (zero-width paragraphs synthesized between
// list items) are list children too — Tab on the item after a split must still nest under the
// real previous item, not silently no-op because the immediate sibling is a VEP.
const MarkdownNode* previousItemSibling(const MarkdownNode* node) {
  for (const MarkdownNode* sibling = node ? node->previousSibling() : nullptr; sibling;
       sibling = sibling->previousSibling()) {
    const SourceRange range = sibling->sourceRange();
    if (sibling->type() == BlockType::Paragraph && range.byteEnd == range.byteStart) {
      continue; // authored-split VEP between items
    }
    return sibling;
  }
  return nullptr;
}

QString reindentListItem(QString text, qsizetype prefixLength, const QString& prefix, qsizetype continuationDelta,
                         qsizetype& caret) {
  const auto replace = [&](qsizetype start, qsizetype removed, const QString& inserted) {
    if (caret >= start + removed) {
      caret += inserted.size() - removed;
    } else if (caret >= start) {
      caret = start + inserted.size();
    }
    text.replace(start, removed, inserted);
  };
  replace(0, prefixLength, prefix);
  qsizetype line = text.indexOf(QLatin1Char('\n'));
  while (line >= 0 && line + 1 < text.size()) {
    ++line;
    const qsizetype end = lineEndForOffset(text, line);
    qsizetype leading = 0;
    while (line + leading < end && text.at(line + leading) == QLatin1Char(' '))
      ++leading;
    if (!text.mid(line, end - line).trimmed().isEmpty()) {
      if (continuationDelta > 0) {
        replace(line, 0, leadingSpaces(continuationDelta));
      } else if (continuationDelta < 0) {
        replace(line, qMin(leading, -continuationDelta), {});
      }
    }
    line = text.indexOf(QLatin1Char('\n'), line);
  }
  return text;
}

} // namespace

TextBlockCommandBuilder::TextBlockCommandBuilder(DocumentSession* session, const BlockEditContextResolver* resolver)
    : session_(session), resolver_(resolver) {
}

bool TextBlockCommandBuilder::Command::hasLocalEdit() const {
  return sourceStart >= 0 && removedLength >= 0;
}

TextBlockCommandBuilder::Command TextBlockCommandBuilder::buildTextEdit(const BlockEditContext& context,
                                                                        Operation operation, QString text) const {
  Command command;
  if (!session_ || !context.node) {
    return command;
  }

  if (!context.plainInlineEditable && context.cursorSourceOffset < context.contentRange.byteStart &&
      operation != Operation::Enter) {
    return command;
  }

  QString nextParagraph = context.contentText;
  qsizetype nextOffset =
      context.plainInlineEditable
          ? qBound<qsizetype>(0, context.cursorTextOffset, nextParagraph.size())
          : qBound<qsizetype>(0, context.cursorSourceOffset - context.contentRange.byteStart, nextParagraph.size());
  command.kind = EditTransaction::Kind::InsertText;
  command.label = QStringLiteral("Insert Text");

  switch (operation) {
  case Operation::InsertText:
    nextParagraph.insert(nextOffset, text);
    command.sourceStart = context.contentRange.byteStart + nextOffset;
    command.removedLength = 0;
    command.insertedText = text;
    nextOffset += text.size();
    command.kind = EditTransaction::Kind::InsertText;
    command.label = QStringLiteral("Insert Text");
    break;
  case Operation::Backspace:
    if (nextOffset <= 0) {
      if (context.node->type() == BlockType::ListItem) {
        // An empty list item with a previous sibling folds back into it (deletes the whole
        // marker line and retreats the caret to the previous item's content end) — this is the
        // symmetric inverse of Enter creating an empty item, and the behaviour users expect for
        // "I pressed Enter one time too many". Outdent (removing the marker to exit the list)
        // only applies when there is nothing to merge into (the sole item), otherwise it would
        // collapse to a trailing blank line that parses to no block at all, dropping the caret.
        Command mergeCmd = buildMergeWithPreviousListItem(context);
        if (mergeCmd.valid)
          return mergeCmd;
        return buildOutdentListItem(context);
      }
      // Block-quote outdent: the FIRST child of a block quote drops one nesting level on
      // backspace instead of merging. Checked before Heading so "> # Title" outdents the
      // quote rather than converting the heading, and after ListItem so "> - item" still
      // routes to list logic. Applies to empty first-child quote lines too;
      // buildOutdentBlockQuote handles the empty case so the quote is removed cleanly
      // rather than split malformedly.
      if (context.node->previousSibling() == nullptr && context.node->parent() &&
          context.node->parent()->type() == BlockType::BlockQuote) {
        return buildOutdentBlockQuote(context);
      }
      if (context.blockType == BlockType::Heading && nextParagraph.isEmpty() && context.blockRange.byteStart >= 0 &&
          context.contentRange.byteStart > context.blockRange.byteStart) {
        return buildConvertHeadingToParagraph(context);
      }
      // Backspace at the start of a paragraph that immediately follows a fenced literal block
      // (code fence / math) folds the paragraph into the block's last content line, instead of
      // the no-op that the generic paragraph merge produces (literal blocks are not "editable
      // text", so buildMergeWithPreviousParagraph cannot see them).
      if (Command literalMerge = buildMergeWithPreviousLiteralBlock(context); literalMerge.valid) {
        return literalMerge;
      }
      if (Command removeEmpty = buildRemoveEmptyParagraphAfterBlock(context); removeEmpty.valid) {
        return removeEmpty;
      }
      // Backspace at the start of a paragraph that immediately follows a thematic break eats the
      // divider instead of the no-op the generic paragraph merge produces (a thematic break has no
      // editable content, so buildMergeWithPreviousParagraph cannot see across it).
      if (Command removeRule = buildRemovePrecedingThematicBreak(context); removeRule.valid) {
        return removeRule;
      }
      return buildMergeWithPreviousParagraph(context);
    }
    {
      qsizetype tokenStart = 0, tokenEnd = 0;
      if (context.inlineProjection.foldedTokenForDeletion(nextOffset, -1, tokenStart, tokenEnd)) {
        // Render-level smart punct: caret is at a folded token's end (e.g. "--" shown as one
        // en-dash) — backspace removes the whole source token, not a single dash.
        command.sourceStart = context.contentRange.byteStart + tokenStart;
        command.removedLength = tokenEnd - tokenStart;
        command.insertedText.clear();
        nextParagraph.remove(tokenStart, tokenEnd - tokenStart);
        nextOffset = tokenStart;
      } else {
        const auto removed = graphemeDeletion(nextParagraph, nextOffset, true);
        command.sourceStart = context.contentRange.byteStart + removed.start;
        command.removedLength = removed.length;
        command.insertedText.clear();
        nextParagraph.remove(removed.start, removed.length);
        nextOffset = removed.start;
      }
    }
    command.kind = EditTransaction::Kind::DeleteText;
    command.label = QStringLiteral("Backspace");
    break;
  case Operation::Delete:
    if (nextOffset >= nextParagraph.size()) {
      if (context.node->type() == BlockType::ListItem) {
        const auto source = listItemSource(session_->markdownText(), *context.node);
        if (!source.paragraph && source.children.isValid() && source.children.start == source.content.start) {
          // The visible empty parent row and the child's marker share one source
          // line. Delete across that boundary is the forward counterpart of
          // Backspace at the child's text start: collapse exactly one list level.
          for (const auto& child : context.node->children()) {
            if (child->type() == BlockType::List && !child->children().empty()) {
              BlockEditContext childContext;
              if (resolver_->fill(*child->children().front(), childContext)) {
                return buildOutdentListItem(childContext);
              }
            }
          }
        }
        Command mergeCmd = buildMergeWithNextListItem(context);
        if (mergeCmd.valid)
          return mergeCmd;
      }
      if (context.blockType == BlockType::Heading && nextParagraph.isEmpty() && context.blockRange.byteStart >= 0 &&
          context.contentRange.byteStart > context.blockRange.byteStart) {
        return buildRemoveEmptyHeading(context);
      }
      // Delete at the end of a paragraph that immediately precedes a fenced literal block
      // (code fence / math) deletes an empty preceding paragraph or empty literal block, or
      // unwraps a non-empty literal block onto the current paragraph (symmetric to Backspace
      // across a preceding literal block).
      if (Command literalMerge = buildMergeWithNextLiteralBlock(context); literalMerge.valid) {
        return literalMerge;
      }
      // Delete at the end of a paragraph that immediately precedes a thematic break eats the
      // divider (symmetric inverse of backspace from the paragraph after it).
      if (Command removeRule = buildRemoveFollowingThematicBreak(context); removeRule.valid) {
        return removeRule;
      }
      return buildMergeWithNextParagraph(context);
    }
    {
      qsizetype tokenStart = 0, tokenEnd = 0;
      if (context.inlineProjection.foldedTokenForDeletion(nextOffset, 1, tokenStart, tokenEnd)) {
        // Render-level smart punct: caret is at a folded token's start — delete removes the whole
        // source token forward, not a single dash.
        command.sourceStart = context.contentRange.byteStart + tokenStart;
        command.removedLength = tokenEnd - tokenStart;
        command.insertedText.clear();
        nextParagraph.remove(tokenStart, tokenEnd - tokenStart);
      } else {
        const auto removed = graphemeDeletion(nextParagraph, nextOffset, false);
        command.sourceStart = context.contentRange.byteStart + removed.start;
        command.removedLength = removed.length;
        command.insertedText.clear();
        nextParagraph.remove(removed.start, removed.length);
        nextOffset = removed.start;
      }
    }
    command.kind = EditTransaction::Kind::DeleteText;
    command.label = QStringLiteral("Delete");
    break;
  case Operation::Enter:
    if (context.blockType == BlockType::Paragraph) {
      Command pendingBlock = buildConvertPendingToBlock(context);
      if (pendingBlock.valid) {
        return pendingBlock;
      }
    }
    if (context.node->type() == BlockType::LinkDefinition || context.node->type() == BlockType::FootnoteDefinition) {
      const DefinitionBlock definition = context.node->definition();
      const DefinitionFieldRange finalField =
          context.node->type() == BlockType::FootnoteDefinition ? definition.noteRange : definition.titleRange;
      if (finalField.isValid() && context.cursorSourceOffset >= finalField.end) {
        return buildInsertBlockAfter(context);
      }
    }
    if (context.node->type() == BlockType::ListItem) {
      if (context.contentText.trimmed().isEmpty()) {
        return buildExitListItem(context);
      }
      const qsizetype contentOffset =
          context.plainInlineEditable
              ? qBound<qsizetype>(0, context.cursorTextOffset, context.contentText.size())
              : qBound<qsizetype>(0, context.cursorSourceOffset - context.contentRange.byteStart,
                                  context.contentText.size());
      if (contentOffset <= 0) {
        return buildInsertListItemAbove(context);
      }
      return buildSplitListItem(context);
    }
    if (context.visibleText.isEmpty()) {
      if (hasBlockQuoteAncestor(context.node)) {
        return buildOutdentBlockQuoteEmptyParagraph(context);
      }
      return buildInsertBlockAfter(context);
    }
    if (context.cursorTextOffset <= 0) {
      return buildInsertBlockBefore(context);
    }
    if (context.cursorTextOffset >= context.visibleText.size()) {
      return buildInsertBlockAfter(context);
    }
    return buildSplitTextBlock(context, context.cursorSourceOffset - context.contentRange.byteStart);
  }

  command.fallbackSourceOffset = context.contentRange.byteStart + nextOffset;
  command.nodeHints.push_back(LocalEditNodeHint{context.node->id(),
                                                context.blockRange.byteStart >= 0 ? context.blockRange.byteStart
                                                                                  : context.contentRange.byteStart,
                                                context.node->type()});
  command.valid = true;
  command.handled = true;
  return command;
}

TextBlockCommandBuilder::Command
TextBlockCommandBuilder::buildConvertPendingToBlock(const BlockEditContext& context) const {
  // Pressing Enter on a paragraph that is exactly a fence / $$ / \[ opener
  // commits it into a real code or math block (with the caret inside the empty content).
  Command command;
  if (!session_ || !context.node || context.blockType != BlockType::Paragraph) {
    return command;
  }

  const QString content = context.contentText;
  const PendingBlockMarker marker = detectPendingBlockMarker(QStringView(content));
  if (marker.targetType == BlockType::ThematicBreak) {
    if (context.node->parent()->type() == BlockType::Document) {
      const auto& markdown = session_->markdownText();
      command = paragraphAfterBlock(markdown, *context.node);
      if (command.valid && command.sourceStart > context.blockRange.byteEnd) {
        // Include the existing terminator in the edit so the marker line is committed.
        // Keep its bytes and the caret's position below the rule.
        const qsizetype end = context.blockRange.byteEnd;
        const qsizetype terminatorLength = command.sourceStart - end;
        command.insertedText.prepend(markdown.mid(end, terminatorLength));
        command.removedLength += terminatorLength;
        command.sourceStart = end;
      }
      return command;
    }
    command = buildInsertBlockAfter(context);
    command.preferLaterEmptyAtOffset = true;
    return command;
  }
  if (!marker.commitsOnEnter()) {
    return command;
  }

  const QString inserted = marker.opener + QStringLiteral("\n\n") + marker.closer;
  const qsizetype contentStart = context.contentRange.byteStart;

  command.sourceStart = contentStart;
  command.removedLength = context.contentRange.byteEnd - contentStart;
  command.insertedText = inserted;
  command.kind = EditTransaction::Kind::SplitParagraph;
  command.label = marker.targetType == BlockType::CodeFence ? QStringLiteral("Convert to Code Block")
                                                            : QStringLiteral("Convert to Math Block");
  // Caret lands on the blank line inside the new block (opener + "\n").
  command.fallbackSourceOffset = contentStart + marker.opener.size() + 1;
  command.nodeHints.push_back(LocalEditNodeHint{context.node->id(), contentStart, marker.targetType});
  command.structureEdit = true;
  command.valid = true;
  command.handled = true;
  return command;
}

TextBlockCommandBuilder::Command
TextBlockCommandBuilder::buildInsertBlockBefore(const BlockEditContext& context) const {
  Command command;
  const qsizetype insertStart =
      context.blockRange.byteStart >= 0 ? context.blockRange.byteStart : context.contentRange.byteStart;
  if (!session_ || insertStart < 0 || !context.node) {
    return command;
  }

  command.sourceStart = insertStart;
  command.removedLength = 0;
  const QString separator = paragraphSeparatorFor(context);
  command.insertedText = separator;
  command.kind = EditTransaction::Kind::SplitParagraph;
  command.label = QStringLiteral("Insert Paragraph Before");
  command.preferredCursor = cursorFor(context.node->id(), 0);
  command.fallbackSourceOffset = insertStart + separator.size();
  command.nodeHints.push_back(
      LocalEditNodeHint{context.node->id(), command.fallbackSourceOffset, context.node->type()});
  command.structureEdit = separator != QStringLiteral("\n\n");
  command.valid = true;
  command.handled = true;
  return command;
}

// Place a top-level paragraph between the containing block and its next sibling. The
// caret is anchored to the second line break, exactly where the parser creates the
// editable empty paragraph. Preserve the existing Markdown on both sides of the edit.
TextBlockCommandBuilder::Command TextBlockCommandBuilder::paragraphAfterBlock(const PieceTable& markdown,
                                                                              const MarkdownNode& block, QString text,
                                                                              bool consumeEmptyCodeLine) {
  Command command;
  const auto& host = *block.topLevelBlock();
  const auto range = host.sourceRange();
  if (range.byteStart < 0 || range.byteEnd < range.byteStart || range.byteEnd > markdown.size())
    return command;

  int lastLine = range.lineEnd;
  const auto lineText = [&](int line) {
    const auto start = markdown.lineStartOffset(line);
    return markdown.mid(start, markdown.lineEndOffset(line) - start);
  };
  // cmark includes trailing blank lines in the source span of lists and indented code.
  while (lastLine > range.lineStart && lineText(lastLine).trimmed().isEmpty())
    --lastLine;
  qsizetype end = markdown.lineEndOffset(lastLine);
  if (end < 0)
    return command;
  qsizetype start = end;
  QString prefix;
  if (host.type() == BlockType::CodeFence && !host.isIndentedCode()) {
    const auto opener = detectPendingBlockMarker(lineText(range.lineStart));
    const auto last = detectPendingBlockMarker(lineText(lastLine));
    const bool closed = lastLine > range.lineStart && !opener.closer.isEmpty() && last.opener == last.closer &&
                        last.closer.startsWith(opener.closer);
    if (!closed && !opener.closer.isEmpty()) {
      // A fence may legally run to EOF. Close it before starting prose.
      start = end = markdown.size();
      prefix = (end && markdown.at(end - 1) != QLatin1Char('\n') ? QStringLiteral("\n") : QString()) + opener.closer;
    } else if (closed && consumeEmptyCodeLine && lastLine > range.lineStart + 1) {
      start = markdown.lineStartOffset(lastLine - 1);
      const auto closer = markdown.lineStartOffset(lastLine);
      prefix = markdown.mid(closer, end - closer);
    }
  }

  // Keep the block's existing line ending (including CRLF) before our edit.
  // The new paragraph then begins on an empty LF line, even in a CRLF gap.
  const bool hasTerminator = end < markdown.size() && markdown.at(end) == QLatin1Char('\n');
  if (hasTerminator) {
    if (start == end)
      ++start;
    else
      prefix += QLatin1Char('\n');
    ++end;
  }
  command.sourceStart = start;
  command.removedLength = end - start;
  // The parser starts a fresh Markdown document after front matter. Its first
  // empty paragraph starts on the first body line, without a leading separator.
  const bool startsDocumentBody = host.type() == BlockType::FrontMatter;
  if (!hasTerminator)
    prefix += QLatin1Char('\n');
  if (!startsDocumentBody && (text.isEmpty() || !isLiteralBlockType(host.type())))
    prefix += QLatin1Char('\n');
  command.insertedText = prefix + text;
  command.fallbackSourceOffset = start + command.insertedText.size();
  if (hasTerminator || (startsDocumentBody && text.isEmpty()))
    command.insertedText += QLatin1Char('\n');
  // If the next block started immediately after the original, give the new
  // paragraph a blank separator so typing cannot merge the two.
  if (const auto* following = host.nextSibling();
      hasTerminator && following && following->sourceRange().lineStart == lastLine + 1)
    command.insertedText += QLatin1Char('\n');
  command.nodeHints.push_back({host.id(), range.byteStart, host.type()});
  command.kind = EditTransaction::Kind::SplitParagraph;
  command.label = text.isEmpty() ? QStringLiteral("Insert Paragraph After") : QStringLiteral("Insert Text After Block");
  command.preferLaterEmptyAtOffset = text.isEmpty();
  command.valid = command.handled = true;
  return command;
}

TextBlockCommandBuilder::Command TextBlockCommandBuilder::buildInsertBlockAfter(const BlockEditContext& context) const {
  Command command;
  const qsizetype insertEnd =
      context.blockRange.byteEnd >= 0 ? context.blockRange.byteEnd : context.contentRange.byteEnd;
  if (!session_ || insertEnd < 0 || !context.node) {
    return command;
  }

  command.sourceStart = insertEnd;
  command.removedLength = 0;
  const QString separator = paragraphSeparatorFor(context);
  command.insertedText = separator;
  command.kind = EditTransaction::Kind::SplitParagraph;
  command.label = QStringLiteral("Insert Paragraph After");
  command.fallbackSourceOffset = insertEnd + separator.size();
  command.nodeHints.push_back(
      LocalEditNodeHint{context.node->id(), context.blockRange.byteStart, context.node->type()});
  command.structureEdit = separator != QStringLiteral("\n\n");
  command.valid = true;
  command.handled = true;
  return command;
}

TextBlockCommandBuilder::Command TextBlockCommandBuilder::buildSplitTextBlock(const BlockEditContext& context,
                                                                              qsizetype contentOffset) const {
  Command command;
  if (!session_ || !context.node) {
    return command;
  }

  const qsizetype boundedContentOffset = qBound<qsizetype>(0, contentOffset, context.contentText.size());
  const InlineSplitPlan splitPlan =
      context.editableNode
          ? inlineSplitPlanAt(*context.editableNode, QStringView(context.contentText), context.contentRange.byteStart,
                              context.contentRange.byteStart + boundedContentOffset)
          : InlineSplitPlan{};

  QString nextContent = context.contentText;
  qsizetype nextOffset = normalizeSplitOffset(nextContent, boundedContentOffset);
  const QString separator = paragraphSeparatorFor(context);
  QString insertion = separator;
  if (context.blockType == BlockType::Heading && context.blockRange.byteStart >= 0 &&
      context.blockRange.byteStart < context.contentRange.byteStart) {
    insertion += session_->markdownText().mid(context.blockRange.byteStart,
                                              context.contentRange.byteStart - context.blockRange.byteStart);
  }
  insertion = splitPlan.wrap(std::move(insertion));
  nextContent.insert(nextOffset, insertion);
  nextOffset += insertion.size();

  command.sourceStart = context.contentRange.byteStart;
  command.removedLength = context.contentRange.byteEnd - context.contentRange.byteStart;
  command.insertedText = nextContent;
  command.kind = EditTransaction::Kind::SplitParagraph;
  command.label = QStringLiteral("Split Paragraph");
  command.fallbackSourceOffset = context.contentRange.byteStart + nextOffset;
  command.nodeHints.push_back(
      LocalEditNodeHint{context.node->id(), context.blockRange.byteStart, context.node->type()});
  command.structureEdit = separator != QStringLiteral("\n\n");
  command.valid = true;
  command.handled = true;
  return command;
}

TextBlockCommandBuilder::Command
TextBlockCommandBuilder::buildMergeWithPreviousParagraph(const BlockEditContext& context) const {
  Command command;
  if (!session_ || !resolver_ || !context.node) {
    return command;
  }

  BlockEditContext previous;
  if (!resolver_->previousEditableTextBlock(*context.node, previous)) {
    command.valid = true;
    command.handled = false;
    return command;
  }

  const qsizetype separatorStart = previous.contentRange.byteEnd;
  const bool preserveCurrentHeadingPrefix = context.blockType == BlockType::Heading && previous.contentText.isEmpty() &&
                                            context.blockRange.byteStart >= 0 &&
                                            context.blockRange.byteStart < context.contentRange.byteStart;
  const qsizetype separatorEnd =
      preserveCurrentHeadingPrefix ? context.blockRange.byteStart : context.contentRange.byteStart;
  const qsizetype separatorLength = qMax<qsizetype>(0, separatorEnd - separatorStart);
  // Merge joins the two paragraphs by direct concatenation. We deliberately
  // do NOT insert a separator space: it is wrong for CJK and other scripts that don't use word
  // spacing, and the paragraphs' own text already carries whatever spacing the author intended.
  command.fallbackSourceOffset =
      preserveCurrentHeadingPrefix ? context.contentRange.byteStart - separatorLength : previous.contentRange.byteEnd;
  command.sourceStart = separatorStart;
  command.removedLength = separatorLength;
  command.insertedText.clear();
  command.kind = EditTransaction::Kind::DeleteText;
  command.label = QStringLiteral("Merge Paragraphs");
  if (previous.contentText.isEmpty() && context.contentText.isEmpty()) {
    // Both sides empty. When the previous block is an empty list item the merged line keeps
    // the marker text ("3423." — cmark re-parses it as a paragraph), so the caret belongs at
    // the CONTENT END: no preferredCursor, forcing resolution through fallbackSourceOffset
    // (= previous content end). A (node, 0) preference would strand it at the re-parsed
    // paragraph's START where the next backspace has nothing behind it to delete. Two empty
    // paragraphs keep the original (node, 0) preference — offset 0 IS their end.
    if (previous.node->type() != BlockType::ListItem) {
      command.preferredCursor = cursorFor(context.node->id(), 0);
      command.preferLaterEmptyAtOffset = true;
    }
    command.nodeHints.push_back(
        LocalEditNodeHint{context.node->id(), command.fallbackSourceOffset, context.node->type()});
  }
  command.valid = true;
  command.handled = true;
  return command;
}

TextBlockCommandBuilder::Command
TextBlockCommandBuilder::buildMergeWithNextParagraph(const BlockEditContext& context) const {
  Command command;
  if (!session_ || !resolver_ || !context.node) {
    return command;
  }

  BlockEditContext next;
  if (!resolver_->nextEditableTextBlock(*context.node, next)) {
    command.valid = true;
    command.handled = false;
    return command;
  }

  const qsizetype separatorStart = context.contentRange.byteEnd;
  const bool preserveNextHeadingPrefix = next.blockType == BlockType::Heading && context.contentText.isEmpty() &&
                                         next.blockRange.byteStart >= 0 &&
                                         next.blockRange.byteStart < next.contentRange.byteStart;
  const qsizetype separatorEnd = preserveNextHeadingPrefix ? next.blockRange.byteStart : next.contentRange.byteStart;
  const qsizetype separatorLength = qMax<qsizetype>(0, separatorEnd - separatorStart);
  // Merge joins the two paragraphs by direct concatenation. No separator
  // space is inserted (wrong for CJK / non-space scripts; the text already carries its spacing).
  command.fallbackSourceOffset =
      preserveNextHeadingPrefix ? next.contentRange.byteStart - separatorLength : context.contentRange.byteEnd;
  command.sourceStart = separatorStart;
  command.removedLength = separatorLength;
  command.insertedText.clear();
  command.kind = EditTransaction::Kind::DeleteText;
  command.label = QStringLiteral("Merge Paragraphs");
  command.valid = true;
  command.handled = true;
  return command;
}

TextBlockCommandBuilder::Command
TextBlockCommandBuilder::buildMergeWithPreviousLiteralBlock(const BlockEditContext& context) const {
  // Folds the current paragraph into the preceding fenced literal block (code fence or math),
  // appending the paragraph's text to the block's last content line. Returned only when the
  // paragraph's previous sibling is such a block; otherwise valid=false lets the caller fall
  // through to the generic paragraph merge (which cannot itself see literal blocks, since they
  // edit through dedicated controllers rather than the inline-text model).
  Command command;
  if (!session_ || !context.node) {
    return command;
  }

  MarkdownNode* prev = context.node->previousSibling();
  if (!prev && context.node->parent() && context.node->parent()->type() == BlockType::ListItem) {
    prev = context.node->parent()->previousSibling();
  }
  if (!prev || (prev->type() != BlockType::CodeFence && prev->type() != BlockType::MathBlock)) {
    return command;
  }

  const PieceTable& markdown = session_->markdownText();
  const SourceRange full = fullBlockSourceRange(*prev, markdown);
  if (full.byteStart < 0 || full.byteEnd <= full.byteStart || full.byteEnd > markdown.size()) {
    return command;
  }
  // The closing fence/marker is the last line covered by the block's full source range.
  const qsizetype closeLineStart = lineStartForOffset(markdown, full.byteEnd);
  const QString closingFence = markdown.mid(closeLineStart, full.byteEnd - closeLineStart);
  if (closingFence.isEmpty()) {
    return command;
  }
  // Insertion point sits right after the literal content, before the newline + closing fence, so
  // the paragraph text lands on the block's last content line rather than starting a new line.
  const qsizetype newlineAt = markdown.indexOf(QLatin1Char('\n'), full.byteStart);
  const qsizetype contentStart = (newlineAt >= 0 && newlineAt < full.byteEnd) ? newlineAt + 1 : full.byteStart;
  const qsizetype insertPos = qBound<qsizetype>(contentStart, contentStart + prev->literal().size(), closeLineStart);

  const qsizetype paraStart = context.contentRange.byteStart;
  const qsizetype paraEnd = context.contentRange.byteEnd;
  if (paraEnd < insertPos || paraStart < 0 || paraEnd > markdown.size()) {
    return command;
  }
  // Remove everything from the content tail through the paragraph (the content's trailing newline,
  // the closing fence line, any separating blank lines, and the paragraph text), then re-emit the
  // paragraph text followed by the closing fence — net effect: para text is grafted onto the last
  // content line and the fence is relocated below it.
  const QString paraText = markdown.mid(paraStart, paraEnd - paraStart);
  command.sourceStart = insertPos;
  command.removedLength = paraEnd - insertPos;
  command.insertedText = paraText + QLatin1Char('\n') + closingFence;
  // Caret lands just after the grafted text, inside the literal block — cursorForSourceOffset
  // resolves literal-block offsets and applyLocalEdit then activates the block's inline editor.
  command.fallbackSourceOffset = insertPos + paraText.size();
  command.kind = EditTransaction::Kind::DeleteText;
  command.label = QStringLiteral("Merge Into Block");
  command.structureEdit = true;
  command.valid = true;
  command.handled = true;
  return command;
}

TextBlockCommandBuilder::Command
TextBlockCommandBuilder::buildMergeWithNextLiteralBlock(const BlockEditContext& context) const {
  Command command;
  if (!session_ || !context.node) {
    return command;
  }

  MarkdownNode* next = context.node->nextSibling();
  if (!next || (next->type() != BlockType::CodeFence && next->type() != BlockType::MathBlock)) {
    return command;
  }
  if (!next->parent() || next->parent()->type() != BlockType::Document) {
    return command;
  }

  const PieceTable& markdown = session_->markdownText();
  const SourceRange nextFull = fullBlockSourceRange(*next, markdown);
  if (nextFull.byteStart < 0 || nextFull.byteEnd <= nextFull.byteStart || nextFull.byteEnd > markdown.size()) {
    return command;
  }

  // Empty paragraph immediately above a fenced literal block: drop the empty paragraph and
  // pull the caret to offset 0 inside the literal block.
  if (context.contentText.isEmpty() && context.blockRange.byteStart >= 0 &&
      context.blockRange.byteStart < nextFull.byteStart) {
    const qsizetype newlineAt = markdown.indexOf(QLatin1Char('\n'), nextFull.byteStart);
    const qsizetype openingLength =
        (newlineAt >= 0 && newlineAt < nextFull.byteEnd) ? (newlineAt + 1 - nextFull.byteStart) : 0;
    command.sourceStart = context.blockRange.byteStart;
    command.removedLength = nextFull.byteStart - context.blockRange.byteStart;
    command.insertedText.clear();
    command.fallbackSourceOffset = context.blockRange.byteStart + openingLength;
    command.kind = EditTransaction::Kind::DeleteText;
    command.label = QStringLiteral("Delete Paragraph Before Block");
    command.structureEdit = true;
    command.valid = true;
    command.handled = true;
    return command;
  }

  const qsizetype paraEnd = context.contentRange.byteEnd;
  if (paraEnd < 0 || paraEnd > nextFull.byteStart) {
    return command;
  }

  // Non-empty paragraph before an empty (or whitespace-only) literal block: remove the empty
  // block cleanly. Before a non-empty literal block: unwrap the fence and join its content onto
  // the current paragraph so no text is lost and the code/math wrapper can be dissolved.
  const QString unwrapped = next->literal().trimmed().isEmpty() ? QString() : next->literal();
  command.sourceStart = paraEnd;
  command.removedLength = nextFull.byteEnd - paraEnd;
  command.insertedText = unwrapped;
  command.fallbackSourceOffset = paraEnd;
  command.kind = EditTransaction::Kind::DeleteText;
  command.label =
      unwrapped.isEmpty() ? QStringLiteral("Delete Following Block") : QStringLiteral("Merge Following Block");
  command.structureEdit = true;
  command.valid = true;
  command.handled = true;
  return command;
}

TextBlockCommandBuilder::Command
TextBlockCommandBuilder::buildRemoveEmptyParagraphAfterBlock(const BlockEditContext& context) const {
  // Delete only the empty paragraph's separator. Merging from an earlier
  // editable leaf could erase a table's closing pipes or a container's trailing
  // child blocks, which are outside the paragraph being removed.
  Command command;
  if (!session_ || !resolver_ || !context.node || context.node->type() != BlockType::Paragraph) {
    return command;
  }
  if (!context.contentText.trimmed().isEmpty()) {
    return command;
  }
  MarkdownNode* prev = context.node->previousSibling();
  if (!prev) {
    return command;
  }
  const BlockType type = prev->type();
  const bool isLeafNonText = type == BlockType::Table || type == BlockType::HtmlBlock;
  const bool isRootContainer = (type == BlockType::List || type == BlockType::BlockQuote) && context.node->parent() &&
                               context.node->parent()->type() == BlockType::Document;
  if (!isLeafNonText && !isRootContainer) {
    return command;
  }
  // The empty paragraph is zero-width in the source, so its own range under-states the bytes
  // that must go — the deletion spans the separator run around it.
  //  - Trailing empty paragraph (last top-level block): remove [prevEnd, docEnd).
  //  - Mid-document empty paragraph: remove [prevEnd, nextStart) and re-insert "\n\n" so the
  //    preceding leaf block (table / HTML) and the following block stay distinct. A bare
  //    concatenation would let the table's last row run into the next block's first line,
  //    which cmark's table-termination may mis-parse; the re-inserted blank line guarantees a
  //    clean block boundary (worst case it leaves one extra blank line — cosmetic, not corrupt).
  //    The closing pipes sit before prevEnd, so they are never touched.
  const PieceTable& markdown = session_->markdownText();
  qsizetype prevEnd = prev->sourceRange().byteEnd;
  if (isRootContainer) {
    while (prevEnd > prev->sourceRange().byteStart &&
           (markdown.at(prevEnd - 1) == QLatin1Char('\n') || markdown.at(prevEnd - 1) == QLatin1Char('\r'))) {
      --prevEnd;
    }
  }
  MarkdownNode* const next = context.node->nextSibling();
  if (next == nullptr) {
    const qsizetype docEnd = session_->markdownText().size();
    if (prevEnd < 0 || docEnd < prevEnd) {
      return command;
    }
    command.sourceStart = prevEnd;
    command.removedLength = docEnd - prevEnd;
    command.insertedText.clear();
  } else {
    const qsizetype nextStart = lineStartForOffset(markdown, next->sourceRange().byteStart);
    if (prevEnd < 0 || nextStart < prevEnd) {
      return command;
    }
    command.sourceStart = prevEnd;
    command.removedLength = nextStart - prevEnd;
    command.insertedText = QStringLiteral("\n\n");
  }
  command.kind = EditTransaction::Kind::DeleteText;
  command.label = QStringLiteral("Delete Empty Paragraph");
  command.structureEdit = true;

  // Caret retreats to the preceding block's editable content end. For a table, resolve the
  // last cell explicitly (its content does not reach the block's source end). For HTML / front
  // matter, fall back to the block's source end so the established literal-offset resolution
  // path computes the correct caret position inside the block.
  if (type == BlockType::Table) {
    if (MarkdownNode* cell = resolver_->lastEditableDescendant(*prev)) {
      BlockEditContext cellContext;
      if (resolver_->fill(*cell, cellContext)) {
        command.preferredCursor = cursorFor(cell->id(), cellContext.contentText.size());
      }
    }
    if (!command.preferredCursor.isValid()) {
      command.fallbackSourceOffset = prevEnd;
    }
  } else {
    command.fallbackSourceOffset = prevEnd;
  }

  command.nodeHints.push_back(LocalEditNodeHint{prev->id(), prev->sourceRange().byteStart, type});
  command.valid = true;
  command.handled = true;
  return command;
}

TextBlockCommandBuilder::Command
TextBlockCommandBuilder::buildRemovePrecedingThematicBreak(const BlockEditContext& context) const {
  // Backspace at the START of a paragraph immediately following a thematic break eats the divider:
  // the "---"/"***"/"___" line plus the blank line(s) after it are removed, so the paragraph moves
  // up next to whatever sat before the rule. This is the inverse of typing "---" + Enter to create
  // a divider. The generic paragraph-merge path cannot do this — a
  // thematic break carries no editable content, so buildMergeWithPreviousParagraph only sees the
  // rule as the previous sibling and silently no-ops.
  Command command;
  if (!session_ || !resolver_ || !context.node) {
    return command;
  }

  // The rule sits in DOCUMENT ORDER before the caret's block — not necessarily as an immediate
  // tree sibling. When the caret is on an editable leaf nested inside a container (block quote,
  // list, …) the previous tree sibling lives INSIDE the container, so a naive previousSibling()
  // misses a rule that is a sibling of the container itself. previousSiblingAcrossContainers climbs
  // out of the container and is correct at every nesting depth.
  MarkdownNode* hr = previousSiblingAcrossContainers(*context.node);
  if (!hr || hr->type() != BlockType::ThematicBreak) {
    return command;
  }

  const qsizetype hrStart = hr->sourceRange().byteStart;
  const qsizetype paraStart = context.contentRange.byteStart;
  if (hrStart < 0 || paraStart < hrStart) {
    return command;
  }

  // Remove from the rule's start through the current paragraph's content start: this deletes the
  // rule line and the blank line(s) that separated it from the paragraph, while preserving the
  // separator that kept the pre-rule block apart (so the two surviving blocks stay distinct).
  command.sourceStart = hrStart;
  command.removedLength = paraStart - hrStart;
  command.insertedText.clear();
  command.kind = EditTransaction::Kind::DeleteText;
  command.label = QStringLiteral("Remove Thematic Break");
  command.structureEdit = true;

  // The editable block that sat before the rule (if any). When the current paragraph is empty,
  // removing the rule lets it collapse (cmark drops a trailing/leading empty paragraph), so the
  // caret must retreat to that preceding block's content end — there is no paragraph left to land in.
  MarkdownNode* before = previousSiblingAcrossContainers(*hr);
  MarkdownNode* beforeEditable = before ? resolver_->lastEditableDescendant(*before) : nullptr;

  if (context.contentText.trimmed().isEmpty()) {
    if (!beforeEditable) {
      // The rule was the leading block and the paragraph is empty: removing both would leave an
      // empty document with nowhere to anchor the caret. Bail to a safe no-op (the rule survives,
      // caret stays valid) rather than corrupting or dropping the selection.
      return Command{};
    }
    BlockEditContext beforeCtx;
    if (resolver_->fill(*beforeEditable, beforeCtx)) {
      command.preferredCursor = cursorFor(beforeEditable->id(), beforeCtx.contentText.size());
      command.fallbackSourceOffset = beforeCtx.contentRange.byteEnd;
    } else {
      command.fallbackSourceOffset = hrStart;
    }
  } else {
    // The paragraph survives the edit and now begins where the rule was. Keep the caret at its start.
    command.preferredCursor = cursorFor(context.node->id(), 0);
    command.fallbackSourceOffset = hrStart;
  }

  command.nodeHints.push_back(LocalEditNodeHint{context.node->id(), hrStart, context.node->type()});
  command.valid = true;
  command.handled = true;
  return command;
}

TextBlockCommandBuilder::Command
TextBlockCommandBuilder::buildRemoveFollowingThematicBreak(const BlockEditContext& context) const {
  // Delete at the END of a paragraph immediately preceding a thematic break eats the divider — the
  // symmetric inverse of buildRemovePrecedingThematicBreak. The rule line and the blank line(s)
  // before it are removed, the following block moves up, and the caret stays at the current
  // paragraph's content end. The generic next-paragraph merge cannot cross a thematic break.
  Command command;
  if (!session_ || !resolver_ || !context.node) {
    return command;
  }

  // See buildRemovePrecedingThematicBreak: the rule is the next block in DOCUMENT ORDER, which for
  // an editable leaf nested in a container is a sibling of the container — unreachable via the
  // leaf's own nextSibling(). nextSiblingAcrossContainers climbs out and finds it at any depth.
  MarkdownNode* hr = nextSiblingAcrossContainers(*context.node);
  if (!hr || hr->type() != BlockType::ThematicBreak) {
    return command;
  }

  const qsizetype contentEnd = context.contentRange.byteEnd;
  const qsizetype hrStart = hr->sourceRange().byteStart;
  if (contentEnd < 0 || hrStart < contentEnd) {
    return command;
  }

  const PieceTable& markdown = session_->markdownText();
  // End of the rule's own line (exclusive of its trailing newline). Removing [contentEnd, lineEnd)
  // deletes the blank line(s) that separated the paragraph from the rule PLUS the rule itself,
  // while leaving the blank line(s) after the rule intact — so the post-rule block stays a
  // separate paragraph and the two surviving blocks do not collapse into one.
  const qsizetype ruleLineEnd = lineEndForOffset(markdown, hrStart);
  if (ruleLineEnd < contentEnd) {
    return command;
  }
  command.sourceStart = contentEnd;
  command.removedLength = ruleLineEnd - contentEnd;
  command.insertedText.clear();
  command.kind = EditTransaction::Kind::DeleteText;
  command.label = QStringLiteral("Remove Thematic Break");
  command.structureEdit = true;

  command.preferredCursor = cursorFor(context.node->id(), context.contentText.size());
  command.fallbackSourceOffset = contentEnd;
  command.nodeHints.push_back(
      LocalEditNodeHint{context.node->id(), context.blockRange.byteStart, context.node->type()});
  command.valid = true;
  command.handled = true;
  return command;
}

TextBlockCommandBuilder::Command TextBlockCommandBuilder::buildSplitListItem(const BlockEditContext& context) const {
  Command command;
  if (!session_ || !resolver_ || !context.node) {
    return command;
  }

  const PieceTable& markdown = session_->markdownText();
  const auto source = listItemSource(markdown, *context.node);
  if (!source.isValid()) {
    return command;
  }
  const auto& info = source.marker;

  const qsizetype contentOffset = context.plainInlineEditable
                                      ? context.cursorTextOffset
                                      : context.cursorSourceOffset - context.contentRange.byteStart;
  const qsizetype boundedContentOffset = qBound<qsizetype>(0, contentOffset, context.contentText.size());
  const InlineSplitPlan splitPlan =
      context.editableNode
          ? inlineSplitPlanAt(*context.editableNode, QStringView(context.contentText), context.contentRange.byteStart,
                              context.contentRange.byteStart + boundedContentOffset)
          : InlineSplitPlan{};

  QString nextLineContent = context.contentText;
  const qsizetype splitContentOffset = normalizeSplitOffset(nextLineContent, boundedContentOffset);
  const qsizetype splitOffset = context.contentRange.byteStart + splitContentOffset;
  // When alignIndent is on, the new item's marker lines up under the parent item's *content*
  // column (so `- x`/`- [ ] x` continuations sit beneath the text, not the bullet). Off, alignExtra
  // is 0 and the leading-space count is byte-identical to the historical flat behaviour. Ordered
  // lists are excluded: nesting a numbered item would collide with auto-renumber (which only
  // renumbers same-column siblings) and a nested ordered list restarts numbering anyway, so
  // "aligning" it is ill-defined — keep ordered items flat.
  const qsizetype alignExtra =
      alignIndentEnabled() && !info.ordered
          ? (info.task ? (info.taskContentStart - info.markerStart) : (info.markerEnd - info.markerStart))
          : 0;
  const QString nextMarker =
      info.ordered
          ? QStringLiteral("%1%2 ").arg(orderedListSequential() ? info.orderedNumber + 1 : 1).arg(info.orderedDelimiter)
          : info.marker;
  const QString taskPrefix = info.task ? QStringLiteral("[ ] ") : QString();
  QString insertion = QLatin1Char('\n') + listContinuationPrefix(markdown, source) + leadingSpaces(alignExtra) +
                      nextMarker + taskPrefix;
  insertion = splitPlan.wrap(std::move(insertion));
  nextLineContent.insert(splitContentOffset, insertion);
  command.sourceStart = context.contentRange.byteStart;
  command.removedLength = context.contentRange.byteEnd - context.contentRange.byteStart;
  if (info.ordered) {
    const MarkdownNode* following = nextListItemInRun(markdown, *context.node);
    const qsizetype runEnd = qMax(context.contentRange.byteEnd, listSiblingRunEnd(markdown, following));
    const QString tail = renumberListItems(markdown, {context.contentRange.byteEnd, runEnd}, following,
                                           info.orderedNumber + 2, orderedListSequential());
    command.removedLength = runEnd - context.contentRange.byteStart;
    command.insertedText = nextLineContent + tail;
  } else {
    command.insertedText = nextLineContent;
  }
  command.kind = EditTransaction::Kind::SplitParagraph;
  command.label = QStringLiteral("Split List Item");
  command.fallbackSourceOffset = splitOffset + insertion.size();
  command.valid = true;
  command.handled = true;
  return command;
}

TextBlockCommandBuilder::Command TextBlockCommandBuilder::buildExitListItem(const BlockEditContext& context) const {
  Command command;
  if (!session_ || !resolver_ || !context.node) {
    return command;
  }
  // An empty item's Enter outdents one level (or exits the list at the top level). The outdent is
  // the same operation as Shift+Tab, so delegate to buildOutdentListItem when there is an outer
  // item — this shares the marker-column-aligned outdent + ordered renumber, instead of the old
  // fixed-indentUnit removal that mis-nested ordered children (the same root bug as Tab indent at
  // a different entry point).
  MarkdownNode* parentList = context.node->parent();
  MarkdownNode* outer = (parentList && parentList->type() == BlockType::List) ? parentList->parent() : nullptr;
  if (outer && outer->type() == BlockType::ListItem) {
    return buildOutdentListItem(context);
  }

  // Top-level list (no outer item): delete the whole marker line and leave a newline so a trailing
  // paragraph remains as a caret landing spot after the list.
  qsizetype lineStart = -1;
  qsizetype contentStart = -1;
  qsizetype lineEnd = -1;
  ListLineInfo info;
  if (!resolver_->listItemLineBounds(context, lineStart, contentStart, lineEnd, &info)) {
    return command;
  }
  const PieceTable& markdown = session_->markdownText();
  command.sourceStart = lineStart;
  command.removedLength = lineEnd - lineStart;
  // Empty paragraphs occupy every second blank line after content, or the
  // first, third, ... line at the start of the document. A loose list can
  // already have separator lines before this marker.
  qsizetype before = lineStart;
  int lineBreaks = 0;
  while (before > 0 && markdown.at(before - 1).isSpace()) {
    if (markdown.at(--before) == QLatin1Char('\n'))
      ++lineBreaks;
  }
  const int toEmptyParagraph = lineBreaks % 2;
  // Keep a separator on the other side when the next item or block follows
  // immediately. Both sides of this paragraph must remain editable independently.
  const auto nextLine = markdown.lineForOffset(lineEnd) + 1;
  const auto nextStart = markdown.lineStartOffset(nextLine);
  const bool nextLineHasContent =
      nextStart >= 0 && !markdown.mid(nextStart, markdown.lineEndOffset(nextLine) - nextStart).trimmed().isEmpty();
  if (lineBreaks == 0 || toEmptyParagraph != 0 || nextLineHasContent)
    command.insertedText = QLatin1Char('\n');
  command.fallbackSourceOffset = lineStart + toEmptyParagraph;
  command.preferLaterEmptyAtOffset = true;
  if (info.ordered) {
    // Exiting a MIDDLE empty ordered item splits the list in two (the inserted blank line
    // separates the blocks). The following same-column run becomes a NEW list and must restart
    // its numbering at 1 — leaving the literal numbers rendered a second list that started at 4
    // right after a 2-item first list. Nested children (deeper marker column) keep their own
    // numbering; a run already separated by a blank line is left as authored.
    const MarkdownNode* following = nextListItemInRun(markdown, *context.node);
    const qsizetype runEnd = listSiblingRunEnd(markdown, following);
    if (runEnd > lineEnd) {
      const QString tail = renumberListItems(markdown, {lineEnd, runEnd}, following, 1, orderedListSequential());
      command.removedLength = runEnd - lineStart;
      command.insertedText += tail;
    }
  }
  command.kind = EditTransaction::Kind::DeleteText;
  command.label = QStringLiteral("Exit List Item");
  command.structureEdit = true;
  command.valid = true;
  command.handled = true;
  return command;
}

TextBlockCommandBuilder::Command
TextBlockCommandBuilder::buildInsertListItemAbove(const BlockEditContext& context) const {
  Command command;
  if (!session_ || !resolver_ || !context.node) {
    return command;
  }

  const auto source = listItemSource(session_->markdownText(), *context.node);
  if (!source.isValid()) {
    return command;
  }
  const auto& info = source.marker;
  const QString taskPrefix = info.task ? QStringLiteral("[ ] ") : QString();
  const QString insertion =
      info.marker + taskPrefix + QLatin1Char('\n') + listContinuationPrefix(session_->markdownText(), source);

  command.sourceStart = source.item.start;
  command.removedLength = 0;
  command.insertedText = insertion;
  command.kind = EditTransaction::Kind::SplitParagraph;
  command.label = QStringLiteral("Insert List Item Above");
  // The caret follows the original content into the NEXT item (the current item, holding its
  // content, shifts down and renumbers) — not the newly inserted empty item above. At content start
  // the user's intent is "follow the content". Resolve by source offset into the renumbered
  // following line: the current item's node identity is not guaranteed to survive the re-parse
  // (this command sets no nodeHints), so a node-id preferredCursor is unreliable, but an offset
  // one line down — past the inserted marker line, the renumbered marker, and the task prefix — is
  // exact and locates the content start directly.
  const qsizetype followingMarkerWidth =
      info.ordered ? (QString::number(orderedListSequential() ? info.orderedNumber + 1 : 1).size() + 2)
                   : info.marker.size();
  command.fallbackSourceOffset = source.item.start + insertion.size() + followingMarkerWidth + taskPrefix.size();
  if (info.ordered) {
    const PieceTable& markdown = session_->markdownText();
    const qsizetype runEnd = listSiblingRunEnd(markdown, context.node);
    command.removedLength = runEnd - source.item.start;
    command.insertedText = insertion + renumberListItems(markdown, {source.item.start, runEnd}, context.node,
                                                         info.orderedNumber + 1, orderedListSequential());
  }
  command.structureEdit = true;
  command.valid = true;
  command.handled = true;
  return command;
}

TextBlockCommandBuilder::Command
TextBlockCommandBuilder::buildMergeWithPreviousListItem(const BlockEditContext& context) const {
  const auto* previous = context.node ? context.node->previousSibling() : nullptr;
  return previous ? buildMergeListItems(*previous, *context.node, true) : Command{};
}

TextBlockCommandBuilder::Command
TextBlockCommandBuilder::buildMergeWithNextListItem(const BlockEditContext& context) const {
  const auto* next = context.node ? context.node->nextSibling() : nullptr;
  return next ? buildMergeListItems(*context.node, *next, false) : Command{};
}

TextBlockCommandBuilder::Command
TextBlockCommandBuilder::buildMergeListItems(const MarkdownNode& left, const MarkdownNode& right, bool backward) const {
  Command command;
  if (!session_ || !resolver_ || left.parent() != right.parent() || left.nextSibling() != &right)
    return command;
  const PieceTable& markdown = session_->markdownText();
  const auto before = listItemSource(markdown, left);
  const auto after = listItemSource(markdown, right);
  if (!before.isValid() || !after.isValid() || before.item.end > after.item.start)
    return command;

  // One source operation for both directions: join complete primary paragraphs,
  // then keep both sequences of child blocks in order. No child-type dispatch or
  // first-line bounds: paragraphs, headings, fences, tables and sublists share
  // exactly the same ownership rules.
  QString body = rebaseListItemSource(markdown, after.content, after, before);
  const QString leftText = markdown.mid(before.content.start, before.content.length());
  QString separator = !leftText.trimmed().isEmpty() && !body.trimmed().isEmpty() ? QStringLiteral(" ") : QString();
  qsizetype sourceStart = before.content.end;
  // CommonMark gives an empty marker one column of padding regardless of its
  // trailing whitespace. Preserve that column when it acquires a paragraph,
  // otherwise its existing child blocks could become siblings of the item.
  if (!body.isEmpty() && !before.marker.task && before.content.start == before.firstLine.end) {
    sourceStart = before.markerToken.end;
    separator = QLatin1Char(' ');
  }

  QString inserted = separator + body;
  const qsizetype seam = sourceStart + separator.size();
  const QString prefix = listContentPrefix(markdown, before);
  const auto appendChildren = [&](const ListItemSource& source, bool moved) {
    if (!source.children.isValid())
      return;
    QString tail = moved ? rebaseListItemSource(markdown, {source.content.end, source.item.end}, source, before)
                         : markdown.mid(source.content.end, source.item.end - source.content.end);
    // A child authored beside an empty marker has no separating newline in
    // its source. Once moved behind text/other children it must become a block
    // continuation. Two newlines preserve even a non-1 ordered child list or
    // an indented code block, which cannot interrupt an existing paragraph.
    if (!source.paragraph && (moved || !body.isEmpty())) {
      if (source.content.end < source.firstLine.end)
        tail.prepend(QStringLiteral("\n\n") + prefix);
      else
        tail.prepend(QLatin1Char('\n'));
    }
    inserted += tail;
  };
  appendChildren(before, false);
  const qsizetype leftTailEnd = sourceStart + inserted.size();
  appendChildren(after, true);

  command.sourceStart = sourceStart;
  command.removedLength = after.item.end - command.sourceStart;
  command.insertedText = std::move(inserted);
  command.fallbackSourceOffset = seam;
  // Removing a genuinely empty sibling returns to the preceding item's last
  // editable descendant. Resolve that position structurally, not by trimming
  // source newlines (a fence's closing marker is not an editable text position).
  if (backward && after.content.length() == 0 && !after.children.isValid()) {
    if (auto* tail = resolver_->lastEditableDescendant(const_cast<MarkdownNode&>(left))) {
      BlockEditContext tailContext;
      if (resolver_->fill(*tail, tailContext))
        command.fallbackSourceOffset = qMin(tailContext.contentRange.byteEnd, leftTailEnd);
    }
  }
  command.kind = EditTransaction::Kind::DeleteText;
  command.label = QStringLiteral("Merge List Items");
  command.structureEdit = true;
  command.valid = command.handled = true;
  return command;
}

TextBlockCommandBuilder::Command TextBlockCommandBuilder::buildOutdentListItem(const BlockEditContext& context) const {
  Command command;
  if (!session_ || !resolver_ || !context.node) {
    return command;
  }

  qsizetype lineStart = -1;
  qsizetype contentStart = -1;
  qsizetype lineEnd = -1;
  ListLineInfo info;
  if (!resolver_->listItemLineBounds(context, lineStart, contentStart, lineEnd, &info)) {
    return command;
  }
  const PieceTable& markdown = session_->markdownText();
  const QString line = markdown.mid(lineStart, lineEnd - lineStart);

  // Outdent aligns this item to the enclosing list's parent-item marker column — the inverse of
  // indent. No outer ListItem means a top-level list: drop the marker to exit into a paragraph.
  MarkdownNode* parentList = context.node->parent();
  MarkdownNode* outer = (parentList && parentList->type() == BlockType::List) ? parentList->parent() : nullptr;
  if (!outer || outer->type() != BlockType::ListItem) {
    command.sourceStart = lineStart;
    const qsizetype textStart = info.task ? lineStart + info.taskContentStart : contentStart;
    command.removedLength = textStart - lineStart;
    command.insertedText.clear();
    // Without a blank separator the former item is a CommonMark lazy
    // continuation of its preceding sibling, so Enter would still add a marker.
    if (context.node->previousSibling() && lineStart > 0) {
      const qsizetype previousStart = lineStartForOffset(markdown, lineStart - 1);
      if (!markdown.mid(previousStart, lineStart - 1 - previousStart).trimmed().isEmpty()) {
        command.insertedText = QLatin1Char('\n');
      }
    }
    const qsizetype newContentStart = lineStart + command.insertedText.size();
    // An ordered marker greater than 1 cannot interrupt a paragraph. Keep the
    // following siblings in their own list rather than absorbing them as text.
    if (info.ordered && context.node->nextSibling()) {
      const qsizetype nextStart = session_->document().lineOffsets().offsetForLineColumn(
          context.node->nextSibling()->sourceRange().lineStart, 1);
      if (nextStart > lineEnd && nextStart <= markdown.size()) {
        const qsizetype previousStart = lineStartForOffset(markdown, nextStart - 1);
        if (!markdown.mid(previousStart, nextStart - 1 - previousStart).trimmed().isEmpty()) {
          command.removedLength = nextStart - lineStart;
          command.insertedText += markdown.mid(textStart, nextStart - textStart) + QLatin1Char('\n');
        }
      }
    }
    command.kind = EditTransaction::Kind::DeleteText;
    command.label = QStringLiteral("Exit List Item");
    // Keep the source position within the text, including folded inline markup.
    command.fallbackSourceOffset = newContentStart + qMax<qsizetype>(0, context.cursorSourceOffset - textStart);
    command.structureEdit = true;
    command.valid = true;
    command.handled = true;
    return command;
  }

  BlockEditContext outerContext;
  qsizetype outerLineStart = -1;
  qsizetype outerContentStart = -1;
  qsizetype outerLineEnd = -1;
  ListLineInfo outerInfo;
  if (!resolver_->fill(*outer, outerContext) ||
      !resolver_->listItemLineBounds(outerContext, outerLineStart, outerContentStart, outerLineEnd, &outerInfo)) {
    return command;
  }

  if (lineStart == outerLineStart) {
    // The parent has no text before this sublist ("3. 4. body"). Removing the inner
    // marker makes its content the parent's content; replacing the physical line's
    // prefix would delete the parent's marker too. Continuations and descendants
    // move left by the removed marker width so their structure survives the edit.
    const qsizetype markerStart = lineStart + info.markerStart;
    const qsizetype itemEnd = listItemSource(markdown, *context.node).item.end;
    qsizetype caret = qBound<qsizetype>(0, context.cursorSourceOffset - markerStart, itemEnd - markerStart);
    command.sourceStart = markerStart;
    command.removedLength = itemEnd - markerStart;
    command.insertedText =
        reindentListItem(markdown.mid(markerStart, itemEnd - markerStart), info.contentStart - info.markerStart, {},
                         info.markerStart - info.contentStart, caret);
    command.fallbackSourceOffset = markerStart + caret;
    command.kind = EditTransaction::Kind::DeleteText;
    command.label = QStringLiteral("Remove Nested List Marker");
    command.structureEdit = true;
    command.valid = true;
    command.handled = true;
    return command;
  }

  const qsizetype targetColumn = outerInfo.markerStart;
  if (info.markerStart <= targetColumn) {
    return command; // not deeper than the outer item — nothing to outdent
  }

  // Replace the marker region to the outer column. An ordered item rejoining the outer list takes
  // the number right after the outer item's, and the outer run is renumbered from there (the
  // inverse of indent's tail renumber).
  const qsizetype prefixEnd = info.task ? info.taskContentStart : info.contentStart;
  const QString taskPart =
      info.task ? line.mid(info.taskMarkerStart, info.taskContentStart - info.taskMarkerStart) : QString();
  const int outerNextNumber = outerInfo.ordered ? outerInfo.orderedNumber + 1 : 1;
  const QString newMarker =
      info.ordered ? (QString::number(outerNextNumber) + info.orderedDelimiter + QLatin1Char(' ')) : info.marker;
  const QString newPrefix = leadingSpaces(targetColumn) + newMarker + taskPart;

  command.sourceStart = lineStart;
  command.kind = EditTransaction::Kind::DeleteText;
  command.label = QStringLiteral("Outdent List Item");

  const qsizetype itemEnd = listItemSource(markdown, *context.node).item.end;
  qsizetype caret = qBound<qsizetype>(0, context.cursorSourceOffset - lineStart, itemEnd - lineStart);
  command.insertedText = reindentListItem(markdown.mid(lineStart, itemEnd - lineStart), prefixEnd, newPrefix,
                                          targetColumn + newMarker.size() - info.contentStart, caret);
  command.removedLength = itemEnd - lineStart;

  if (info.ordered) {
    const MarkdownNode* following = nextListItemInRun(markdown, *outer);
    const qsizetype runEnd = qMax(itemEnd, listSiblingRunEnd(markdown, following));
    command.removedLength = runEnd - lineStart;
    // The outvented item itself takes outerNextNumber (its new marker), so the outer-list tail that
    // follows must renumber from outerNextNumber + 1, not outerNextNumber (which would duplicate it).
    command.insertedText +=
        renumberListItems(markdown, {itemEnd, runEnd}, following, outerNextNumber + 1, orderedListSequential());
  }

  command.fallbackSourceOffset = lineStart + caret;
  command.structureEdit = true;
  command.valid = true;
  command.handled = true;
  return command;
}

TextBlockCommandBuilder::Command TextBlockCommandBuilder::buildIndentListItem(const BlockEditContext& context) const {
  Command command;
  if (!session_ || !resolver_ || !context.node || context.node->type() != BlockType::ListItem) {
    return command;
  }

  const MarkdownNode* previous = previousItemSibling(context.node);
  if (!previous || previous->type() != BlockType::ListItem) {
    return command; // first item has nothing to nest under
  }

  qsizetype lineStart = -1;
  qsizetype contentStart = -1;
  qsizetype lineEnd = -1;
  ListLineInfo info;
  if (!resolver_->listItemLineBounds(context, lineStart, contentStart, lineEnd, &info)) {
    return command;
  }
  const PieceTable& markdown = session_->markdownText();
  const QString line = markdown.mid(lineStart, lineEnd - lineStart);

  // The previous sibling becomes this item's parent. Its content column is the minimum a child
  // list marker must reach to nest (CommonMark: child marker column >= parent content column).
  MarkdownNode* prevNode = const_cast<MarkdownNode*>(previous);
  BlockEditContext prevContext;
  qsizetype prevLineStart = -1;
  qsizetype prevContentStart = -1;
  qsizetype prevLineEnd = -1;
  ListLineInfo prevInfo;
  if (!resolver_->fill(*prevNode, prevContext) ||
      !resolver_->listItemLineBounds(prevContext, prevLineStart, prevContentStart, prevLineEnd, &prevInfo)) {
    return command;
  }

  // delta honours the user's indentSize preference but never undershoots the gap to the parent's
  // content column — otherwise an ordered item (marker width 3) indented by the default 2 spaces
  // lands short of the content column and cmark does NOT nest it (the root cause: "3." stayed a
  // top-level sibling instead of becoming a "1." child, and the caret drifted off the geometry).
  const qsizetype gap = prevInfo.contentStart - info.markerStart;
  if (gap <= 0) {
    return command; // already nested under (or deeper than) the previous item
  }
  const qsizetype delta = qMax<qsizetype>(indentUnit(), gap);
  const qsizetype targetColumn = info.markerStart + delta;

  // Replace the whole marker region (leading spaces + marker + task prefix) so the content is
  // untouched. An ordered item's digit is rewritten to '1' so the new child list restarts
  // numbering (cmark listStart <- 1, rendered as 1.) — the inverse of outdent's run renumber.
  const qsizetype prefixEnd = info.task ? info.taskContentStart : info.contentStart;
  const QString newMarker = info.ordered ? QStringLiteral("1") + info.orderedDelimiter + QLatin1Char(' ') : info.marker;
  const QString taskPart =
      info.task ? line.mid(info.taskMarkerStart, info.taskContentStart - info.taskMarkerStart) : QString();
  const QString newPrefix = leadingSpaces(targetColumn) + newMarker + taskPart;

  command.sourceStart = lineStart;
  command.kind = EditTransaction::Kind::InsertText;
  command.label = QStringLiteral("Indent List Item");

  const qsizetype itemEnd = listItemSource(markdown, *context.node).item.end;
  qsizetype caret = qBound<qsizetype>(0, context.cursorSourceOffset - lineStart, itemEnd - lineStart);
  command.insertedText = reindentListItem(markdown.mid(lineStart, itemEnd - lineStart), prefixEnd, newPrefix,
                                          targetColumn + newMarker.size() - info.contentStart, caret);
  command.removedLength = itemEnd - lineStart;

  if (info.ordered) {
    // The vacated number in the parent list is filled by renumbering the same-column ordered
    // siblings that follow (same pattern as buildInsertListItemAbove / Enter split). The current
    // item's rewritten line plus the renumbered tail form one contiguous replace.
    const MarkdownNode* following = nextListItemInRun(markdown, *context.node);
    const qsizetype runEnd = qMax(itemEnd, listSiblingRunEnd(markdown, following));
    command.removedLength = runEnd - lineStart;
    command.insertedText +=
        renumberListItems(markdown, {itemEnd, runEnd}, following, info.orderedNumber, orderedListSequential());
  }

  command.fallbackSourceOffset = lineStart + caret;
  command.structureEdit = true;
  command.valid = true;
  command.handled = true;
  return command;
}

TextBlockCommandBuilder::Command
TextBlockCommandBuilder::buildConvertHeadingToParagraph(const BlockEditContext& context) const {
  Command command;
  if (!session_ || !context.node || context.blockRange.byteStart < 0) {
    return command;
  }

  const qsizetype prefixLength = context.contentRange.byteStart - context.blockRange.byteStart;
  command.sourceStart = context.blockRange.byteStart;
  command.removedLength = prefixLength;
  command.insertedText.clear();
  command.kind = EditTransaction::Kind::DeleteText;
  command.label = QStringLiteral("Convert Heading to Paragraph");
  command.preferredCursor = cursorFor(context.node->id(), 0);
  command.fallbackSourceOffset = context.blockRange.byteStart;
  command.nodeHints.push_back(
      LocalEditNodeHint{context.node->id(), context.blockRange.byteStart, context.node->type()});
  command.valid = true;
  command.handled = true;
  return command;
}

TextBlockCommandBuilder::Command
TextBlockCommandBuilder::buildRemoveEmptyHeading(const BlockEditContext& context) const {
  Command command;
  if (!session_ || !resolver_ || !context.node || context.blockRange.byteStart < 0) {
    return command;
  }

  BlockEditContext next;
  if (!resolver_->nextEditableTextBlock(*context.node, next)) {
    command.valid = true;
    command.handled = false;
    return command;
  }

  const qsizetype separatorStart = context.blockRange.byteStart;
  const qsizetype separatorEnd =
      next.contentRange.byteStart >= 0 ? next.contentRange.byteStart : next.blockRange.byteStart;
  const qsizetype separatorLength = qMax<qsizetype>(0, separatorEnd - separatorStart);

  command.sourceStart = separatorStart;
  command.removedLength = separatorLength;
  command.insertedText.clear();
  command.kind = EditTransaction::Kind::DeleteText;
  command.label = QStringLiteral("Delete Empty Heading");
  command.fallbackSourceOffset = separatorStart;
  command.valid = true;
  command.handled = true;
  return command;
}

QString TextBlockCommandBuilder::paragraphSeparatorFor(const BlockEditContext& context) const {
  if (!session_ || !context.node || !hasBlockQuoteAncestor(context.node)) {
    return QStringLiteral("\n\n");
  }

  const PieceTable& markdown = session_->markdownText();
  const qsizetype referenceOffset =
      context.contentRange.byteStart >= 0 ? context.contentRange.byteStart : context.blockRange.byteStart;
  const qsizetype lineStart = lineStartForOffset(markdown, referenceOffset);
  qsizetype lineEnd = lineStart;
  while (lineEnd < markdown.size() && markdown.at(lineEnd) != QLatin1Char('\n')) {
    ++lineEnd;
  }

  const QString prefix = blockQuotePrefixForLine(markdown.mid(lineStart, lineEnd - lineStart));
  if (prefix.isEmpty()) {
    return QStringLiteral("\n\n");
  }
  QString blankPrefix = prefix;
  if (blankPrefix.endsWith(QLatin1Char(' '))) {
    blankPrefix.chop(1);
  }
  return QStringLiteral("\n") + blankPrefix + QStringLiteral("\n") + prefix;
}

TextBlockCommandBuilder::Command
TextBlockCommandBuilder::buildOutdentBlockQuote(const BlockEditContext& context) const {
  Command command;
  if (!session_ || !context.node || context.contentRange.byteStart < 0) {
    return command;
  }

  const int depth = blockQuoteDepth(context.node);
  if (depth <= 0) {
    return command;
  }

  const MarkdownNode* quote = context.node->parent();
  if (!quote || quote->type() != BlockType::BlockQuote) {
    return command;
  }

  const PieceTable& markdown = session_->markdownText();

  // Source span whose depth-th ">" marker gets stripped on every line — the source-text
  // equivalent of a tree-level up-stream (pop the block out one level).
  //
  // Content paragraph: its own line span; stripping each line drops one nesting level, lazy
  // continuation lines without a marker stay as-is, and a sole-line quote simply disappears.
  //
  // Empty first-child paragraph: the virtual empty is anchored at a single blank quote line,
  // but the *gap* that materialised it (from the quote's first line through the empty's line)
  // is several blank ">" lines. Stripping only the empty's own marker would orphan the
  // preceding ">" and split the quote in two. Instead span the whole leading gap so every
  // blank ">" line becomes an outer-level blank line — the empty pops out cleanly and the
  // remaining quote (the next sibling onward) is untouched.
  qsizetype spanStart = -1;
  qsizetype spanEnd = -1;
  if (context.visibleText.isEmpty()) {
    spanStart = sourceOffsetForLineColumn(markdown, quote->sourceRange().lineStart, 1);
    const int emptyLineEnd = context.node->sourceRange().lineEnd;
    spanEnd = emptyLineEnd > 0 ? sourceOffsetForLineEnd(markdown, emptyLineEnd) : spanStart;
  } else {
    spanStart = lineStartForOffset(markdown, context.contentRange.byteStart);
    spanEnd = context.blockRange.lineEnd > 0 ? sourceOffsetForLineEnd(markdown, context.blockRange.lineEnd)
                                             : lineEndForOffset(markdown, context.contentRange.byteStart);
  }
  if (spanStart < 0 || spanEnd < spanStart) {
    return command;
  }

  QStringList lines = markdown.mid(spanStart, spanEnd - spanStart).split(QLatin1Char('\n'));
  if (lines.isEmpty()) {
    return command;
  }
  const BlockQuoteMarkerRange firstMarker = nthBlockQuoteMarkerRange(lines.first(), depth);
  if (!firstMarker.valid) {
    return command; // first span line must carry the depth-th marker, else bail to merge
  }
  for (QString& line : lines) {
    const BlockQuoteMarkerRange marker = nthBlockQuoteMarkerRange(line, depth);
    if (marker.valid) {
      line.remove(marker.start, marker.end - marker.start);
    }
  }

  command.sourceStart = spanStart;
  command.removedLength = spanEnd - spanStart;
  command.insertedText = lines.join(QLatin1Char('\n'));
  command.kind = EditTransaction::Kind::DeleteText;
  command.label = QStringLiteral("Outdent Quote");
  // Content: the caret stays at the content start, which shifts left by the stripped marker
  // length. Empty: the popped empty lands at the start of the (now outer-level) span.
  command.fallbackSourceOffset = context.visibleText.isEmpty()
                                     ? spanStart
                                     : context.contentRange.byteStart - (firstMarker.end - firstMarker.start);
  command.structureEdit = true;
  command.nodeHints.push_back(
      LocalEditNodeHint{context.node->id(), command.fallbackSourceOffset, context.node->type()});
  command.valid = true;
  command.handled = true;
  return command;
}

TextBlockCommandBuilder::Command
TextBlockCommandBuilder::buildOutdentBlockQuoteEmptyParagraph(const BlockEditContext& context) const {
  Command command;
  if (!session_ || !context.node || context.contentRange.byteStart < 0) {
    return command;
  }

  const int depth = blockQuoteDepth(context.node);
  if (depth <= 0) {
    return command;
  }

  const PieceTable& markdown = session_->markdownText();
  const qsizetype lineStart = lineStartForOffset(markdown, context.contentRange.byteStart);
  qsizetype lineEnd = lineStart;
  while (lineEnd < markdown.size() && markdown.at(lineEnd) != QLatin1Char('\n')) {
    ++lineEnd;
  }

  const QString line = markdown.mid(lineStart, lineEnd - lineStart);
  const BlockQuoteMarkerRange marker = nthBlockQuoteMarkerRange(line, depth);
  if (!marker.valid) {
    return command;
  }

  const QString outerPrefix = line.left(marker.start);
  command.sourceStart = lineStart + marker.start;
  command.removedLength = marker.end - marker.start;
  command.insertedText = QStringLiteral("\n") + outerPrefix;
  command.kind = EditTransaction::Kind::SplitParagraph;
  command.label = QStringLiteral("Outdent Quote Paragraph");
  command.fallbackSourceOffset = command.sourceStart + command.insertedText.size();
  command.structureEdit = true;
  command.valid = true;
  command.handled = true;
  return command;
}

CursorPosition TextBlockCommandBuilder::cursorFor(NodeId blockId, qsizetype offset) const {
  CursorPosition cursor;
  cursor.blockId = blockId;
  cursor.text.nodeId = blockId;
  cursor.text.textOffset = offset;
  return cursor;
}

} // namespace muffin
