#include "document/DocumentSession.h"
#include "document/MarkdownDocument.h"
#include "document/MarkdownNode.h"
#include "render/BlockLayout.h"
#include "render/DocumentLayout.h"
#include "render/InlineLayout.h"
#include "theme/CssThemeMapper.h"
#include "theme/RenderTheme.h"

#include <QApplication>
#include <QColor>
#include <QStringList>
#include <QtMath>
#include <cstdio>

// The classes and the `mdtype` attribute Typora's themes select, on the shared
// style tree: what a Markdown block or inline is for a selector.

namespace {
int failures = 0;
void check(bool ok, const QString& context) {
  if (!ok) {
    ++failures;
    std::fprintf(stderr, "FAIL: %s\n", qPrintable(context));
  }
}
void closeTo(qreal actual, qreal expected, const QString& context) {
  check(qAbs(actual - expected) <= .01, context + QString(" actual=%1 expected=%2").arg(actual).arg(expected));
}
// A one-pixel PNG; its size comes from CSS.
const QString pixel = QStringLiteral(
    "data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mNkYPhfDwAChwGA60e6kg"
    "AAAABJRU5ErkJggg==");
void typoraBlockSemantics() {
  const auto theme = muffin::RenderTheme::fromDefinition(
      muffin::CssThemeMapper::fromCss("#write{margin:0;padding:0;max-width:none}"
                                      "blockquote,blockquote p,ul,ol,h2,pre,li{margin:0}"
                                      "#write > p.md-p{margin-top:96px}"
                                      "h2[mdtype=\"heading\"]{margin-top:48px}"
                                      "li.md-list-item{margin-top:24px}"
                                      "ul.ul-list{margin-top:12px}"
                                      "ol.ol-list{margin-top:6px}"
                                      "pre.md-end-block{margin-top:36px}"
                                      "tr.md-end-block{color:#ff0000}"
                                      "div[mdtype=\"math_block\"]{margin-top:18px}",
                                      "typora-blocks", {}));
  muffin::DocumentSession document;
  document.setMarkdownText("---\ntitle: T\n---\n\n# Heading\n\nParagraph\n\n- Item\n\n1. First\n\n> Quote\n\n"
                           "| a |\n|---|\n| b |\n\n```js\nx\n```\n\n$$\nx\n$$\n",
                           false);
  muffin::DocumentLayout layout;
  layout.rebuild(document.document(), theme, 400);
  const auto& root = document.document().root();
  const auto elementOf = [&](const muffin::MarkdownNode& node) { return theme.cssElementForNode(node); };
  const auto classesOf = [&](const muffin::MarkdownNode& node) {
    const auto* element = elementOf(node);
    return element ? element->classes : QStringList{};
  };
  const auto mdtype = [&](const muffin::MarkdownNode& node) {
    const auto* element = elementOf(node);
    return element ? element->attributes.value(QStringLiteral("mdtype")) : QString();
  };
  const auto block = [&](size_t index) { return root.children()[index].get(); };
  const auto frontMatter = block(0), heading = block(1), paragraph = block(2), list = block(3), ordered = block(4),
             quote = block(5), table = block(6), fence = block(7), math = block(8);
  check(classesOf(*paragraph) == QStringList{"md-end-block", "md-p"}, "a paragraph is p.md-end-block.md-p");
  check(classesOf(*heading) == QStringList{"md-end-block", "md-heading"},
        "a heading carries md-end-block and md-heading");
  check(classesOf(*list->children().front()).contains(QStringLiteral("md-list-item")),
        "a list item carries md-list-item");
  check(classesOf(*list).contains(QStringLiteral("ul-list")) && classesOf(*ordered).contains(QStringLiteral("ol-list")),
        "lists carry ul-list and ol-list");
  check(mdtype(*frontMatter) == QStringLiteral("meta_block") && mdtype(*fence) == QStringLiteral("fences") &&
            mdtype(*paragraph) == QStringLiteral("paragraph") && mdtype(*heading) == QStringLiteral("heading") &&
            mdtype(*list) == QStringLiteral("list") &&
            mdtype(*list->children().front()) == QStringLiteral("list_item") &&
            mdtype(*quote) == QStringLiteral("blockquote") && mdtype(*table) == QStringLiteral("table") &&
            mdtype(*table->children().front()) == QStringLiteral("table_row") &&
            mdtype(*table->children().front()->children().front()) == QStringLiteral("table_cell") &&
            mdtype(*math) == QStringLiteral("math_block"),
        "every block names its Markdown construct in mdtype");
  check(classesOf(*fence).contains(QStringLiteral("md-end-block")) &&
            classesOf(*math).contains(QStringLiteral("md-end-block")),
        "a code fence and a math block end a block");
  const auto marginTop = [&](const muffin::MarkdownNode& node, const QString& key) {
    const auto* style = theme.elementStyleForNode(node, key);
    return style ? style->box.margin.top() : -1.0;
  };
  closeTo(marginTop(*paragraph, "p"), 96, "#write > p.md-p reaches a paragraph");
  closeTo(marginTop(*quote->children().front(), "blockquote p"), 0,
          "#write > p.md-p does not reach a quoted paragraph");
  closeTo(marginTop(*heading, "h2"), 48, "h2[mdtype=heading] reaches a heading");
  closeTo(marginTop(*list->children().front(), "li"), 24, "li.md-list-item reaches a list item");
  closeTo(marginTop(*list, "ul"), 12, "ul.ul-list reaches an unordered list");
  closeTo(marginTop(*ordered, "ol"), 6, "ol.ol-list reaches an ordered list");
  closeTo(marginTop(*fence, "pre"), 36, "pre.md-end-block reaches a code fence");
  closeTo(marginTop(*math, "div"), 18, "[mdtype=math_block] reaches a math block");

  // The flat definition a theme is first read as uses the same host classes.
  const auto flat = muffin::CssThemeMapper::fromCss(
      "p.md-p{color:#ff0000} #write > p[mdtype=\"paragraph\"]{color:#00ff00}", "typora-flat", {});
  check(flat.colors.text == QColor("#00ff00"), "prototype paragraphs answer to p.md-p and p[mdtype=paragraph]");
}
void typoraImageSemantics() {
  const auto theme = muffin::RenderTheme::fromDefinition(
      muffin::CssThemeMapper::fromCss("#write{margin:0;padding:0;max-width:none}"
                                      "p{margin:0}"
                                      "#write p > .md-image:only-child{margin-top:64px}"
                                      "p:has(> img){margin-top:96px}"
                                      "p:has(.md-image){margin-bottom:32px}"
                                      "img{max-width:100%}",
                                      "typora-image", {}));
  const QString sentence = "Text and ![inline](" + pixel + ") in a sentence.\n\nPlain text\n";
  muffin::DocumentSession document;
  document.setMarkdownText("![alt](" + pixel + ")\n\n" + sentence, false);
  muffin::DocumentLayout layout;
  layout.rebuild(document.document(), theme, 600);
  const auto& root = document.document().root();
  const auto& imageParagraph = *root.children()[0];
  const auto& mixedParagraph = *root.children()[1];
  const auto& textParagraph = *root.children()[2];
  const auto* img = theme.cssInlineElement(imageParagraph, 0);
  check(img && img->tag == QStringLiteral("img") && img->parent && img->parent->tag == QStringLiteral("span"),
        "an image sits in a span");
  check(img && img->parent->classes == QStringList{"md-image"} &&
            img->parent->attributes.value(QStringLiteral("md-inline")) == QStringLiteral("imgtag"),
        "the span is span.md-image[md-inline=imgtag]");
  check(img && img->parent->parent == theme.cssElementForNode(imageParagraph), "the wrapper is the paragraph's child");
  const auto box = [&](const muffin::MarkdownNode& node) { return theme.elementStyleForNode(node, "p")->box; };
  // `p > .md-image:only-child` is the wrapper's rule, as it is in Typora: it
  // reaches the image paragraph through the wrapper and nothing else. Text is
  // not an element, so the one image of a sentence is an only child as well.
  check(img && theme.styleForElement(*img->parent).box.margin.top() == 64,
        "p > .md-image:only-child reaches the wrapper");
  closeTo(box(imageParagraph).margin.top(), 0, "and not the paragraph itself");
  closeTo(box(imageParagraph).margin.bottom(), 32, "p:has(.md-image) reaches it");
  closeTo(box(mixedParagraph).margin.top(), 0, "p > .md-image:only-child leaves the paragraph alone");
  const auto* inlineWrapper = theme.cssInlineElement(mixedParagraph, 9)->parent; // after "Text and "
  check(inlineWrapper && inlineWrapper->classes.contains(QStringLiteral("md-image")) &&
            theme.styleForElement(*inlineWrapper).box.margin.top() == 64,
        "the one image of a sentence is an only child");
  closeTo(box(mixedParagraph).margin.bottom(), 32, "p:has(.md-image) reaches a sentence with an image");
  closeTo(box(textParagraph).margin.top(), 0, "a text paragraph matches neither");
  closeTo(box(textParagraph).margin.bottom(), 0, "a text paragraph has no image");
  const auto style = layout.block(imageParagraph.id())->inlineLayout();
  const qreal center = style->allocatedLineRect(0).center().x();
  bool painted = false;
  for (qreal y = .5; y < style->height() && !painted; y += 1)
    painted = !style->imageSrcAtLocalPos(QPointF(center, y)).isEmpty();
  check(painted, "the single-pixel image is hit at the center of its paragraph");
}
} // namespace
int main(int argc, char** argv) {
  QApplication app(argc, argv);
  typoraBlockSemantics();
  typoraImageSemantics();
  return failures ? 1 : 0;
}
