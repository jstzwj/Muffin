#pragma once

#include <QVector>

#include <algorithm>

namespace muffin {

struct TableColumnMetrics {
  qreal minimum = 0;
  qreal preferred = 0;

  void includeCell(qreal minimumContent, qreal naturalContent, qreal insets, qreal em) {
    // Keep about three characters of reading space, but let short labels stay compact.
    const qreal readable = qMax(minimumContent, qMin(naturalContent, 3 * em));
    minimum = qMax(minimum, insets + readable);
    preferred = qMax(preferred, insets + qMax(readable, naturalContent));
  }
};

struct TableColumnSizing {
  QVector<qreal> widths;
  qreal totalWidth = 0;
};

inline TableColumnSizing resolveTableColumnWidths(const QVector<TableColumnMetrics>& columns, qreal available) {
  if (columns.isEmpty())
    return {};

  // As the common width rises, a column starts growing at its minimum and
  // stops at its preferred width. Sweep those breakpoints once after sorting.
  struct Boundary {
    qreal width;
    int change;
  };
  QVector<Boundary> boundaries;
  boundaries.reserve(2 * columns.size());
  qreal minimum = 0;
  qreal preferred = 0;
  for (const auto& column : columns) {
    minimum += column.minimum;
    preferred += column.preferred;
    boundaries.append({column.minimum, 1});
    boundaries.append({column.preferred, -1});
  }

  qreal level = 0;
  if (available >= preferred) {
    level = available;
  } else if (available > minimum) {
    std::sort(boundaries.begin(), boundaries.end(), [](auto a, auto b) { return a.width < b.width; });
    int growing = 0;
    qreal remaining = available - minimum;
    for (const auto& boundary : boundaries) {
      const qreal cost = (boundary.width - level) * growing;
      if (growing > 0 && remaining <= cost) {
        level += remaining / growing;
        break;
      }
      remaining -= cost;
      level = boundary.width;
      growing += boundary.change;
    }
  }

  const qreal extra = qMax<qreal>(0, available - preferred) / columns.size();
  TableColumnSizing result;
  result.widths.reserve(columns.size());
  for (const auto& column : columns)
    result.widths.append(qBound(column.minimum, level, column.preferred) + extra);
  result.totalWidth = qMax(available, minimum);
  return result;
}

} // namespace muffin
