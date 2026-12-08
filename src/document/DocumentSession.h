#pragma once

#include "document/MarkdownDocument.h"
#include "document/TopLevelRangeChange.h"
#include "document/SourceTextChange.h"
#include "edit/UndoStack.h"
#include "Export.h"
#include "io/TextFileFormat.h"
#include "parser/CmarkGfmParser.h"

#include <QDateTime>
#include <QFileSystemWatcher>
#include <QFutureWatcher>
#include <QObject>
#include <QString>
#include <QVector>

#include <memory>
#include <utility>
#include <atomic>
#include <functional>

namespace muffin {

struct LocalEditNodeHint {
  NodeId nodeId;
  qsizetype targetSourceOffset = -1;
  BlockType type = BlockType::Unknown;
};

struct PendingMarkerEdit {
  bool deferThematicBreak = false;
  // Undo and redo supply the marker offsets in the target document.
  const QVector<qsizetype>* restoreOffsets = nullptr;
};

// Outcome of a text edit: applyTextEdit and the block-snapshot edits below.
enum class TextEditResult {
  Rejected,       // nothing changed: editing is locked, or the range is invalid
  AppliedLocally, // only the touched top-level blocks were re-parsed
  Reparsed,       // the parser could not take the slice; the whole document was re-parsed
};

class MUFFIN_CORE_EXPORT DocumentSession final : public QObject {
  Q_OBJECT

public:
  explicit DocumentSession(QObject* parent = nullptr);

  MarkdownDocument& document();
  const MarkdownDocument& document() const;
  UndoStack& undoStack() { return undoStack_; }
  const UndoStack& undoStack() const { return undoStack_; }
  // Called only after the atomic disk write succeeds. Normalization is a
  // document edit, preserving history and source positions rather than loading
  // a new document. The resulting history position becomes the save point.
  void acceptSavedText(const QString& text);
  using BatchCancellation = std::shared_ptr<std::atomic_bool>;
  // The live document remains editable during preparation. Any intervening edit,
  // reload, option change or lock invalidates the pending generation.
  void applyBatchAsync(PieceTable target, QString label, qsizetype beforeAnchor, qsizetype beforeCursor,
                       qsizetype afterAnchor, qsizetype afterCursor, ViewportPosition beforeViewport = {},
                       ViewportPosition afterViewport = {}, SourceTextChange sourceChange = {});
  bool replayBatchAsync(bool undo);
  void cancelBatch();
  bool isBatchPending() const { return bool(batchCancellation_); }
  bool lastChangeWasBatch() const { return lastChangeWasBatch_; }

  QString filePath() const;
  QString displayName() const;
  // Zero-copy view of the document's piece-table text (delegates to MarkdownDocument). Callers that
  // need a contiguous QString call .toString(); most read size/mid/at directly. See MarkdownDocument.
  const PieceTable& markdownText() const { return document_.markdownText(); }
  qint64 lastParseElapsedMs() const;
  // Opt-in diagnostics for full parses only. Local edit slices stay on the zero-overhead path.
  void setFullParsePerformanceMetricsEnabled(bool enabled);
  const ParsePerformanceMetrics& lastFullParsePerformanceMetrics() const;
  bool lastParseWasLocalEdit() const;
  bool lastLocalEditChangedTopLevelStructure() const;
  TopLevelRangeChange lastLocalTopLevelRangeChange() const;
  const QVector<qsizetype>& pendingMarkerOffsets() const { return pendingMarkerOffsets_; }
  // True while an async open parse (openDocumentAsync) is in flight on the worker thread. document_
  // holds the stale pre-open text during this window, so callers MUST treat the document as
  // read-only: applyTextEdit rejects edits and InputController drops keystrokes, so a stray edit
  // can't land on the stale text and supersede (discard) the worker's parsed result for the open.
  bool isAsyncParseInProgress() const;
  // Opening also includes waiting for user confirmation, before any file content is read.
  // Use this to gate editing/saving for the complete open transaction.
  bool isOpenInProgress() const;
  void setOpenConfirmationPending(bool pending);

