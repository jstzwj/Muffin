#include "editor/ProseSpacing.h"

#include "document/BlockPredicates.h"
#include "document/DocumentSession.h"
#include "parser/CmarkGfmParser.h"

#include <QRegularExpression>
#include <QSettings>

#include <algorithm>
#include <utility>

namespace muffin::prose_spacing {
namespace {

struct Rules {
  bool english;
  bool digits;
};

bool needsSpace(char32_t left, char32_t right, Rules rules) {
  const auto western = [rules](char32_t c) {
    return (rules.english && ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))) ||
           (rules.digits && c >= '0' && c <= '9');
  };
  const auto han = [](char32_t c) { return QChar::script(c) == QChar::Script_Han && QChar::isLetter(c); };
  return (western(left) && han(right)) || (western(right) && han(left));
}

char32_t before(const auto& text, qsizetype i) {
  const auto ch = text.at(i - 1);
  if (ch.isLowSurrogate() && i >= 2 && text.at(i - 2).isHighSurrogate())
    return QChar::surrogateToUcs4(text.at(i - 2), ch);
  return ch.unicode();
}

char32_t after(const auto& text, qsizetype i) {
  const auto ch = text.at(i);
  if (ch.isHighSurrogate() && i + 1 < text.size() && text.at(i + 1).isLowSurrogate())
    return QChar::surrogateToUcs4(ch, text.at(i + 1));
  return ch.unicode();
}

// Inline offsets in a live document are relative to their owning top-level
// block. A freshly parsed clipboard fragment still has absolute offsets.
void protectInlines(const QVector<InlineNode>& nodes, qsizetype base, QVector<InlineRange>& ranges) {
  qsizetype htmlStart = -1;
  int htmlDepth = 0;
  for (const auto& node : nodes) {
    if (node.type() == InlineType::HtmlInline && node.sourceRange().isValid()) {
      // Inline HTML exposes the tag and its body as separate siblings.
      static const QRegularExpression paired(QStringLiteral(R"(^<(/?)(?:a|code|kbd|pre)\b)"),
                                             QRegularExpression::CaseInsensitiveOption);
      const auto tag = paired.match(node.text());
      if (tag.hasMatch()) {
        if (tag.capturedLength(1) == 0) {
          if (htmlDepth++ == 0)
            htmlStart = base + node.sourceStart();
        } else if (htmlDepth > 0 && --htmlDepth == 0) {
          ranges.append({htmlStart, base + node.sourceEnd()});
        }
      }
    }
    switch (node.type()) {
    case InlineType::Code:
    case InlineType::InlineMath:
    case InlineType::HtmlInline:
    case InlineType::Image:
    case InlineType::Link:
    case InlineType::FootnoteReference:
      if (node.sourceRange().isValid())
        ranges.append({base + node.sourceStart(), base + node.sourceEnd()});
      break;
    default:
      if (!node.children().isEmpty())
        protectInlines(node.children(), base, ranges);
      break;
    }
  }
}

void protectBlocks(const MarkdownNode& parent, qsizetype start, qsizetype end, QVector<InlineRange>& ranges) {
  const auto& children = parent.children();
  auto first = std::lower_bound(children.begin(), children.end(), start, [](const auto& child, qsizetype offset) {
    return child->sourceRange().byteEnd < offset;
  });
  for (auto it = first; it != children.end(); ++it) {
    const auto& block = **it;
    const auto range = block.sourceRange();
    if (range.byteStart > end)
      break;
    if (isLiteralBlockType(block.type()) || block.type() == BlockType::LinkDefinition) {
      // A caret at the end of an unclosed fence is still in literal text.
      ranges.append({range.byteStart, range.byteEnd + (start == end ? 1 : 0)});
      continue;
    }
    if (!block.inlines().isEmpty())
      protectInlines(block.inlines(), block.inlineAbsoluteDelta(), ranges);
    if (!block.children().empty())
      protectBlocks(block, start, end, ranges);
  }
}

