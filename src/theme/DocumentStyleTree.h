#pragma once

#include "theme/CssComputedStyleEngine.h"

#include <memory>

namespace muffin {

// Author sheets stay unchanged. Each document backend composes the same host
// defaults below them, without accumulating copies across viewport changes.
CssThemeSheet documentStyleSheet(const CssThemeSheet& author);

// HTML presentational hints participate below author CSS in every native
// backend, including containers projected over Markdown blocks.
inline void addHtmlPresentationHints(CssElement& element) {
  const QString align = element.attributes.value(QStringLiteral("align")).toLower();
  if (element.tag == QLatin1String("center"))
    element.presentationDeclarations = CssThemeParser::parseDeclarations(QStringLiteral("text-align:center"));
  else if (align == QLatin1String("left") || align == QLatin1String("center") || align == QLatin1String("right") ||
           align == QLatin1String("justify"))
    element.presentationDeclarations = CssThemeParser::parseDeclarations(QStringLiteral("text-align:") + align);
}

// Theme compatibility classes describe the Markdown host, rather than a
// selector-matching exception. Prototypes and live nodes use this same contract.
//
// Typora names the Markdown construct behind every block in its `mdtype`
// attribute, marks the blocks a caret can end in as `md-end-block`, and gives
// the paragraph and the list their own classes. Themes select by all three
// (`#write > p.md-p`, `p[mdtype="paragraph"]`, `li.md-list-item`, `ul.ul-list`).
// A tag that stands for more than one construct (front matter and a code fence
// share `pre`) gets its `mdtype` from the node; see typoraMdtypeForNode.
inline const QStringList& typoraParagraphClasses() {
  static const QStringList classes{QStringLiteral("md-end-block"), QStringLiteral("md-p")};
  return classes;
}
inline void addDocumentHostClasses(CssElement& element) {
  const auto& tag = element.tag;
  const auto endsBlock = [&] { element.classes << QStringLiteral("md-end-block"); };
  if (tag.size() == 2 && tag[0] == QLatin1Char('h') && tag[1] >= QLatin1Char('1') && tag[1] <= QLatin1Char('6')) {
    endsBlock();
    element.classes << QStringLiteral("md-heading");
    element.attributes.insert(QStringLiteral("mdtype"), QStringLiteral("heading"));
  }
  if (tag == QLatin1String("pre")) {
    element.classes << QStringLiteral("md-fences");
    endsBlock();
    element.attributes.insert(QStringLiteral("mdtype"), QStringLiteral("fences"));
  }
  if (tag == QLatin1String("p")) {
    element.classes += typoraParagraphClasses();
    element.attributes.insert(QStringLiteral("mdtype"), QStringLiteral("paragraph"));
  }
  if (tag == QLatin1String("blockquote"))
    element.attributes.insert(QStringLiteral("mdtype"), QStringLiteral("blockquote"));
  if (tag == QLatin1String("ul") || tag == QLatin1String("ol")) {
    element.classes << (tag == QLatin1String("ul") ? QStringLiteral("ul-list") : QStringLiteral("ol-list"));
    element.attributes.insert(QStringLiteral("mdtype"), QStringLiteral("list"));
  }
  if (tag == QLatin1String("li")) {
    element.classes << QStringLiteral("md-list-item");
    element.attributes.insert(QStringLiteral("mdtype"), QStringLiteral("list_item"));
  }
  if (tag == QLatin1String("table"))
    element.attributes.insert(QStringLiteral("mdtype"), QStringLiteral("table"));
  if (tag == QLatin1String("tr")) {
    endsBlock();
    element.attributes.insert(QStringLiteral("mdtype"), QStringLiteral("table_row"));
  }
  if (tag == QLatin1String("td") || tag == QLatin1String("th"))
    element.attributes.insert(QStringLiteral("mdtype"), QStringLiteral("table_cell"));
  if (tag == QLatin1String("hr"))
    element.attributes.insert(QStringLiteral("mdtype"), QStringLiteral("hr"));
}

// Typora wraps a Markdown inline in `span[md-inline=<kind>]` and the semantic
// tag inside it. An image's wrapper is `span.md-image`: the image path belongs
// to the wrapper when it is expanded, so themes select the wrapper rather than
// the img (`#write p > .md-image:only-child`, `p:has(.md-image)`).
inline QString markdownInlineKind(const QString& tag) {
  if (tag == "strong")
    return QStringLiteral("strong");
  if (tag == "em")
    return QStringLiteral("em");
  if (tag == "code")
    return QStringLiteral("code");
  if (tag == "a")
    return QStringLiteral("link");
  if (tag == "del")
    return QStringLiteral("strike");
  if (tag == "mark")
    return QStringLiteral("highlight");
  if (tag == "sub")
    return QStringLiteral("sub");
  if (tag == "sup")
    return QStringLiteral("sup");
  if (tag == "img")
    return QStringLiteral("imgtag");
  return {};
}
inline QString inlineWrapperClass(const QString& kind) {
  return kind == QLatin1String("imgtag") ? QStringLiteral("md-image") : QString();
}
inline void addInlineWrapperIdentity(CssElement& wrapper, const QString& kind) {
  wrapper.attributes.insert(QStringLiteral("md-inline"), kind);
  if (const auto name = inlineWrapperClass(kind); !name.isEmpty() && !wrapper.classes.contains(name))
    wrapper.classes << name;
}

// The document host is shared by Markdown, HTML and theme previews. Elements
// are owned for the lifetime of a style snapshot; synthetic table sections and
// inline children use the same topology as their HTML counterparts.
struct DocumentStyleHost {
  CssElement html;
  CssElement body;
  CssElement content;
  CssElement write;

