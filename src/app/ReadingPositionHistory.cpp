#include "app/ReadingPositionHistory.h"
#include "app/DocumentTab.h"
#include "app/WorkspaceFiles.h"
#include "editor/EditorView.h"
#include "editor/SourceEditorWidget.h"

#include <QCryptographicHash>
#include <QSettings>

#include <cmath>

namespace {

constexpr int kMaxEntries = 128;
const QString kHistory = QStringLiteral("readingPositions/v1");

QByteArray fileKey(const muffin::DocumentSession& session) {
  // Avoid retaining a second list of filenames when Open Recent is disabled.
  const auto path = muffin::WorkspaceFileIndex::pathKey(session.filePath());
  return QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Sha256);
}

bool atOrigin(const muffin::ViewportPosition& position) {
  return position.atStart && position.horizontal == 0;
}

} // namespace

namespace muffin {

QVariantMap viewportState(const ViewportPosition& position) {
  return {{QStringLiteral("source"), qlonglong(position.sourceOffset)},
          {QStringLiteral("screenY"), position.screenOffset},
          {QStringLiteral("horizontal"), position.horizontal},
          {QStringLiteral("text"), position.textAnchor},
          {QStringLiteral("start"), position.atStart}};
}

ViewportPosition viewportPosition(const QVariantMap& state) {
  ViewportPosition position;
  position.sourceOffset = state.value(QStringLiteral("source"), -1).toLongLong();
  const auto y = state.value(QStringLiteral("screenY")).toDouble();
  position.screenOffset = std::isfinite(y) ? qBound(-1000000.0, y, 1000000.0) : 0;
  position.horizontal = qMax(0, state.value(QStringLiteral("horizontal")).toInt());
  position.textAnchor = state.value(QStringLiteral("text")).toBool();
  position.atStart = state.value(QStringLiteral("start")).toBool();
  return position;
}

void ReadingPositionHistory::setEnabled(bool enabled) {
  QSettings settings;
  settings.setValue(QLatin1String(kEnabled), enabled);
  if (!enabled)
    settings.remove(kHistory);
}

void ReadingPositionHistory::save(const QList<DocumentTab*>& documents) {
  QSettings settings;
  if (!settings.value(QLatin1String(kEnabled), true).toBool())
    return;
  auto history = settings.value(kHistory).toList();
  bool changed = false;
  for (auto* document : documents) {
    const auto& session = document->session;
    // A hidden tab may still be waiting for its first layout. Its current
    // scrollbars cannot supersede a previously recorded reading position.
    if (session.filePath().isEmpty() || !session.hasFileBaseline() || session.isOpenInProgress() ||
        session.document().isModified() || document->pendingViewState || document->pendingImportCopy ||
        (document->hasRenderPane() && document->renderView->isLayoutPending()))
      continue;

    const auto position =
        document->hasSourcePane() ? document->editor->viewportPosition() : document->renderView->viewportPosition();
    if (position.sourceOffset < 0)
      continue;
    const auto key = fileKey(session);
    changed |= history.removeIf([&](const QVariant& item) {
      return item.toMap().value(QStringLiteral("file")).toByteArray() == key;
    }) > 0;
    const bool independentPreview =
        document->viewMode() == DocumentViewMode::Split && !document->synchronizedScrolling();
    const auto preview = independentPreview ? document->renderView->viewportPosition() : position;
    if (atOrigin(position) && atOrigin(preview))
      continue;

    QVariantMap view{{QStringLiteral("viewport"), viewportState(position)}};
    if (independentPreview)
      view.insert(QStringLiteral("previewViewport"), viewportState(preview));
    history.prepend(QVariantMap{{QStringLiteral("file"), key},
                                {QStringLiteral("size"), session.fileBaselineSize()},
                                {QStringLiteral("mtime"), session.fileBaselineMtime().toMSecsSinceEpoch()},
                                {QStringLiteral("view"), view}});
    changed = true;
  }
  if (changed)
    settings.setValue(kHistory, history.mid(0, kMaxEntries));
}

QVariantMap ReadingPositionHistory::lookup(const DocumentSession& session) {
  QSettings settings;
  if (session.filePath().isEmpty() || !session.hasFileBaseline() ||
      !settings.value(QLatin1String(kEnabled), true).toBool())
    return {};
  const auto history = settings.value(kHistory).toList();
  const auto key = fileKey(session);
  for (const auto& item : history) {
    const auto entry = item.toMap();
    if (entry.value(QStringLiteral("file")).toByteArray() != key)
      continue;
    // A source offset is meaningful only for the file revision we read.
    if (entry.value(QStringLiteral("size"), -1).toLongLong() != session.fileBaselineSize() ||
        entry.value(QStringLiteral("mtime")).toLongLong() != session.fileBaselineMtime().toMSecsSinceEpoch())
      return {};
    return entry.value(QStringLiteral("view")).toMap();
  }
  return {};
}

} // namespace muffin
