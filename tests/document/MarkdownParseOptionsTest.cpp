#include "app/MarkdownSettings.h"
#include "document/DocumentSession.h"
#include "document/MarkdownNode.h"
#include "parser/CmarkGfmParser.h"

#include "../parser/ParserTestUtils.h"

#include <QCoreApplication>
#include <QObject>
#include <QSettings>
#include <QTemporaryDir>

using namespace muffin;

// Phase 0 foundation for the Markdown preferences page: ParseOptions::operator== (skip-reparse
// guard), the parser honoring enableMath (previously a dead field — math was attached
// unconditionally), and DocumentSession::setParseOptions reparsing only on change.

namespace {
int countBlocks(const MarkdownNode& node, BlockType type) {
  int count = node.type() == type ? 1 : 0;
  for (const auto& child : node.children()) {
    count += countBlocks(*child, type);
  }
  return count;
}

int countInlineType(const QVector<InlineNode>& inlines, InlineType type) {
  int count = 0;
  for (const InlineNode& inlineNode : inlines) {
    if (inlineNode.type() == type) {
      ++count;
    }
    count += countInlineType(inlineNode.children(), type);
  }
  return count;
}

int countInlineType(const MarkdownNode& node, InlineType type) {
  int count = countInlineType(node.inlines(), type);
  for (const auto& child : node.children()) {
    count += countInlineType(*child, type);
  }
  return count;
}
} // namespace

void testParseOptionsEquality() {
  ParseOptions a;
  ParseOptions b;
  require(a == b, "default ParseOptions should be equal");
  b.enableMath = false;
  require(!(a == b), "differing enableMath should be unequal");
  b = a;
  b.enableAutolink = false;
  require(!(a == b), "differing enableAutolink should be unequal");
  b = a;
  b.enableTable = false;
  require(!(a == b), "differing enableTable should be unequal");
  b = a;
  b.relaxedInlineMath = false;
  require(!(a == b), "differing relaxedInlineMath should be unequal");
}

void testEnableMathGatesMathBlockParsing() {
  CmarkGfmParser parser;
  ParseOptions withMath; // enableMath defaults to true
  ParseOptions noMath;
  noMath.enableMath = false;
  const QString markdown = "$$\ny = x\n$$\n";

  ParseResult withResult = parser.parseDocument(markdown, withMath);
  ParseResult noResult = parser.parseDocument(markdown, noMath);
  require(withResult.root != nullptr, "parse with math should produce a root");
  require(noResult.root != nullptr, "parse without math should produce a root");
  require(countMathBlocks(*withResult.root) >= 1, "math block should parse when enableMath=true");
  require(countMathBlocks(*noResult.root) == 0, "math block should NOT parse when enableMath=false");
}

void testSetParseOptionsReparsesOnlyOnChange() {
  DocumentSession session;
  int parsedCount = 0;
  QObject::connect(&session, &DocumentSession::parsed, [&parsedCount](qint64) { ++parsedCount; });

  session.setMarkdownText(QStringLiteral("Hello world"), false);
  const int afterInit = parsedCount;
  require(afterInit >= 1, "setMarkdownText should parse and emit parsed");

  // Same (default) options → operator== equal → no re-parse, no signal.
  session.setParseOptions(ParseOptions{});
  require(parsedCount == afterInit, "unchanged options should not trigger a re-parse");

  // Different options → re-parse + signal.
  ParseOptions changed;
  changed.enableMath = false;
  session.setParseOptions(changed);
  require(parsedCount > afterInit, "changed options should trigger a re-parse");
  require(session.markdownText().toString() == QStringLiteral("Hello world"), "re-parse must preserve text");
}

