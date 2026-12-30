#pragma once

#include "document/ViewportPosition.h"

#include <QString>

namespace muffin {
class DocumentSession;

namespace prose_spacing {

inline constexpr auto kEnglish = "markdown/spaceChineseEnglish";
inline constexpr auto kDigits = "markdown/spaceChineseNumbers";

// Adjust only the incoming text. The returned caret is relative to start,
// before any separator added for the untouched text to its right.
qsizetype prepareInput(const DocumentSession& session, qsizetype start, qsizetype end, QString& input);

// The explicit command applies both rules, independently of typing preferences.
void normalize(DocumentSession& session, qsizetype anchor, qsizetype cursor, ViewportPosition viewport,
               const QString& label);

} // namespace prose_spacing
} // namespace muffin