  // External-modification detection: snapshot the on-disk mtime+size so a later save can detect
  // drift (git pull, sync client, another editor) and the QFileSystemWatcher can prompt proactively.
  // Recorded by FileController after open/save/saveAs/moveTo; cleared on newDocument/setFilePath.
  void recordFileBaseline();
  bool hasFileBaseline() const { return baselineSize_ >= 0; }
  QDateTime fileBaselineMtime() const { return baselineMtime_; }
  qint64 fileBaselineSize() const { return baselineSize_; }
  const TextFileFormat& fileFormat() const { return fileFormat_; }
  void setFileFormat(TextFileFormat format) { fileFormat_ = std::move(format); }

  // RAII: suppresses externalFileChanged across FileController's own write. The fileChanged signal
  // from QSaveFile::commit races the synchronous recordFileBaseline; this guard (plus the baseline
  // re-stat in onFileChanged) closes the self-trigger false-fire.
  class SelfWriteGuard {
  public:
    explicit SelfWriteGuard(DocumentSession& s) : session_(s) { session_.suppressExternalChange_ = true; }
    ~SelfWriteGuard() { session_.suppressExternalChange_ = false; }
    Q_DISABLE_COPY(SelfWriteGuard)
  private:
    DocumentSession& session_;
  };

  void newDocument();
  void setFilePath(QString path);
  // A second editor for the same buffer must retain its encoding and original
  // on-disk baseline, including an external change that has not been reloaded.
  void copyFileStateFrom(const DocumentSession& other);
  // Replace the logical document, retiring consumers' old history and selection first.
  void replaceDocument(QString text);
  void setMarkdownText(QString text, bool modified);
  // Asynchronous full-parse entry used by FileController::open: prepares the AST,
  // shared source slices, relative coordinates and text index on a worker, then
  // installs the result and emits signals on the GUI thread. Other entry points stay
  // synchronous. Supersession: any newer parse or local edit bumps parseGeneration_, so a stale
  // worker's result is discarded.
  void openDocumentAsync(QString text);
  void updateFromEditor(QString text);
  // Applies new parse options. When they differ from the current ones the document is re-parsed
  // (full path: parseAndStore sets lastParseWasLocalEdit_=false, so the rendered view rebuilds via
  // the `parsed` signal). No-op (no re-parse) when unchanged, so callers can invoke unconditionally.
  void setParseOptions(ParseOptions options);
  const ParseOptions& parseOptions() const { return parseOptions_; }
  // Replaces the whole document text and re-parses it, as if the text had been opened.
  // False means the edit was rejected; callers must not advance selection or undo history.
  bool applyMarkdownText(QString text, QVector<qsizetype> demoteAtOffsets = {});
  // 锁定编辑 / locked editing: reject every incremental user edit (typing, IME commit, paste,
  // drag, format/paragraph/table commands, undo) while open/parse/save flows keep working.
  // Set by MainWindow's edit.lock_editing command.
  void setEditingReadOnly(bool readOnly);
  bool editingReadOnly() const { return editingReadOnly_; }
  bool isEditingAllowed() const { return !editingReadOnly_ && !isOpenInProgress() && !presentationBusy_; }
  void setPresentationBusy(bool busy) {
    if (std::exchange(presentationBusy_, busy) != busy)
      emit editingAvailabilityChanged(isEditingAllowed());
  }
  // Replaces [sourceStart, sourceStart + removedLength) of the Markdown text: as a local slice
  // while the parser can re-parse just the touched top-level blocks, otherwise by re-parsing the
  // whole document. Every edit of an open document comes in here, so an edit the slice parser
  // cannot take is still applied rather than left to the caller. `nodeHints` name the blocks the
  // edit is about and let the slice parser keep their ids.
  TextEditResult applyTextEdit(qsizetype sourceStart, qsizetype removedLength, QString insertedText,
                               QVector<LocalEditNodeHint> nodeHints = {}, PendingMarkerEdit markers = {});
  // The same edit for a block changed in place: its source is replaced by the serialized snapshot.
  TextEditResult applyTableSnapshot(NodeId tableId, int tableIndex, const MarkdownNode& tableSnapshot);
  TextEditResult applyNodeSnapshot(NodeId nodeId, BlockType nodeType, int nodeIndex, const MarkdownNode& nodeSnapshot);
  TextEditResult applyInsertedNode(NodeId nodeId, BlockType nodeType, qsizetype sourceStart,
                                   qsizetype targetSourceOffset, qsizetype removedLength, QString insertedText);

signals:
  // Emitted once for a successful text commit, before parsed/layout consumers.
  // Failed edits and superseded workers never publish a position mapping.
  void sourceTextChanged(const muffin::SourceTextChange& change);
  void documentAboutToBeReplaced();
  void documentTextChanged(QString text);
  void documentLocallyEdited(qsizetype start, qsizetype removedLength, QString insertedText);
  void filePathChanged(QString path);
  void parsed(qint64 elapsedMs);
  void parseBusy(bool busy); // true while an async open parse is in flight (view shows a loading state)
  void editingAvailabilityChanged(bool editable);
  void modifiedChanged(bool modified);
  void externalFileChanged(); // the file changed on disk vs. our last known baseline
  void savedTextNormalized();
  void batchEditFinished(bool committed);
  void batchEditStarted();
  void batchSelectionRestored(qsizetype anchor, qsizetype cursor);
  void batchViewportRestored(ViewportPosition position);

private slots:
  void onFileChanged(); // QFileSystemWatcher::fileChanged → drift check → externalFileChanged

private:
  struct LocalParseInput;
  std::shared_ptr<LocalParseInput> batchLocalInput(const TextDelta& delta) const;
  void prepareBatch(std::shared_ptr<BatchTextCommand> command, QString label, int historyDirection,
                    std::shared_ptr<LocalParseInput> local = {}, bool allowLocal = true);
  BatchCancellation batchCancellation_;
  bool lastChangeWasBatch_ = false;
  bool presentationBusy_ = false;
  void refreshFileWatch();
  void parseAndStore(QString text, bool modified, QVector<qsizetype> demoteAtOffsets = {}, bool async = false);
  // GUI-thread completion of an async parseAndStore (async=true). Discards the result if superseded.
  struct AsyncParseResult;
  static std::shared_ptr<AsyncParseResult> prepareParse(PieceTable text, ParseOptions options,
                                                        QVector<qsizetype> markers, bool metrics,
                                                        BatchCancellation cancel = {});
  void finishAsyncParse(QFutureWatcher<std::shared_ptr<AsyncParseResult>>* watcher, quint64 generation);
  bool tryApplyTopLevelLocalEdit(qsizetype sourceStart, qsizetype sourceEnd, const QString& replacementText,
                                 bool modified, const QVector<LocalEditNodeHint>& nodeHints,
                                 std::shared_ptr<LocalParseInput> prepared = {}, PendingMarkerEdit markers = {});

