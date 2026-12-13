#pragma once

#include <QString>
#include <QStringView>

#include "houdini.h"

namespace muffin {

struct DecodedInlineToken {
  qsizetype sourceLength = 0;
  QString text;
};

// cmark decodes escapes and entities before splitting text into autolinks.
// The adapter and the projection must count the same source characters.
inline DecodedInlineToken decodeInlineToken(QStringView source) {
  if (source.size() < 2)
    return {};
  if (source.front() == QLatin1Char('\\')) {
    const QChar ch = source.at(1);
    if (ch.unicode() >= 0x21 && ch.unicode() <= 0x7e && !ch.isLetterOrNumber())
      return {2, QString(ch)};
    return {};
  }
  if (source.front() != QLatin1Char('&'))
    return {};

  // Limit the scan to the longest possible entity, even for a long run of '&'.
  const auto body = source.mid(1, 33);
  const qsizetype semi = body.indexOf(QLatin1Char(';'));
  if (semi < 1)
    return {};
  const QByteArray bytes = body.first(semi + 1).toUtf8();
  cmark_strbuf decoded = CMARK_BUF_INIT(cmark_get_default_mem_allocator());
  const bufsize_t consumed = houdini_unescape_ent(&decoded, reinterpret_cast<const uint8_t*>(bytes.constData()),
                                                  static_cast<bufsize_t>(bytes.size()));
  DecodedInlineToken result;
  if (consumed == bytes.size() && cmark_strbuf_len(&decoded) > 0)
    result = {semi + 2, QString::fromUtf8(cmark_strbuf_cstr(&decoded), cmark_strbuf_len(&decoded))};
  cmark_strbuf_free(&decoded);
  return result;
}

} // namespace muffin
