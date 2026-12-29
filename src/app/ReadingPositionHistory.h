#pragma once

#include "document/ViewportPosition.h"

#include <QVariantMap>

namespace muffin {

class DocumentSession;
class DocumentTab;

// Sessions and per-file history use the same layout-independent anchor.
QVariantMap viewportState(const ViewportPosition& position);
ViewportPosition viewportPosition(const QVariantMap& state);

namespace ReadingPositionHistory {
inline constexpr auto kEnabled = "files/rememberReadingPosition";
void setEnabled(bool enabled);
void save(const QList<DocumentTab*>& documents);
QVariantMap lookup(const DocumentSession& session);
} // namespace ReadingPositionHistory

} // namespace muffin
