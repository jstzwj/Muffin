#pragma once

#include <QHash>
#include <QString>

namespace muffin {

// Use one generator per document, visiting headings in outline order. Remember
// the next suffix so a run of identical headings does not rescan all its peers.
class HeadingSlugs {
public:
  QString next(const QString& title) {
    QString base;
    base.reserve(title.size());
    for (const auto c : title.toLower()) {
      if (c.isSpace())
        base += '-';
      else if (c.isLetterOrNumber() || c == '-' || c == '_' || c.isMark() || c.isSurrogate())
        base += c;
    }

    auto& suffix = nextSuffix_[base];
    if (suffix == 0) {
      suffix = 1;
      return base;
    }
    QString slug;
    do {
      slug = base + '-' + QString::number(suffix++);
    } while (nextSuffix_.contains(slug));
    nextSuffix_.insert(slug, 1);
    return slug;
  }

private:
  QHash<QString, int> nextSuffix_;
};

} // namespace muffin