void testPipeTablesFollowTheirOwnSetting() {
  QSettings settings;
  settings.setValue(QStringLiteral("markdown/strictMode"), true);
  settings.remove(QStringLiteral("markdown/tables"));

  // Issue #40: a document with both aligned and unaligned pipe tables, opened with the
  // settings of an existing Strict Mode user who has no table preference yet.
  const QString markdown = QStringLiteral("## this is a pen\n\nhello world!!\n\n"
                                          "| title | des | details |\n"
                                          "|:------|:----|:--------|\n"
                                          "| 1     |   2 |       3 |\n\n\n"
                                          "| Month    | Savings |\n"
                                          "| -------- | ------- |\n"
                                          "| January  | $250    |\n"
                                          "| February | $80     |\n"
                                          "| March    | $420    |\n");

  DocumentSession session;
  for (bool breakOnSingleNewline : {false, true}) {
    settings.setValue(QStringLiteral("markdown/breakOnSingleNewline"), breakOnSingleNewline);
    session.setParseOptions(markdownParseOptions());
    session.setMarkdownText(markdown, false);

    const MarkdownNode& root = session.document().root();
    require(countBlocks(root, BlockType::Table) == 2, "both tables should parse in Strict Mode with default settings");
    const auto* aligned = session.document().topLevelBlockAtOffset(markdown.indexOf(QStringLiteral("| title")));
    require(aligned && aligned->tableAlignments() == QVector<TableAlignment>(3, TableAlignment::Left),
            "the first table should preserve its three left-aligned columns");
    const auto* savings = session.document().topLevelBlockAtOffset(markdown.indexOf(QStringLiteral("| Month")));
    require(savings && savings->type() == BlockType::Table && savings->children().size() == 4 &&
                childAt(*savings, 0).tableRowIsHeader(),
            "the second table should have a header and three data rows");
  }

  for (bool strictMode : {true, false}) {
    settings.setValue(QStringLiteral("markdown/strictMode"), strictMode);
    settings.setValue(QStringLiteral("markdown/tables"), false);
    session.setParseOptions(markdownParseOptions());
    require(countBlocks(session.document().root(), BlockType::Table) == 0, "the table switch should disable tables");

    settings.setValue(QStringLiteral("markdown/tables"), true);
    session.setParseOptions(markdownParseOptions());
    require(countBlocks(session.document().root(), BlockType::Table) == 2, "the table switch should restore tables");
    require(session.markdownText().toString() == markdown, "toggling tables should preserve the document source");
    require(!session.document().isModified(), "toggling tables should preserve the document's saved state");
  }

  settings.remove(QStringLiteral("markdown"));
}

void testStrictModeGatesStrikethroughAndTaskLists() {
  CmarkGfmParser parser;
  const QString markdown = QStringLiteral("$$\ny = x\n$$\n\n"
                                          "~~struck~~\n\n"
                                          "- [ ] task\n");

  QSettings settings;
  settings.setValue(QStringLiteral("markdown/inlineMath"), true);
  for (bool strictMode : {false, true}) {
    settings.setValue(QStringLiteral("markdown/strictMode"), strictMode);
    const ParseResult result = parser.parseDocument(markdown, markdownParseOptions());
    require(result.root != nullptr, "parse should produce a root");
    require(countMathBlocks(*result.root) >= 1, "math should follow its own switch");
    require(countInlineType(*result.root, InlineType::Strikethrough) == (strictMode ? 0 : 1),
            "strikethrough should follow Strict Mode");
    require(childAt(*result.root->children().back(), 0).isTaskItem() == !strictMode,
            "task lists should follow Strict Mode");
  }
  settings.remove(QStringLiteral("markdown"));
}

void testMarkdownParseOptionsStrictModeDoesNotOverrideSwitches() {
  QSettings().setValue(QStringLiteral("markdown/strictMode"), true);
  QSettings().setValue(QStringLiteral("markdown/inlineMath"), true);
  QSettings().setValue(QStringLiteral("markdown/relaxedInlineMath"), false);
  QSettings().setValue(QStringLiteral("markdown/autoLink"), true);
  QSettings().setValue(QStringLiteral("markdown/subscript"), true);
  QSettings().setValue(QStringLiteral("markdown/highlight"), true);

  const ParseOptions opts = markdownParseOptions();
  require(opts.enableMath, "strict mode must NOT disable explicitly-enabled inline math");
  require(!opts.relaxedInlineMath, "relaxedInlineMath=false should flow through markdownParseOptions");
  require(opts.enableAutolink, "strict mode must NOT disable explicitly-enabled autolinks");
  require(opts.enableSubscript, "strict mode must NOT disable explicitly-enabled subscript");
  require(opts.enableHighlight, "strict mode must NOT disable explicitly-enabled highlight");

  // And with strictMode off, an explicit inlineMath=false is honored.
  QSettings().setValue(QStringLiteral("markdown/strictMode"), false);
  QSettings().setValue(QStringLiteral("markdown/inlineMath"), false);
  const ParseOptions off = markdownParseOptions();
  require(!off.enableMath, "inlineMath=false should disable math when strict mode is off");

  QSettings().remove(QStringLiteral("markdown")); // clean up isolated test settings
}

