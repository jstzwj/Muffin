#pragma once

#include "document/NodeId.h"
#include "document/SourceRange.h"

#include <QString>
#include <QVector>

namespace muffin {

class MarkdownDocument;
class MarkdownNode;
class NodeIndex;

struct OutlineEntry {
  QString title;
  int level = 1;
  NodeId nodeId;
  SourceRange sourceRange;
  int parentIndex = -1; // Nearest preceding heading with a smaller level, or -1 for a root.
  NodeId topLevelId;
};

QVector<OutlineEntry> buildOutline(const MarkdownDocument& document);
QVector<OutlineEntry> buildOutlineFragment(const MarkdownNode& topLevel);
// Reconnect entries in document order after joining fragments and refresh their source ranges.
void resolveOutline(QVector<OutlineEntry>& entries, const NodeIndex& index);

} // namespace muffin
