#include "document/PendingBlockMarker.h"

#include "document/MarkdownNode.h"

#include <QRegularExpression>

namespace muffin {
namespace {

QStringView sourceForNode(QStringView markdown, const MarkdownNode& node) {
  const SourceRange range = node.sourceRange();
  if (range.byteStart < 0 || range.byteStart > markdown.size()) {
    return {};
  }
  const qsizetype end = qMin(range.byteEnd, markdown.size());
  return markdown.mid(range.byteStart, end - range.byteStart);
}

bool mayStartPendingMarker(QStringView source) {
  // Reject ordinary prose before running the full recognizer. Keep Unicode
  // whitespace/digits and container prefixes: trimmed math markers and markers
  // nested in quotes/lists must still reach the original checks.
  for (const QChar ch : source) {
    if (ch.isSpace())
      continue;
    switch (ch.unicode()) {
    case '#':
    case '-':
    case '+':
    case '*':
    case '_':
    case '`':
    case '~':
    case '$':
    case '\\':
    case '>':
      return true;
    default:
      return ch.isDigit();
    }
  }
  return false;
}

bool isListContainerMarkerAt(QStringView line, qsizetype index, qsizetype& markerEnd) {
  if (index >= line.size()) {
    return false;
  }
  const QChar marker = line.at(index);
  if ((marker == QLatin1Char('-') || marker == QLatin1Char('*') || marker == QLatin1Char('+')) &&
      index + 1 < line.size() && line.at(index + 1).isSpace()) {
    markerEnd = index + 2;
    return true;
  }

  qsizetype digitEnd = index;
  while (digitEnd < line.size() && line.at(digitEnd).isDigit()) {
    ++digitEnd;
  }
  if (digitEnd > index && digitEnd + 1 < line.size() &&
      (line.at(digitEnd) == QLatin1Char('.') || line.at(digitEnd) == QLatin1Char(')')) &&
      line.at(digitEnd + 1).isSpace()) {
    markerEnd = digitEnd + 2;
    return true;
  }
  return false;
}

qsizetype containerContentStart(QStringView line) {
  qsizetype index = 0;
  bool consumedContainer = false;
  while (true) {
    const qsizetype beforeIndent = index;
    int indent = 0;
    while (index < line.size() && indent < 3 && line.at(index) == QLatin1Char(' ')) {
      ++index;
      ++indent;
    }

    if (index < line.size() && line.at(index) == QLatin1Char('>')) {
      ++index;
      if (index < line.size() && line.at(index) == QLatin1Char(' ')) {
        ++index;
      }
      consumedContainer = true;
      continue;
    }

    qsizetype markerEnd = -1;
    if (isListContainerMarkerAt(line, index, markerEnd)) {
      index = markerEnd;
      consumedContainer = true;
      continue;
    }

    index = consumedContainer ? beforeIndent : 0;
    int contentIndent = 0;
    while (index < line.size() && contentIndent < 4 && line.at(index) == QLatin1Char(' ')) {
      ++index;
      ++contentIndent;
    }
    return contentIndent <= 3 ? index : -1;
  }
}

PendingBlockMarker detectFenceMarker(QStringView singleLine) {
  PendingBlockMarker marker;
  static const QRegularExpression backtickFence(QStringLiteral("^[ \\t]{0,3}(`{3,})[^`\\n]*$"));
  QRegularExpressionMatch fenceMatch = backtickFence.matchView(singleLine);
  if (!fenceMatch.hasMatch()) {
    static const QRegularExpression tildeFence(QStringLiteral("^[ \\t]{0,3}(~{3,})[^\\n]*$"));
    fenceMatch = tildeFence.matchView(singleLine);
  }
  if (!fenceMatch.hasMatch()) {
    return marker;
  }

  const QString fenceRun = fenceMatch.captured(1);
  marker.kind = PendingBlockMarkerKind::CodeFence;
  marker.targetType = BlockType::CodeFence;
  marker.opener = singleLine.trimmed().toString();
  marker.closer = QString(fenceRun.at(0)).repeated(fenceRun.size());
  marker.prefixLength = singleLine.size();
  marker.highlightPrefix = true;
  return marker;
}

qsizetype pendingMarkerStartInLine(QStringView line, bool includeThematicBreak = true) {
  qsizetype start = 0;
  auto marker = detectPendingBlockMarker(line);
  if (!marker.isValid()) {
    start = containerContentStart(line);
    if (start <= 0 || start >= line.size()) {
      return -1;
    }
    marker = detectPendingBlockMarker(line.mid(start));
  }
  if (marker.kind == PendingBlockMarkerKind::ThematicBreak) {
    if (!includeThematicBreak)
      return -1;
    while (line.at(start) == u' ')
      ++start;
  }
  return marker.isValid() ? start : -1;
}

QStringView pendingMarkerParagraphText(QStringView markdown, const MarkdownNode& node) {
  if (!shouldDemotePendingMarker(markdown, node)) {
    return {};
  }
  const SourceRange range = node.sourceRange();
  if (range.byteStart < 0 || range.byteStart > markdown.size()) {
    return {};
  }
  const qsizetype end = qMin(range.byteEnd, markdown.size());
  return markdown.mid(range.byteStart, end - range.byteStart);
}

} // namespace

bool PendingBlockMarker::isValid() const {
  return kind != PendingBlockMarkerKind::None;
}

bool PendingBlockMarker::commitsOnEnter() const {
  return targetType == BlockType::CodeFence || targetType == BlockType::MathBlock;
}

PendingBlockMarker detectPendingBlockMarker(QStringView singleLine) {
  PendingBlockMarker marker;
  if (singleLine.indexOf(QLatin1Char('\n')) >= 0) {
    return marker;
  }

  static const QRegularExpression thematicBreak(
      QStringLiteral("^[ ]{0,3}(?:(?:\\*[ \\t]*){3,}|(?:-[ \\t]*){3,}|(?:_[ \\t]*){3,})\\r?$"));
  if (thematicBreak.matchView(singleLine).hasMatch()) {
    marker.kind = PendingBlockMarkerKind::ThematicBreak;
    marker.targetType = BlockType::ThematicBreak;
    return marker;
  }

  static const QRegularExpression headingMarker(QStringLiteral("^[ \\t]{0,3}#{1,6}[ \\t]*$"));
  if (headingMarker.matchView(singleLine).hasMatch()) {
    marker.kind = PendingBlockMarkerKind::Heading;
    marker.targetType = BlockType::Heading;
    marker.opener = singleLine.toString();
    marker.prefixLength = singleLine.size();
    return marker;
  }

  static const QRegularExpression listMarker(QStringLiteral("^[ \\t]{0,3}([-+*]|\\d+[.)])$"));
  if (listMarker.matchView(singleLine).hasMatch()) {
    marker.kind = PendingBlockMarkerKind::List;
    marker.targetType = BlockType::List;
    marker.opener = singleLine.toString();
    marker.prefixLength = singleLine.size();
    return marker;
  }

  marker = detectFenceMarker(singleLine);
  if (marker.isValid()) {
    return marker;
  }

  if (singleLine.trimmed() == QStringLiteral("$$")) {
    marker.kind = PendingBlockMarkerKind::MathDollar;
    marker.targetType = BlockType::MathBlock;
    marker.opener = QStringLiteral("$$");
    marker.closer = QStringLiteral("$$");
    marker.prefixLength = singleLine.size();
    marker.highlightPrefix = true;
    return marker;
  }
  if (singleLine.trimmed() == QStringLiteral("\\[")) {
    marker.kind = PendingBlockMarkerKind::MathBracket;
    marker.targetType = BlockType::MathBlock;
    marker.opener = QStringLiteral("\\[");
    marker.closer = QStringLiteral("\\]");
    marker.prefixLength = singleLine.size();
    marker.highlightPrefix = true;
    return marker;
  }

  return marker;
}

PendingBlockMarker detectPendingBlockMarkerForNode(QStringView markdown, const MarkdownNode& node) {
  const QStringView source = sourceForNode(markdown, node);
  if (source.isEmpty()) {
    return {};
  }
  const qsizetype markerStart = pendingMarkerStartInLine(source);
  PendingBlockMarker marker =
      markerStart >= 0 ? detectPendingBlockMarker(source.mid(markerStart)) : PendingBlockMarker();
  if (!marker.isValid()) {
    return {};
  }

  switch (node.type()) {
  case BlockType::Paragraph:
    return marker;
  case BlockType::Heading:
    return marker.kind == PendingBlockMarkerKind::Heading ? marker : PendingBlockMarker();
  case BlockType::List:
    return marker.kind == PendingBlockMarkerKind::List ? marker : PendingBlockMarker();
  case BlockType::ThematicBreak:
    return marker.kind == PendingBlockMarkerKind::ThematicBreak ? marker : PendingBlockMarker();
  case BlockType::CodeFence:
    return marker.kind == PendingBlockMarkerKind::CodeFence ? marker : PendingBlockMarker();
  case BlockType::MathBlock:
    return marker.kind == PendingBlockMarkerKind::MathDollar || marker.kind == PendingBlockMarkerKind::MathBracket
               ? marker
               : PendingBlockMarker();
  default:
    return {};
  }
}

bool shouldDemotePendingMarker(QStringView markdown, const MarkdownNode& node) {
  return node.type() != BlockType::Paragraph && detectPendingBlockMarkerForNode(markdown, node).isValid();
}

void demotePendingMarkerToParagraph(QStringView markdown, MarkdownNode& node, bool includeThematicBreak) {
  if (node.type() == BlockType::ThematicBreak && !includeThematicBreak) {
    return;
  }
  QStringView text = pendingMarkerParagraphText(markdown, node);
  if (text.isEmpty()) {
    return;
  }
  SourceRange range = node.sourceRange();
  if (node.type() == BlockType::ThematicBreak && text.endsWith(u'\r')) {
    text.chop(1);
    --range.byteEnd;
    node.setSourceRange(range);
  }
  const qsizetype end = qMin(range.byteEnd, markdown.size());
  node.setType(BlockType::Paragraph);
  node.setLiteral(QString());
  node.setCodeLanguage(QString());
  node.setHeadingLevel(0);
  node.setListKind(ListKind::None);
  // A lone-marker List carries ListItem children; a Paragraph must not, so collapse them.
  node.clearChildren();
  QVector<InlineNode> inlines;
  InlineNode inlineNode = InlineNode::text(text.toString());
  inlineNode.setSourceRange(InlineRange{range.byteStart, end});
  inlines.append(inlineNode);
  node.inlines() = std::move(inlines);
}

void demotePendingListMarkers(MarkdownNode& node, QStringView markdown) {
  if (node.type() == BlockType::List) {
    const PendingBlockMarker marker = detectPendingBlockMarkerForNode(markdown, node);
    if (marker.isValid() && marker.kind == PendingBlockMarkerKind::List) {
      demotePendingMarkerToParagraph(markdown, node);
    }
  }
  for (const auto& child : node.children()) {
    if (child) {
      demotePendingListMarkers(*child, markdown);
    }
  }
}

void demoteEmptyBlockQuoteToParagraph(QStringView markdown, MarkdownNode& node) {
  const SourceRange range = node.sourceRange();
  const qsizetype end = qMin(range.byteEnd, markdown.size());
  if (range.byteStart < 0 || end <= range.byteStart) {
    return; // no usable source text to surface as a paragraph
  }
  const QStringView text = markdown.mid(range.byteStart, end - range.byteStart);
  node.setType(BlockType::Paragraph);
  node.setLiteral(QString());
  node.setCodeLanguage(QString());
  node.setHeadingLevel(0);
  node.setListKind(ListKind::None);
  node.clearChildren();
  QVector<InlineNode> inlines;
  InlineNode inlineNode = InlineNode::text(text.toString());
  inlineNode.setSourceRange(InlineRange{range.byteStart, end});
  inlines.append(inlineNode);
  node.inlines() = std::move(inlines);
}

void demoteEmptyBlockQuotes(MarkdownNode& node, QStringView markdown) {
  // Recurse bottom-up so a nested quote like `> >` demotes its empty inner quote to a paragraph
  // first; the outer quote then sees that paragraph as a child and is no longer empty, so it stays
  // a real blockquote (BlockQuote > Paragraph ">") rather than collapsing wholesale.
  for (const auto& child : node.children()) {
    if (child) {
      demoteEmptyBlockQuotes(*child, markdown);
    }
  }
  if (node.type() == BlockType::BlockQuote && node.children().empty()) {
    demoteEmptyBlockQuoteToParagraph(markdown, node);
  }
}

QVector<qsizetype> collectPendingMarkerOffsets(QStringView markdown, const MarkdownNode& root) {
  QVector<qsizetype> offsets;
  const auto visit = [&](const auto& self, const MarkdownNode& node) -> void {
    if (node.type() == BlockType::Paragraph) {
      const QStringView source = sourceForNode(markdown, node);
      const qsizetype markerStart = mayStartPendingMarker(source) ? pendingMarkerStartInLine(source) : -1;
      if (markerStart >= 0) {
        offsets.append(node.sourceRange().byteStart + markerStart);
      }
    }
    for (const auto& child : node.children()) {
      if (child) {
        self(self, *child);
      }
    }
  };
  visit(visit, root);
  return offsets;
}

qsizetype pendingBlockMarkerOffset(QStringView markdown, qsizetype offset, bool includeThematicBreak) {
  if (offset < 0 || offset > markdown.size()) {
    return -1;
  }
  qsizetype lineStart = offset;
  while (lineStart > 0 && markdown.at(lineStart - 1) != QLatin1Char('\n')) {
    --lineStart;
  }
  qsizetype lineEnd = offset;
  while (lineEnd < markdown.size() && markdown.at(lineEnd) != QLatin1Char('\n')) {
    ++lineEnd;
  }
  const QStringView line = markdown.mid(lineStart, lineEnd - lineStart);
  const qsizetype markerStart = mayStartPendingMarker(line) ? pendingMarkerStartInLine(line, includeThematicBreak) : -1;
  return markerStart >= 0 ? lineStart + markerStart : -1;
}

QVector<qsizetype> shiftPendingMarkerOffsets(const QVector<qsizetype>& preEditOffsets, qsizetype sourceStart,
                                             qsizetype removedLength, qsizetype insertedLength) {
  const qsizetype sourceEnd = sourceStart + removedLength;
  const qsizetype delta = insertedLength - removedLength;
  QVector<qsizetype> shifted;
  shifted.reserve(preEditOffsets.size());
  for (const qsizetype offset : preEditOffsets) {
    if (offset < sourceStart) {
      shifted.append(offset);
    } else if (offset >= sourceEnd) {
      shifted.append(offset + delta);
    }
    // Offsets in [sourceStart, sourceEnd) are inside the replaced region — discard.
  }
  return shifted;
}

} // namespace muffin
