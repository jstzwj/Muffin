#include "app/MarkdownSettings.h"

#include <QSettings>

namespace muffin {

ParseOptions markdownParseOptions() {
  const QSettings settings;
  ParseOptions options;
  options.enableTable = settings.value(QStringLiteral("markdown/tables"), true).toBool();
  options.enableAutolink = settings.value(QStringLiteral("markdown/autoLink"), true).toBool();
  options.enableMath = settings.value(QStringLiteral("markdown/inlineMath"), true).toBool();
  options.relaxedInlineMath = settings.value(QStringLiteral("markdown/relaxedInlineMath"), true).toBool();
  options.enableAlertBox = settings.value(QStringLiteral("markdown/alertBox"), true).toBool();
  options.enableHighlight = settings.value(QStringLiteral("markdown/highlight"), false).toBool();
  options.enableSubscript = settings.value(QStringLiteral("markdown/subscript"), false).toBool();
  options.enableSuperscript = settings.value(QStringLiteral("markdown/superscript"), false).toBool();
  options.enableUnicodeRemap = settings.value(QStringLiteral("markdown/remapUnicode"), false).toBool();

  const bool strictMode = settings.value(QStringLiteral("markdown/strictMode"), false).toBool();
  options.enableStrikethrough = !strictMode;
  options.enableTaskList = !strictMode;
  options.enableCjkPunctuation = !strictMode;
  return options;
}

} // namespace muffin
