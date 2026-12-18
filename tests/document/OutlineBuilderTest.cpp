#include "document/MarkdownDocument.h"
#include "document/DocumentSession.h"
#include "document/OutlineBuilder.h"
#include "parser/CmarkGfmParser.h"

#include <QCoreApplication>
#include <QDebug>

#include <utility>

using namespace muffin;

namespace {

[[noreturn]] void fail(const QString& message) {
  qCritical().noquote() << message;
  std::exit(1);
}

void require(bool condition, const QString& message) {
  if (!condition) {
    fail(message);
  }
}

void parseDocument(MarkdownDocument& document, const QString& markdown) {
  CmarkGfmParser parser;
  ParseOptions options;
  ParseResult parsed = parser.parseDocument(markdown, options);
  require(parsed.root != nullptr, QStringLiteral("Parser returned null root"));
  document.setMarkdownText(markdown, std::move(parsed.root));
}

void testEmptyDocumentHasNoOutline() {
  MarkdownDocument document;
  parseDocument(document, QString());
  require(buildOutline(document).isEmpty(), QStringLiteral("Empty document should not have outline entries"));
}

void testHeadingLevelsAndRanges() {
  const QString markdown = QStringLiteral("# Title\n\n"
                                          "Text\n\n"
                                          "## Child\n\n"
                                          "###### Deep\n");
  MarkdownDocument document;
  parseDocument(document, markdown);
  const QVector<OutlineEntry> outline = buildOutline(document);

  require(outline.size() == 3, QStringLiteral("Unexpected outline size"));
  require(outline[0].title == QStringLiteral("Title"), QStringLiteral("H1 title mismatch"));
  require(outline[0].level == 1, QStringLiteral("H1 level mismatch"));
  require(outline[0].parentIndex == -1, QStringLiteral("H1 parent mismatch"));
  require(outline[0].nodeId.isValid(), QStringLiteral("H1 node id invalid"));
  require(outline[0].sourceRange.byteStart == 0, QStringLiteral("H1 range start mismatch"));

  require(outline[1].title == QStringLiteral("Child"), QStringLiteral("H2 title mismatch"));
  require(outline[1].level == 2, QStringLiteral("H2 level mismatch"));
  require(outline[1].parentIndex == 0, QStringLiteral("H2 parent mismatch"));

  require(outline[2].title == QStringLiteral("Deep"), QStringLiteral("H6 title mismatch"));
  require(outline[2].level == 6, QStringLiteral("H6 level mismatch"));
  require(outline[2].parentIndex == 1, QStringLiteral("H6 parent mismatch"));
}

void testSkippedHeadingLevelsUseNearestLowerParent() {
  MarkdownDocument document;
  parseDocument(document, QStringLiteral("# Root\n\n"
                                         "### Grandchild\n\n"
                                         "## Sibling\n\n"
                                         "#### Nested\n"));
  const QVector<OutlineEntry> outline = buildOutline(document);

  require(outline.size() == 4, QStringLiteral("Unexpected skipped-level outline size"));
  require(outline[1].parentIndex == 0, QStringLiteral("H3 should attach to H1"));
  require(outline[2].parentIndex == 0, QStringLiteral("H2 should attach to H1"));
  require(outline[3].parentIndex == 2, QStringLiteral("H4 should attach to nearest previous H2"));
}

void testSparseHeadingHierarchy() {
  const QString markdown = QStringLiteral("### First\n\n### Second\n\n"
                                          "# Root\n\n### A\n\n### B\n\n###### Deep\n\n###### Peer\n\n"
                                          "#### Back\n\n### C\n\n## D\n\n## E\n");
  MarkdownDocument document;
  parseDocument(document, markdown);
  const auto checkParents = [](const QVector<OutlineEntry>& entries) {
    const QVector<int> expected{-1, -1, -1, 2, 2, 4, 4, 4, 2, 2, 2};
    require(entries.size() == expected.size(),
            QStringLiteral("Skipped levels must not introduce placeholder headings"));
    for (qsizetype i = 0; i < entries.size(); ++i) {
      require(entries[i].parentIndex == expected[i], QStringLiteral("Wrong parent for %1: expected %2, got %3")
                                                         .arg(entries[i].title)
                                                         .arg(expected[i])
                                                         .arg(entries[i].parentIndex));
    }
  };
  checkParents(document.outline());
  checkParents(buildOutlineFragment(document.root()));

  CmarkGfmParser parser;
  auto parsed = parser.parseDocument(markdown, ParseOptions{});
  auto prepared = MarkdownDocument::prepareState(PieceTable(markdown), std::move(parsed.root));
  checkParents(prepared->outline);
}

void testLevelEditReparentsFollowingHeadings() {
  DocumentSession session;
  const QString markdown = QStringLiteral("# Root\n\n## A\n\n### B\n\n#### C\n");
  session.setMarkdownText(markdown, false);
  const auto before = session.document().outline();
  require(before.size() == 4 && before[2].parentIndex == 1, QStringLiteral("B should start under A"));
  const auto offset = markdown.indexOf(QStringLiteral("## A"));
  require(session.applyTextEdit(offset, 0, QStringLiteral("#")) == TextEditResult::AppliedLocally,
          QStringLiteral("Changing A from H2 to H3 should use the incremental outline path"));
  const auto after = session.document().outline();
  require(after.size() == 4 && after[1].level == 3 && after[1].parentIndex == 0 && after[2].parentIndex == 0 &&
              after[3].parentIndex == 2,
          QStringLiteral("A and B should become siblings while C stays under B"));
}

void testInlineTextFlattening() {
  MarkdownDocument document;
  parseDocument(document, QStringLiteral("# **Bold** [Link](https://example.com) `code` $x$ ![Alt](img.png)\n"));
  const QVector<OutlineEntry> outline = buildOutline(document);

  require(outline.size() == 1, QStringLiteral("Inline heading outline size mismatch"));
  require(outline[0].title == QStringLiteral("Bold Link code x Alt"),
          QStringLiteral("Inline heading text was not flattened: %1").arg(outline[0].title));
}

void testOutlineIndexTracksLocalEdits() {
  DocumentSession session;
  session.setMarkdownText(QStringLiteral("# A\n\nbody\n\n## B\n"), false);
  const quint64 initialRevision = session.document().outlineRevision();
  const qsizetype oldBStart = session.document().outline().at(1).sourceRange.byteStart;

  require(session.applyTextEdit(8, 0, QStringLiteral("x")) != muffin::TextEditResult::Rejected,
          QStringLiteral("Body edit should apply locally"));
  require(session.document().outlineRevision() == initialRevision,
          QStringLiteral("Non-heading edit should not invalidate heading index"));
  require(session.document().outline().at(1).sourceRange.byteStart == oldBStart + 1,
          QStringLiteral("Lazy heading source range did not shift"));

  require(session.applyTextEdit(3, 0, QStringLiteral("x")) != muffin::TextEditResult::Rejected,
          QStringLiteral("Heading edit should apply locally"));
  const QVector<OutlineEntry> outline = session.document().outline();
  require(session.document().outlineRevision() > initialRevision,
          QStringLiteral("Heading edit should advance outline revision"));
  require(outline.size() == 2 && outline.at(0).title == QStringLiteral("Ax") &&
              outline.at(1).title == QStringLiteral("B"),
          QStringLiteral("Incremental outline titles/order mismatch"));
  require(outline.at(1).parentIndex == 0, QStringLiteral("Incremental outline hierarchy mismatch"));
}

} // namespace

int main(int argc, char** argv) {
  QCoreApplication app(argc, argv);
  testEmptyDocumentHasNoOutline();
  testHeadingLevelsAndRanges();
  testSkippedHeadingLevelsUseNearestLowerParent();
  testSparseHeadingHierarchy();
  testLevelEditReparentsFollowingHeadings();
  testInlineTextFlattening();
  testOutlineIndexTracksLocalEdits();
  return 0;
}
