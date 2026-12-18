#include "document/OutlineBuilder.h"

#include "document/InlineNode.h"
#include "document/MarkdownDocument.h"
#include "document/MarkdownNode.h"

#include <QtGlobal>

namespace muffin {
namespace {

void appendInlineText(const InlineNode& node, QString& text) {
  switch (node.type()) {
  case InlineType::Text:
  case InlineType::Code:
  case InlineType::HtmlInline:
  case InlineType::InlineMath:
  case InlineType::TaskMarker:
    text.append(node.textView());
    return;
  case InlineType::Image:
    text += node.alt();
    return;
  case InlineType::SoftBreak:
  case InlineType::LineBreak:
    text += QLatin1Char(' ');
    return;
  case InlineType::Emphasis:
  case InlineType::Strong:
  case InlineType::Link:
  case InlineType::Strikethrough:
  case InlineType::Highlight:
  case InlineType::Subscript:
  case InlineType::Superscript:
  case InlineType::Unknown:
    for (const InlineNode& child : node.children()) {
      appendInlineText(child, text);
    }
    return;
  }
}

QString flattenedInlineText(const QVector<InlineNode>& inlines) {
  QString text;
  for (const InlineNode& node : inlines) {
    appendInlineText(node, text);
  }
  return text.simplified();
}

// The previous heading and its ancestors are the open sections. Levels can
// skip numbers, so follow their actual levels until we find a strict parent.
int parentForHeading(const QVector<OutlineEntry>& entries, qsizetype position, int level) {
  int parent = static_cast<int>(position) - 1;
  while (parent >= 0 && entries.at(parent).level >= level) {
    parent = entries.at(parent).parentIndex;
  }
  return parent;
}

void collectHeadings(const MarkdownNode& node, NodeId topLevelId, QVector<OutlineEntry>& entries) {
  if (node.type() == BlockType::Heading) {
    const int level = qBound(1, node.headingLevel(), 6);
    QString title = flattenedInlineText(node.inlines());
    if (title.isEmpty()) {
      title = QString(level, QLatin1Char('#'));
    }

    const int parentIndex = parentForHeading(entries, entries.size(), level);
    entries.push_back({title, level, node.id(), node.sourceRange(), parentIndex, topLevelId});
  }

  for (const auto& child : node.children()) {
    collectHeadings(*child, topLevelId, entries);
  }
}

} // namespace

QVector<OutlineEntry> buildOutline(const MarkdownDocument& document) {
  return document.outline();
}

QVector<OutlineEntry> buildOutlineFragment(const MarkdownNode& topLevel) {
  QVector<OutlineEntry> entries;
  collectHeadings(topLevel, topLevel.id(), entries);
  return entries;
}

void resolveOutline(QVector<OutlineEntry>& entries, const NodeIndex& index) {
  for (qsizetype i = 0; i < entries.size(); ++i) {
    auto& entry = entries[i];
    entry.parentIndex = parentForHeading(entries, i, entry.level);
    if (const auto* heading = index.find(entry.nodeId)) {
      entry.sourceRange = heading->sourceRange();
    }
  }
}

} // namespace muffin