  MarkdownDocument document_;
  UndoStack undoStack_;
  CmarkGfmParser parser_;
  ParseOptions parseOptions_;
  QString filePath_;
  TextFileFormat fileFormat_;
  qint64 lastParseElapsedMs_ = 0;
  bool fullParsePerformanceMetricsEnabled_ = false;
  ParsePerformanceMetrics lastFullParsePerformanceMetrics_;
  bool lastParseWasLocalEdit_ = false;
  bool lastLocalEditChangedTopLevelStructure_ = false;
  TopLevelRangeChange lastLocalTopLevelRangeChange_;
  // Async open-parse state. Only the FileController::open path passes async=true; everything else
  // runs the synchronous code path unchanged.
  // Covers the complete async-open transaction, including the interval after the worker finishes
  // but before its queued `finished` slot commits pendingText_ on the GUI thread. QFutureWatcher's
  // isRunning() does not cover that interval, so it cannot safely gate editing or saving.
  bool asyncParsePending_ = false;
  bool openConfirmationPending_ = false;
  bool editingReadOnly_ = false; // 锁定编辑: incremental edits rejected
  quint64 parseGeneration_ = 0;  // bumped on every parseAndStore + local edit; supersedes in-flight workers
  QString pendingText_;          // text held for the GUI-thread finish step
  bool pendingModified_ = false;
  QVector<qsizetype> pendingDemoteAtOffsets_;
  QVector<qsizetype> pendingMarkerOffsets_;

  // External-modification detection. The watcher tracks filePath_; the baseline is the mtime+size
  // at open/last-save. suppressExternalChange_ is set by SelfWriteGuard during our own writes.
  QDateTime baselineMtime_;
  qint64 baselineSize_ = -1;
  QFileSystemWatcher* fileWatcher_ = nullptr;
  bool suppressExternalChange_ = false;
  QDateTime lastNotifiedMtime_;
  qint64 lastNotifiedSize_ = -2;
};

} // namespace muffin
