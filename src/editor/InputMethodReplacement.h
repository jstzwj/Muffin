#pragma once

#include "editor/ProseSpacing.h"

#include <optional>
#include <utility>

namespace muffin {

// Qt measures replacementStart from the preedit position after removing any
// selection. The preedit itself is never part of the surrounding text.
struct InputMethodReplacement {
  qsizetype start, end;
  QString text;
  QString prefix, suffix;

  static std::optional<InputMethodReplacement> resolve(QStringView surrounding, qsizetype first, qsizetype last,
                                                       int from, int length, QString commit) {
    const qsizetype begin = first + from;
    const qsizetype finish = begin + length;
    if (first < 0 || last < first || last > surrounding.size() || begin < 0 || length < 0 ||
        finish > surrounding.size() - (last - first) || !commit.isValidUtf16())
      return {};
    commit.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    commit.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    InputMethodReplacement edit{begin, finish, std::move(commit), {}, {}};
    if (first != last) {
      // Keep any gap between the selection and the replacement in one undoable edit.
      if (begin > first)
        edit.prefix = surrounding.mid(last, begin - first).toString();
      if (finish < first)
        edit.suffix = surrounding.mid(finish, first - finish).toString();
      edit.start = qMin(first, begin);
      edit.end = last + qMax<qsizetype>(0, finish - first);
    }
    const auto splitsPair = [&](qsizetype i) { return i < surrounding.size() && surrounding.at(i).isLowSurrogate(); };
    if (splitsPair(edit.start) || splitsPair(edit.end) || !edit.prefix.isValidUtf16() || !edit.suffix.isValidUtf16())
      return {};
    return edit;
  }

  qsizetype prepare(const DocumentSession* session, qsizetype base) {
    if (prefix.isEmpty() && suffix.isEmpty())
      return session ? prose_spacing::prepareInput(*session, base + start, base + end, text) : text.size();
    text = prefix + text + suffix;
    return text.size() - suffix.size();
  }
};

} // namespace muffin