  DocumentStyleHost() {
    html.tag = QStringLiteral("html");
    body.tag = QStringLiteral("body");
    body.parent = &html;
    content.tag = QStringLiteral("content");
    content.parent = &body;
    write.tag = QStringLiteral("div");
    write.id = QStringLiteral("write");
    write.classes << QStringLiteral("md-document");
    write.parent = &content;
  }
  DocumentStyleHost(const DocumentStyleHost&) = delete;
  DocumentStyleHost& operator=(const DocumentStyleHost&) = delete;
};

class DocumentStylePrototypes {
public:
  DocumentStyleHost host;

  // Immutable prototypes may cache while the mapper owns them. When borrowing
  // an engine, release cacheIdentities() before this tree is destroyed.
  explicit DocumentStylePrototypes(bool cacheable = false) : cacheable_(cacheable) {
    if (cacheable_) {
      host.html.cacheId = nextCssElementIdentity();
      host.body.cacheId = nextCssElementIdentity();
      host.content.cacheId = nextCssElementIdentity();
      host.write.cacheId = nextCssElementIdentity();
    }
  }

  const CssElement& element(const QString& key) {
    if (key == QStringLiteral("html"))
      return host.html;
    if (key == QStringLiteral("body"))
      return host.body;
    if (key == QStringLiteral("content"))
      return host.content;
    if (key == QStringLiteral("#write"))
      return host.write;
    const auto found = elements_.constFind(key);
    if (found != elements_.constEnd())
      return *found.value();
    auto value = std::make_shared<CssElement>();
    elements_.insert(key, value);
    const qsizetype pseudo = key.indexOf(QStringLiteral("::"));
    if (pseudo >= 0) {
      const auto& parent = element(key.left(pseudo));
      *value = parent;
      value->pseudoElement = key.mid(pseudo + 2);
      value->originatingElement = &parent;
    } else {
      const qsizetype space = key.lastIndexOf(QLatin1Char(' '));
      value->tag = key.mid(space + 1);
      if (value->tag.startsWith(QLatin1Char('.'))) {
        value->classes << value->tag.mid(1);
        value->tag = QStringLiteral("span");
      }
      QString parentKey = space >= 0 ? key.left(space) : QStringLiteral("#write");
      if (key == QStringLiteral("code") || key == QStringLiteral("kbd") || key == QStringLiteral("a") ||
          key == QStringLiteral("mark") || key == QStringLiteral("del") || key == QStringLiteral("em") ||
          key == QStringLiteral("strong") || key == QStringLiteral("img"))
        parentKey = QStringLiteral("p");
      if (key == QStringLiteral("li"))
        parentKey = QStringLiteral("ul");
      if (key == QStringLiteral("thead") || key == QStringLiteral("tbody"))
        parentKey = QStringLiteral("table");
      if (key == QStringLiteral("th"))
        parentKey = QStringLiteral("thead tr");
      if (key == QStringLiteral("td"))
        parentKey = QStringLiteral("tbody tr");
      if (key == QStringLiteral("table"))
        parentKey = QStringLiteral(".table-figure");
      if (key == QStringLiteral(".table-figure"))
        value->tag = QStringLiteral("figure");
      if (key == QStringLiteral("pre") || key == QStringLiteral(".md-fences")) {
        value->tag = QStringLiteral("pre");
        value->classes.clear();
      }
      addDocumentHostClasses(*value);
      value->parent = &element(parentKey);
      const QString kind = markdownInlineKind(value->tag);
      if (parentKey == "p" && !kind.isEmpty()) {
        auto wrapper = std::make_shared<CssElement>();
        wrapper->tag = QStringLiteral("span");
        addInlineWrapperIdentity(*wrapper, kind);
        wrapper->parent = value->parent;
        if (cacheable_)
          wrapper->cacheId = nextCssElementIdentity();
        value->parent = wrapper.get();
        wrappers_.insert(key, std::move(wrapper));
      }
      if (parentKey == "pre" && value->tag == "code")
        value->classes << QStringLiteral("md-fencescode");
    }
    if (cacheable_)
      value->cacheId = nextCssElementIdentity();
    return *value;
  }

  QVector<quint64> cacheIdentities() const {
    QVector<quint64> ids{host.html.cacheId, host.body.cacheId, host.content.cacheId, host.write.cacheId};
    for (const auto& element : elements_)
      ids.append(element->cacheId);
    for (const auto& wrapper : wrappers_)
      ids.append(wrapper->cacheId);
    return ids;
  }

private:
  bool cacheable_ = false;
  QHash<QString, std::shared_ptr<CssElement>> elements_;
  QHash<QString, std::shared_ptr<CssElement>> wrappers_;
};

} // namespace muffin