// Paths and bare addresses may be ordinary Text nodes, especially with
// autolinking disabled. Keep these tokens intact regardless of parser settings.
void protectTokens(QStringView text, QVector<InlineRange>& ranges) {
  const auto hasAddressMarker = [](QStringView value) {
    return value.contains(QLatin1Char('/')) || value.contains(QLatin1Char('\\')) || value.contains(QLatin1Char('@')) ||
           value.contains(QLatin1String("www."), Qt::CaseInsensitive);
  };
  if (!hasAddressMarker(text))
    return;
  // Tokenize once, so a long unbroken line cannot trigger repeated searches
  // for the end of an address at every character.
  static const QRegularExpression tokens(QStringLiteral(R"([^\s<>"'`\[\]()，。！？；、（）【】]+)"));
  auto matches = tokens.globalMatchView(text);
  while (matches.hasNext()) {
    const auto match = matches.next();
    if (hasAddressMarker(match.capturedView()))
      ranges.append({match.capturedStart(), match.capturedEnd()});
  }
}

// Positions are UTF-16 boundaries. Only inspect pairs in [first, last],
// including both seams of a paste but excluding the edges of a selection.
SourceTextChange spacingChanges(QStringView text, qsizetype first, qsizetype last, Rules rules,
                                QVector<InlineRange> protectedRanges) {
  protectTokens(text, protectedRanges);
  std::sort(protectedRanges.begin(), protectedRanges.end(),
            [](InlineRange a, InlineRange b) { return a.start < b.start; });
  auto range = protectedRanges.cbegin();
  SourceTextChange change;
  for (qsizetype i = qMax<qsizetype>(1, first); i <= last && i < text.size(); ++i) {
    while (range != protectedRanges.cend() && range->end < i)
      ++range;
    if (range != protectedRanges.cend() && range->start <= i) {
      i = range->end;
      continue;
    }
    if (needsSpace(before(text, i), after(text, i), rules))
      change.edits.append({i, 0, 1});
  }
  return change;
}

QString spaced(QStringView text, const SourceTextChange& change, qsizetype base) {
  QString result;
  result.reserve(text.size() + change.edits.size());
  qsizetype previous = 0;
  for (const auto& edit : change.edits) {
    const auto offset = edit.start - base;
    result.append(text.sliced(previous, offset - previous));
    result.append(QLatin1Char(' '));
    previous = offset;
  }
  result.append(text.sliced(previous));
  return result;
}

} // namespace

qsizetype prepareInput(const DocumentSession& session, qsizetype start, qsizetype end, QString& input) {
  if (input.isEmpty())
    return 0;
  const QSettings settings;
  const Rules rules{settings.value(QLatin1String(kEnglish), false).toBool(),
                    settings.value(QLatin1String(kDigits), false).toBool()};
  if (!rules.english && !rules.digits)
    return input.size();

  const auto& source = session.markdownText();
  if (start < 0 || end < start || end > source.size())
    return input.size();
  // The common typing path needs only the immediate neighbors. A candidate
  // boundary is the only reason to inspect the enclosing Markdown and line.
  if (input.size() == 1 && !(start > 0 && needsSpace(before(source, start), input.front().unicode(), rules)) &&
      !(end < source.size() && needsSpace(input.front().unicode(), after(source, end), rules)))
    return input.size();
  QVector<InlineRange> ranges;
  protectBlocks(session.document().root(), start, start, ranges);
  for (const auto& range : ranges) {
    if (range.start < start && start < range.end && end <= range.end)
      return input.size();
  }

  const auto from = source.lineStartOffset(source.lineForOffset(start));
  const auto to = source.lineEndOffset(source.lineForOffset(end));
  const auto first = start - from;
  const auto last = first + input.size();
  const QString line = source.mid(from, first) + input + source.mid(end, to - end);
  ranges.clear();
  // Existing syntax is already parsed. Parse new Markdown only for structured
  // insertions, never the entire document on a keystroke.
  static const QRegularExpression markup(QStringLiteral(R"([\n`$\[<])"));
  if (input.size() > 1 &&
      (input.contains(markup) || line.startsWith(QLatin1String("    ")) || line.startsWith(QLatin1Char('\t')))) {
    auto options = session.parseOptions();
    options.enableFrontMatter = from == 0;
    auto parsed = CmarkGfmParser().parseDocument(line, options);
    if (!parsed.root)
      return input.size();
    protectBlocks(*parsed.root, first, last, ranges);
  } else {
    // An unfinished code span, link or tag has no AST node yet. Protect it
    // while the user is typing, including a paired but still empty label.
    static const QRegularExpression pending(QStringLiteral(
        R"(`+[^`\n]*`+|`+[^`\n]*$|\[[^\]\n]*(?:\]|$)|\]\([^)\n]*(?:\)|$)|<[^>\n]*(?:>|$)|\$[^$\n]*(?:\$|$))"));
    auto matches = pending.globalMatch(line);
    while (matches.hasNext()) {
      const auto match = matches.next();
      ranges.append({match.capturedStart(), match.capturedEnd()});
    }
  }
  const auto change = spacingChanges(line, first, last, rules, std::move(ranges));
  if (change.edits.isEmpty())
    return input.size();
  input = spaced(input, change, first);
  return input.size() - (change.edits.last().start == last ? 1 : 0);
}

void normalize(DocumentSession& session, qsizetype anchor, qsizetype cursor, ViewportPosition viewport,
               const QString& label) {
  if (!session.isEditingAllowed() || session.isBatchPending())
    return;
  const auto& source = session.markdownText();
  const auto start = anchor == cursor ? 0 : qMin(anchor, cursor);
  const auto end = anchor == cursor ? source.size() : qMax(anchor, cursor);
  if (start < 0 || end > source.size() || end - start < 2)
    return;
  QVector<InlineRange> ranges;
  protectBlocks(session.document().root(), start, end, ranges);
  const auto from = source.lineStartOffset(source.lineForOffset(start));
  const auto to = source.lineEndOffset(source.lineForOffset(end));
  const auto text = source.mid(from, to - from);
  for (auto& range : ranges) {
    range.start -= from;
    range.end -= from;
  }
  auto change = spacingChanges(text, start - from + 1, end - from - 1, {true, true}, std::move(ranges));
  if (change.edits.isEmpty())
    return;
  auto target = source;
  target.replace(from, to, spaced(text, change, 0));
  for (auto& edit : change.edits)
    edit.start += from;
  auto mappedViewport = viewport;
  mappedViewport.sourceOffset = change.mapOffset(viewport.sourceOffset);
  const auto newAnchor = change.mapOffset(anchor);
  const auto newCursor = change.mapOffset(cursor);
  session.applyBatchAsync(std::move(target), label, anchor, cursor, newAnchor, newCursor, viewport, mappedViewport,
                          std::move(change));
}

} // namespace muffin::prose_spacing