void testCjkPunctuationFollowsStrictMode() {
  const QString markdown = QStringLiteral("**粗体内容：**前面没有空格。\n\n"
                                          "___粗斜体。___続き\n\n"
                                          "打开http://127.0.0.1:3080。然后我又使用\n\n"
                                          "**English.**text");
  CmarkGfmParser parser;
  for (const bool strict : {false, true}) {
    QSettings().setValue(QStringLiteral("markdown/strictMode"), strict);
    QSettings().setValue(QStringLiteral("markdown/autoLink"), true);
    const auto parsed = parser.parseDocument(markdown, markdownParseOptions());
    require(parsed.root && parsed.root->children().size() == 4, "expected four independent paragraphs");
    require(countInlineType(childAt(*parsed.root, 0), InlineType::Strong) == (strict ? 0 : 1),
            "strict mode should control the CJK closing boundary");
    require(countInlineType(childAt(*parsed.root, 1), InlineType::Emphasis) == (strict ? 0 : 1),
            "strict mode should control the CJK boundary for nested underscore emphasis");
    const auto& link = childAt(*parsed.root, 2).inlines().at(1);
    require(link.type() == InlineType::Link, "auto-link preference should work in both modes");
    require(link.href() == (strict ? QStringLiteral("http://127.0.0.1:3080。然后我又使用")
                                   : QStringLiteral("http://127.0.0.1:3080")),
            "only default mode should end a bare URL at CJK sentence punctuation");
    require(countInlineType(childAt(*parsed.root, 3), InlineType::Strong) == 0,
            "punctuation before Latin prose should keep CommonMark behavior");
  }
  QSettings().setValue(QStringLiteral("markdown/strictMode"), false);
  QSettings().setValue(QStringLiteral("markdown/autoLink"), false);
  const auto noAutolinks = parser.parseDocument(markdown, markdownParseOptions());
  require(countInlineType(*noAutolinks.root, InlineType::Link) == 0,
          "the CJK boundary must respect the auto-link preference");
  QSettings().remove(QStringLiteral("markdown"));
}

// enableUnicodeRemap: Smart Dashes turns a typed `---` horizontal rule into a single em-dash char,
// which cmark no longer recognizes as a thematic break. The byte-length-preserving remap restores
// `---` for the parser only; source ranges still map onto the original em-dash text.
void testEnableUnicodeRemapParsesEmDashAsThematicBreak() {
  CmarkGfmParser parser;
  const QString markdown = QString::fromUtf8("\xe2\x80\x94\n"); // em-dash (smart-dash output for `---`)

  ParseOptions noRemap;
  ParseOptions withRemap;
  withRemap.enableUnicodeRemap = true;

  ParseResult offResult = parser.parseDocument(markdown, noRemap);
  ParseResult onResult = parser.parseDocument(markdown, withRemap);
  require(offResult.root != nullptr, "parse without remap should produce a root");
  require(onResult.root != nullptr, "parse with remap should produce a root");
  require(countBlocks(*offResult.root, BlockType::ThematicBreak) == 0,
          "a lone em-dash line should NOT be a thematic break without remap");
  require(countBlocks(*onResult.root, BlockType::ThematicBreak) >= 1,
          "a lone em-dash line should parse as a thematic break with remap enabled");
}

int main(int argc, char** argv) {
  QCoreApplication::setOrganizationName(QStringLiteral("MuffinTest"));
  QCoreApplication::setApplicationName(QStringLiteral("MarkdownParseOptionsTest"));
  QCoreApplication app(argc, argv);
  const QTemporaryDir settingsDir;
  require(settingsDir.isValid(), "could not create temporary test settings directory");
  QSettings::setDefaultFormat(QSettings::IniFormat);
  QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir.path());
#define RUN_TEST(test) runTest(#test, test)
  RUN_TEST(testParseOptionsEquality);
  RUN_TEST(testEnableMathGatesMathBlockParsing);
  RUN_TEST(testSetParseOptionsReparsesOnlyOnChange);
  RUN_TEST(testPipeTablesFollowTheirOwnSetting);
  RUN_TEST(testStrictModeGatesStrikethroughAndTaskLists);
  RUN_TEST(testMarkdownParseOptionsStrictModeDoesNotOverrideSwitches);
  RUN_TEST(testCjkPunctuationFollowsStrictMode);
  RUN_TEST(testEnableUnicodeRemapParsesEmDashAsThematicBreak);
#undef RUN_TEST
  return 0;
}
