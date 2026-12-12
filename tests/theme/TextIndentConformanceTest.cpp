#include "BrowserLayoutFont.h"
#include "document/DocumentSession.h"
#include "document/MarkdownDocument.h"
#include "document/MarkdownNode.h"
#include "render/BlockLayout.h"
#include "render/DocumentLayout.h"
#include "render/InlineLayout.h"
#include "theme/CssCompatibilityReport.h"
#include "theme/CssComputedStyleEngine.h"
#include "theme/CssThemeMapper.h"
#include "theme/DocumentStyleTree.h"
#include "theme/RenderTheme.h"

#include <QApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtMath>
#include <cstdio>

// CSS `text-indent` against the geometry Chromium produced for the same CSS and
// the same font (scripts/probe_text_indent_css.mjs), then the cascade, and the two
// selectors the reporter of issue #33 wrote.

namespace {
int failures = 0;
void check(bool ok, const QString& context) {
  if (!ok) {
    ++failures;
    std::fprintf(stderr, "FAIL: %s\n", qPrintable(context));
  }
}
void closeTo(qreal actual, qreal expected, qreal tolerance, const QString& context) {
  check(qAbs(actual - expected) <= tolerance, context + QString(" actual=%1 expected=%2").arg(actual).arg(expected));
}
void closeTo(qreal actual, qreal expected, const QString& context) {
  closeTo(actual, expected, .01, context);
}
struct Text {
  const muffin::BlockLayout* block = nullptr;
  const muffin::InlineLayout* text = nullptr;
};
// The block a browser case measured: the top-level block, or for `li` and
// `blockquote p` the list item and the quoted paragraph inside it.
Text textFor(const muffin::DocumentLayout& layout, const muffin::MarkdownNode& top, const QString& target) {
  const auto* block = layout.block(top.id());
  if (block && (target == QStringLiteral("blockquote p") || target == QStringLiteral("li")) &&
      !block->children().empty())
    block = block->children().front().get();
  return {block, block ? block->inlineLayout() : nullptr};
}
void browserCases(const QJsonObject& reference, const QString& family) {
  const qreal width = reference["viewport"].toObject()["width"].toDouble();
  for (const auto& value : reference["cases"].toArray()) {
    const auto entry = value.toObject();
    const auto id = entry["id"].toString(), markdown = entry["markdown"].toString();
    const auto expected = entry["expected"].toObject();
    auto css = entry["css"].toString();
    // Match Chromium's left-aligned baseline so the measured offset isolates text-indent.
    css.prepend("p{text-align:left}");
    css.replace("MuffinFixtureSans", family);
    auto theme = muffin::RenderTheme::fromDefinition(muffin::CssThemeMapper::fromCss(css, id, {}));
    theme.updateForViewport(width, 1600);
    muffin::DocumentSession document;
    document.setMarkdownText(markdown, false);
    muffin::DocumentLayout layout;
    layout.rebuild(document.document(), theme, width);
    const auto& top = *document.document().root().children().front();
    const auto [block, text] = textFor(layout, top, entry["target"].toString());
    check(text != nullptr, id + " native text");
    if (!text)
      continue;
    // The line a caret belongs to is read from the row it is painted in. An
    // offset that starts a wrapped line also ends the line before it, so the
    // offset alone cannot say.
    const auto lineOf = [&](const QRectF& caret) {
      for (int i = 0; i < text->visualLineCount(); ++i)
        if (text->allocatedLineRect(i).contains(caret.center()))
          return i;
      return -1;
    };
    // Every word's caret, in the line Chromium put it and at the distance from
    // the content edge. A click on the same character must find it again.
    // Source offsets count from the start of the block's own source; a list
    // item, a quoted paragraph and a heading start with their marker.
    const bool plain = entry["target"].toString() == QStringLiteral("p");
    qsizetype searched = 0, base = plain ? 0 : -1;
    for (const auto& item : expected["words"].toArray()) {
      const auto word = item.toObject();
      const auto token = word["t"].toString();
      const auto at = markdown.indexOf(token, searched);
      check(at >= 0, id + " word in source: " + token);
      if (at < 0)
        break;
      searched = at + token.size();
      if (base < 0)
        base = at;
      const qsizetype offset = at - base;
      const QString context = id + " '" + token + "'";
      const auto caret = text->cursorRectForSourceOffset(offset);
      closeTo(caret.left(), word["x"].toDouble(), 1.0, context + " caret x");
      check(lineOf(caret) == word["line"].toInt(), context + " line");
      check(text->hitTestSourceOffset(QPointF(caret.left(), caret.center().y())) == offset, context + " click");
    }
    closeTo(block->rect().height(), expected["height"].toDouble(), .5, id + " block height");
    if (id != "image-wide" && !expected["words"].toArray().isEmpty()) {
      const auto rects = text->selectionRectsForSourceOffsets(0, markdown.size());
      check(rects.size() == text->visualLineCount(), id + " selection covers every line");
      for (const auto& rect : rects)
        check(rect.left() >= -1.01 && rect.right() <= width + 1.01, id + " selection inside the content box");
    }
    // An image moves with its first line. Its own baseline is the engine's, so
    // look for where the image begins horizontally, at whatever height it has.
    for (const auto& item : expected["images"].toArray()) {
      const auto image = item.toObject();
      const auto origin = block->cssBoxGeometry().inlineTextOrigin;
      const auto imageAt = [&](qreal x) {
        for (qreal y = .5; y < text->height(); y += 1)
          if (!text->imageSrcAtLocalPos(QPointF(x, y)).isEmpty())
            return true;
        return false;
      };
      const qreal left = image["left"].toDouble();
      check(imageAt(left + 3) && (left < 3 || !imageAt(left - 3)), id + " image begins at its first line's start");
      const auto hit = layout.hitTest(QPointF(origin.x() + left + 3, origin.y() + 2), theme);
      check(hit.isValid() && hit.blockId == top.id(), id + " a click on the image stays in its block");
    }
    muffin::DocumentLayout lazy;
    lazy.rebuild(document.document(), theme, width, {}, {}, muffin::DocumentLayout::BuildPolicy::Lazy);
    lazy.buildAll(theme);
    check(lazy.block(top.id())->rect() == layout.block(top.id())->rect(), id + " eager/lazy box");
  }
}
muffin::CssThemeSheet sheet(const QString& css) {
  return muffin::CssThemeParser::parse(css, {});
}
qreal firstCaret(const QString& css, const QString& markdown, qreal width = 300) {
  muffin::DocumentSession document;
  document.setMarkdownText(markdown, false);
  const auto theme = muffin::RenderTheme::fromDefinition(
      muffin::CssThemeMapper::fromCss("#write{margin:0;padding:0;max-width:none}" + css, "indent", {}));
  muffin::DocumentLayout layout;
  layout.rebuild(document.document(), theme, width);
  const auto& top = *document.document().root().children().front();
  return layout.block(top.id())->inlineLayout()->cursorRectForSourceOffset(0).left();
}
void textIndentCascade() {
  using muffin::CssComputedStyleEngine;
  for (const char* valid : {"0", "2em", "40PX", "10%", "2rem", "calc(1em + 12px)", "calc(1em - 12px)", "40px hanging",
                            "hanging 40px", "2em each-line hanging", "inherit", "unset"})
    check(CssComputedStyleEngine::supportsDeclaration(QStringLiteral("text-indent"), QString::fromLatin1(valid)),
          QString("text-indent accepted: %1").arg(valid));
  // A line cannot start left of its block, so a negative length is refused
  // like any value the engine cannot draw; `hanging` needs no negative value.
  for (const char* invalid : {"", "-40px", "-1em", "-10%", "40px -10px hanging", "hanging", "each-line",
                              "hanging hanging", "2em 3em", "2 hanging", "auto", "2em%", "1e"})
    check(!CssComputedStyleEngine::supportsDeclaration(QStringLiteral("text-indent"), QString::fromLatin1(invalid)),
          QString("text-indent rejected: '%1'").arg(invalid));
  check(muffin::CssThemeSheet::supportsMatches(QStringLiteral("(text-indent: 2em)")), "@supports sees text-indent");
  check(!muffin::CssThemeSheet::supportsMatches(QStringLiteral("(text-indent: -2em)")),
        "@supports rejects a value the cascade rejects");
  closeTo(firstCaret("p{text-indent:-40px;padding-left:60px}", "alpha beta"), 0,
          "a refused value leaves the lines flush");
  closeTo(firstCaret("p{text-indent:40px;text-indent:-40px}", "alpha beta"), 40,
          "a refused value keeps the one before it");
  closeTo(firstCaret("p{text-indent:calc(0px - 40px)}", "alpha beta"), 0,
          "a calc() that ends up negative is held at the edge");

  const auto engine =
      std::make_unique<CssComputedStyleEngine>(sheet("#write{font-size:20px;text-indent:2em}"
                                                     "p{font-size:40px;text-indent:3em;text-indent:bogus}"
                                                     "p.reset{text-indent:initial}"));
  muffin::CssElement write;
  write.tag = "div";
  write.id = "write";
  muffin::CssElement p;
  p.tag = "p";
  p.parent = &write;
  muffin::CssElement span;
  span.tag = "span";
  span.parent = &p;
  const auto declared = engine->styleFor(p);
  closeTo(declared.length("text-indent").px, 120, "text-indent em uses the declaring element's font");
  check(declared.resolvedValue("text-indent") == QStringLiteral("120px"),
        "an invalid value leaves the declaration before it in force");
  const auto inherited = engine->styleFor(span);
  closeTo(inherited.length("text-indent").px, 120, "text-indent inherits as the length computed on the parent");
  check(inherited.hasProperty("text-indent"), "an element without its own text-indent inherits one");
  p.classes << QStringLiteral("reset");
  check(!engine->styleFor(p).hasProperty("text-indent"), "text-indent: initial is the zero it started from");
  p.classes.clear();

  const auto keywords = std::make_unique<CssComputedStyleEngine>(sheet("#write{font-size:16px;--indent:2em hanging}"
                                                                       "p{text-indent:var(--indent)}"
                                                                       "h2{text-indent:3em each-line hanging}"));
  const auto project = [&](const muffin::CssElement& element) {
    return muffin::CssThemeMapper::projectComputedStyle(element.tag, keywords->styleFor(element));
  };
  const auto indented = project(p);
  closeTo(indented.text.textIndent.length.px, 32, "a variable may carry text-indent and its keyword");
  check(indented.text.textIndent.hanging && !indented.text.textIndent.eachLine, "text-indent: 2em hanging");
  muffin::CssElement h;
  h.tag = "h2";
  h.parent = &write;
  const auto heading = project(h);
  closeTo(heading.text.textIndent.length.px, 48, "heading text-indent in its own em");
  check(heading.text.textIndent.hanging && heading.text.textIndent.eachLine, "text-indent: 3em each-line hanging");
  muffin::CssElement loose;
  loose.tag = "p";
  const auto absent = muffin::CssThemeMapper::projectComputedStyle(
      "p", std::make_unique<CssComputedStyleEngine>(sheet("p{text-indent:var(--absent)}"))->styleFor(loose));
  check(absent.text.textIndent.isZero(), "a variable that names nothing leaves the lines flush");
  const auto percent = muffin::CssThemeMapper::projectComputedStyle(
      "p", std::make_unique<CssComputedStyleEngine>(sheet("p{text-indent:10%}"))->styleFor(loose));
  closeTo(percent.text.textIndent.length.fraction, .1, "a percentage stays a percentage until layout");

  const auto report =
      muffin::CssCompatibilityReport::analyze(sheet("#write > p{text-indent:2em} p{margin-top:2em}"), {});
  for (const auto& finding : report.toJson()["findings"].toArray())
    check(finding.toObject()["property"].toString() != QStringLiteral("text-indent"),
          "the audit no longer calls text-indent unverified");
  const auto refused = muffin::CssCompatibilityReport::analyze(sheet("p{text-indent:-2em}"), {});
  bool reported = false;
  for (const auto& finding : refused.toJson()["findings"].toArray())
    reported = reported || (finding.toObject()["property"].toString() == QStringLiteral("text-indent") &&
                            finding.toObject()["code"].toString() == QStringLiteral("unsupported-property-value"));
  check(reported, "the audit reports a value the engine refuses");
}
// What a browser does with `dir=auto` cannot be compared here: it starts a
// right-to-left paragraph at its right edge, and a native paragraph is flush
// left. The rule for the indent is the same for every paragraph, so compare the
// paragraph with and without it.
void rightToLeftParagraph() {
  const QString hebrew = QStringLiteral("תשע עשרה נקודות אחת שתים שלום  \nארבע חמש שש שבע שמונה");
  const auto carets = [&](const QString& css) {
    muffin::DocumentSession document;
    document.setMarkdownText(hebrew, false);
    const auto theme = muffin::RenderTheme::fromDefinition(muffin::CssThemeMapper::fromCss(
        "#write{margin:0;padding:0;max-width:none}p{font-size:16px;line-height:20px}" + css, "rtl", {}));
    muffin::DocumentLayout layout;
    layout.rebuild(document.document(), theme, 300);
    const auto* text = layout.block(document.document().root().children().front()->id())->inlineLayout();
    return QVector<qreal>{text->cursorRectForSourceOffset(0).left(),
                          text->cursorRectForSourceOffset(hebrew.indexOf(QStringLiteral("ארבע"))).left()};
  };
  const auto plain = carets(""), first = carets("p{text-indent:40px}"), each = carets("p{text-indent:40px each-line}");
  closeTo(first[0] - plain[0], 40, "the first line of a right-to-left paragraph is indented");
  closeTo(first[1] - plain[1], 0, "the line after its forced break is not, without each-line");
  closeTo(each[1] - plain[1], 40, "and is with each-line");
}
void reporterRules() {
  // Issue #33, both variants as the reporter wrote them.
  const QString variantA =
      QStringLiteral("#write > p.md-p:not(:has(> img)):not(:has(.md-image)):not(:has(.md-toc)) { text-indent: 2em; }");
  const QString variantB = QStringLiteral(
      "#write > p.md-p { text-indent: 2em; }"
      "#write > p.md-p:has(> img), #write > p.md-p > .md-image:only-child, #write > p.md-p > .md-toc { text-indent: 0; }");
  const QString markdown = QStringLiteral(
      "Body paragraph\n\n> Quoted paragraph\n\n- Listed paragraph\n\n![alt](image.png)\n\nNext body paragraph\n");
  // The first variant leaves an image paragraph out. The second resets the
  // wrapper, an inline box with no first line of its own, so in a browser the
  // image paragraph stays indented like any other; here it does the same.
  const struct {
    const QString* css;
    qreal imageIndent;
  } variants[]{{&variantA, 0}, {&variantB, 32}};
  for (const auto& variant : variants) {
    const auto theme = muffin::RenderTheme::fromDefinition(muffin::CssThemeMapper::fromCss(
        "#write{font-size:16px;margin:0;padding:0;max-width:none}p,blockquote,ul{margin:0}p{text-align:left}" +
            *variant.css,
        "reporter", {}));
    muffin::DocumentSession document;
    document.setMarkdownText(markdown, false);
    muffin::DocumentLayout layout;
    layout.rebuild(document.document(), theme, 600);
    const auto indentOf = [&](const muffin::BlockLayout* block) {
      return block ? block->inlineLayout()->cursorRectForSourceOffset(0).left() : -1.0;
    };
    const auto& root = document.document().root();
    closeTo(indentOf(layout.block(root.children()[0]->id())), 32, "body paragraph indented by two characters");
    closeTo(indentOf(layout.block(root.children()[1]->id())->children().front().get()), 0, "quoted paragraph flush");
    closeTo(indentOf(layout.block(root.children()[2]->id())->children().front().get()), 0, "list item flush");
    closeTo(indentOf(layout.block(root.children()[3]->id())), variant.imageIndent, "image paragraph as in a browser");
    closeTo(indentOf(layout.block(root.children()[4]->id())), 32, "paragraph after the image indented again");
  }
}
} // namespace
int main(int argc, char** argv) {
  qputenv("QT_FONT_DPI", "96");
  QApplication app(argc, argv);
  QFile file(QStringLiteral(MUFFIN_SOURCE_DIR "/tests/fixtures/theme/text-indent-browser.json"));
  if (!file.open(QIODevice::ReadOnly))
    qFatal("Cannot open text-indent browser reference");
  const auto reference = QJsonDocument::fromJson(file.readAll()).object();
  const auto aliases = browserLayoutFont(reference);
  const auto family = aliases.value(reference["font"].toObject()["family"].toString().toLower());
  browserCases(reference, family);
  textIndentCascade();
  rightToLeftParagraph();
  reporterRules();
  return failures ? 1 : 0;
}
