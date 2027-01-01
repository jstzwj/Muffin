#pragma once

#include <QDateTime>
#include <QMetaType>
#include <QString>
#include <QVector>

namespace muffin {

class DocumentSession;

// Crash-recovery snapshots for unsaved documents. The active document's markdown
// text (plus its source path) is written to a per-application drafts directory
// on a debounce timer; on the next launch pending snapshots are offered for
// restoration. The raw-text API handles data I/O;
// snapshotSession additionally enforces the live document lifecycle.
class DraftRecovery {
public:
  struct PendingDraft {
    QString key;          // stable per-document id (legacy drafts may use a path hash or "untitled")
    QString sourcePath;   // original file path; empty for untitled documents
    qint64 timestamp = 0; // msecs since epoch of the last snapshot
    qsizetype charCount = 0;
    bool atomicSnapshot = false;
    QDateTime sourceModified;
    qint64 sourceSize = -1;

    bool matchesSource(const QDateTime& modified, qint64 size) const {
      return sourceModified.isValid() && sourceModified == modified && sourceSize >= 0 && sourceSize == size;
    }
  };

  // Production leaves `directory` empty to use ApplicationPaths::dataDirectory()/drafts; tests pass
  // a temp dir.
  explicit DraftRecovery(QString directory = QString());

  // Create a filesystem-safe identity for one logical document instance. The
  // identity is independent of sourcePath so several untitled windows (or two
  // windows editing the same file) never overwrite each other's recovery data.
  static QString createDraftKey();

  // Write the latest state, including an intentionally emptied document.
  // Metadata and content are committed atomically in one snapshot file.
  bool snapshot(const QString& markdownText, const QString& sourceFilePath, const QString& draftKey = QString(),
                const QDateTime& sourceModified = {}, qint64 sourceSize = -1);

  // Snapshot only a stable dirty document. During async open, its path and buffer
  // temporarily refer to different files; never persist that transitional state.
  bool snapshotSession(const DocumentSession& session, const QString& draftKey);

  // Remove the snapshot for this source path (called after a successful save).
  void markClean(const QString& sourceFilePath, const QString& draftKey = QString());

  QVector<PendingDraft> pendingDrafts() const;
  // Empty content is valid. The optional flag distinguishes it from a read failure.
  QString loadDraft(const PendingDraft& draft, bool* ok = nullptr) const;
  void discard(const PendingDraft& draft);
  // Drop only legacy metadata without content. Orphaned content is recoverable
  // as an untitled document. A draft is retained even when its source file was
  // moved or deleted: that is recoverable user data, restored as untitled.
  void pruneOrphaned();

private:
  QString keyFor(const QString& sourceFilePath, const QString& draftKey) const;
  QString draftPath(const QString& key) const;
  QString metaPath(const QString& key) const;
  QString snapshotPath(const QString& key) const;

  QString directory_;
};

} // namespace muffin

Q_DECLARE_METATYPE(muffin::DraftRecovery::PendingDraft)
