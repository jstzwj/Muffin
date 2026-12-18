#include "app/OutlineModel.h"
#include "document/DocumentSession.h"

#include <QCoreApplication>
#include <QString>

#include <cstdio>
#include <cstdlib>

using namespace muffin;

namespace {

void require(bool condition, const char* message) {
  if (!condition) {
    std::fprintf(stderr, "%s\n", message);
    std::exit(1);
  }
}

QVector<OutlineEntry> sampleEntries() {
  return {
      {QStringLiteral("Root"), 1, NodeId::create(), SourceRange{}, -1},
      {QStringLiteral("Child"), 2, NodeId::create(), SourceRange{}, 0},
      {QStringLiteral("Grandchild"), 3, NodeId::create(), SourceRange{}, 1},
      {QStringLiteral("Second root"), 1, NodeId::create(), SourceRange{}, -1},
  };
}

void testFlatModel() {
  OutlineModel model;
  model.setEntries(sampleEntries());
  require(model.rowCount() == 4, "flat outline should expose every heading at root");
  const QModelIndex child = model.index(1, 0);
  require(child.isValid(), "flat child index missing");
  require(!model.parent(child).isValid(), "flat outline entries must not have model parents");
  require(model.data(child).toString().endsWith(QStringLiteral("Child")), "flat title mismatch");
  require(model.data(child).toString() != QStringLiteral("Child"), "flat child should include indentation");
  require(model.entry(child) && model.entry(child)->parentIndex == 0, "entry lookup lost source hierarchy");
}

void testFoldableModel() {
  OutlineModel model;
  model.setFoldable(true);
  model.setEntries(sampleEntries());
  require(model.rowCount() == 2, "foldable outline should expose two roots");
  const QModelIndex root = model.index(0, 0);
  require(model.rowCount(root) == 1, "root should have one child");
  const QModelIndex child = model.index(0, 0, root);
  require(model.data(child).toString() == QStringLiteral("Child"), "foldable title must not be padded");
  require(model.parent(child) == root, "child parent mismatch");
  const QModelIndex grandchild = model.index(0, 0, child);
  require(model.parent(grandchild) == child, "grandchild parent mismatch");
  model.clear();
  require(model.isEmpty() && model.rowCount() == 0, "clear should release all outline rows");
}

void testFoldableOutlineWithSkippedLevels() {
  DocumentSession session;
  session.setMarkdownText(QStringLiteral("### First\n\nBody\n\n### Second\n\nBody\n\n"
                                         "# Group\n\n### A\n\n#### Child\n\n### B\n"),
                          false);
  OutlineModel model;
  model.setFoldable(true);
  model.setEntries(session.document().outline());

  require(model.rowCount() == 3, "both opening H3s and the following H1 should be roots");
  require(!model.hasChildren(model.index(0, 0)), "the first H3 must not get a fold arrow for its sibling");
  const QModelIndex group = model.index(2, 0);
  require(model.rowCount(group) == 2, "both H3s should be immediate children of H1");
  const QModelIndex first = model.index(0, 0, group);
  const QModelIndex second = model.index(1, 0, group);
  require(first.parent() == group && second.parent() == group, "skipping H2 must not change sibling parents");
  require(model.rowCount(first) == 1 && model.index(0, 0, first).data() == QStringLiteral("Child"),
          "only the H4 should fold under the first H3");
  require(!model.hasChildren(second) && second.data() == QStringLiteral("B"), "the second H3 should remain a leaf");
}

} // namespace

int main(int argc, char** argv) {
  QCoreApplication app(argc, argv);
  testFlatModel();
  testFoldableModel();
  testFoldableOutlineWithSkippedLevels();
  return 0;
}
