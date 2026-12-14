#pragma once

#include "document/MarkdownDocument.h"
#include "document/OutlineBuilder.h"
#include "document/TopLevelRangeChange.h"
#include "editor/CursorPosition.h"
#include "render/BlockLayout.h"
#include "render/BlockLayoutBuilder.h"
#include "render/LayoutPositionIndex.h"
#include "document/CooperativeTask.h"
#include "theme/RenderTheme.h"

#include <QHash>
#include <QPair>
#include <QRectF>
#include <QVector>

#include <memory>
#include <vector>

namespace muffin {
namespace diag {
struct MemoryAccounting;
}

class CodeFenceScrollController;
namespace mermaid::editor {
class MermaidRenderCache;
}

class DocumentLayout {
  friend struct diag::MemoryAccounting;

public:
  // Eager (default) builds every block's full detail up front — today's behavior, used by
  // tests and print. Lazy builds only cheap estimated heights up front and promotes blocks to
  // full detail on demand (ensureBuilt) as they scroll into view.
  enum class BuildPolicy { Eager, Lazy };
  enum class BlockUpdateReason { Content, Selection, Representation };
  std::optional<PseudoElementRule> documentPseudo(const RenderTheme& theme, const QString& pseudo) const {
    return document_ ? theme.pseudoForNode(document_->root(), pseudo) : std::nullopt;
  }

  struct BlockRebuildResult {
    bool rebuilt = false;
    NodeId blockId;
    QRectF oldRect;
    QRectF newRect;
    QRectF shiftedRect;
    qreal heightDelta = 0;
  };

  struct RangeRebuildResult {
    bool rebuilt = false;
    qsizetype first = -1;
    qsizetype oldCount = 0;
    qsizetype newCount = 0;
    QRectF oldRect;
    QRectF newRect;
    QRectF shiftedRect;
    qreal heightDelta = 0;
  };

  // One entry per top-level document child. Always present; detail is null until the slot
  // is promoted (built). top/height are estimated until measured==true.
  struct BlockSlot {
    NodeId nodeId;
    BlockType type = BlockType::Unknown;
    qreal top = 0.0;
    qreal height = 0.0;
    LayoutPositionToken* positionToken = nullptr;
    // Amount from positionIndex_ already reflected in detail's absolute geometry.
    // The slot itself keeps an unshifted base top; suffix shifts stay lazy until the
    // block is painted, hit-tested, or otherwise exposed.
    qreal detailShift = 0.0;
    qreal detailLeft = 0.0;
    // Viewport changes invalidate measurements, not document identity/order.
    quint64 viewportGeneration = 0;
    bool measured = false;
    std::unique_ptr<BlockLayout> detail;
  };
  struct FormattingReuseStats {
    qsizetype reusedBlocks = 0, builtBlocks = 0;
    quint64 measurementHits = 0, measurementMisses = 0;
    qsizetype reusedLayouts = 0, builtLayouts = 0, reusedContexts = 0, solvedContexts = 0;
  };
  const FormattingReuseStats& formattingReuseStats() const { return formattingReuseStats_; }
  struct ResourceRefreshResult {
    bool needsRebuild = false;
    qsizetype updatedBlocks = 0;
    bool geometryChanged = false;
    QRectF dirty;
  };
  ResourceRefreshResult refreshResources(const RenderTheme& theme, SelectionRange selection = {},
                                         bool deferRebuild = false);
  bool resourceRefreshRequiresRebuild() const;
  void invalidateRenderState() { builder_.invalidateRenderState(); }

  void rebuild(const MarkdownDocument& document, const RenderTheme& theme, qreal viewportWidth,
               QString documentPath = {});
  void rebuild(const MarkdownDocument& document, const RenderTheme& theme, qreal viewportWidth,
               SelectionRange selection, QString documentPath = {});
  void rebuild(const MarkdownDocument& document, const RenderTheme& theme, qreal viewportWidth,
               SelectionRange selection, QString documentPath, BuildPolicy policy);
  CooperativeTask rebuildSteps(const MarkdownDocument& document, const RenderTheme& theme, qreal viewportWidth,
                               SelectionRange selection, QString documentPath, BuildPolicy policy);
  bool releaseDetails(int budgetMs = 4);
  void setEditingHtmlBlock(NodeId id);
  // Per-code-fence horizontal scroll state; forwarded to the builder (writes longest-line width)
  // and to BlockLayout hit-test (reads the offset). Owned by EditorController.
  void setCodeFenceScroll(CodeFenceScrollController* controller);
  // Mermaid render cache (milestone I). Forwarded to the builder each pass.
  // syncMode = true for export/print (render synchronously); false for the editor.
  void setMermaidRenderCache(mermaid::editor::MermaidRenderCache* cache);
  void setMermaidSyncMode(bool sync);
  // Forward the active IME composition to the builder (spliced into the caret block's inline layout).
  void setPreedit(QString text, QVector<QTextLayout::FormatRange> formats, int cursor);
  CodeFenceScrollController* codeFenceScroll() const;
  bool relayoutForViewportWidth(const RenderTheme& theme, qreal viewportWidth, bool stylesChanged = false);
  // Re-estimate offscreen heights in bounded idle slices after a viewport change.
  // Visible blocks are measured immediately by ensureBuilt; indices stay intact.
  bool hasPendingViewportEstimates() const;
  void refreshViewportEstimates(const RenderTheme& theme, int maxBlocks = 256, int budgetMs = 4);
  BlockRebuildResult rebuildBlock(NodeId blockId, const MarkdownDocument& document, const RenderTheme& theme,
                                  SelectionRange selection, BlockUpdateReason reason = BlockUpdateReason::Content);
  RangeRebuildResult rebuildTopLevelRange(TopLevelRangeChange range, const MarkdownDocument& document,
                                          const RenderTheme& theme, SelectionRange selection);
  bool supportsLocalRangeRebuild(TopLevelRangeChange range, const MarkdownDocument& document) const;
  CooperativeTask ensureBuiltSteps(qsizetype first, qsizetype last, const RenderTheme& theme);

  qreal pageLeft() const;  // content left
  qreal pageWidth() const; // content width
  qreal pageOuterLeft() const;
  qreal pageOuterWidth() const;
  QRectF pageRect(const RenderTheme& theme, qreal viewportHeight = 0) const;
  qreal totalHeight() const;
  BuildPolicy buildPolicy() const;

  // Slot access (work for both policies; promote-on-demand where detail is needed).
  qsizetype slotCount() const;
  qreal slotTop(qsizetype index) const;
  qreal slotHeight(qsizetype index) const;
  NodeId slotNodeId(qsizetype index) const;
  qsizetype topLevelIndexFor(NodeId id) const; // slot index of the top-level block owning id, or -1
  // NodeId of the footnote-definition block whose label matches, or invalid. Footnote
  // references encode their target as a `#fn:<label>` href; this resolves the label
  // back to a scrollable block (footnote defs are few, so a document-tree scan is fine).
  NodeId footnoteDefinitionIdForLabel(const QString& label) const;
  CursorPosition footnoteReferenceForLabel(const QString& label, const CursorPosition& origin = {}) const;
  // Inclusive [first,last] slot range whose vertical extent overlaps [yTop,yBottom]; returns
  // {-1,-1} when nothing overlaps (e.g. empty document).
  QPair<qsizetype, qsizetype> slotRangeOverlappingY(qreal yTop, qreal yBottom) const;
  void ensureBuilt(qsizetype first, qsizetype last,
                   const RenderTheme& theme); // promote null-detail slots in [first,last]
  // Idle-only prefetch. Atomic blocks may exceed the time budget; never starts
  // more than maxBlocks promotions. Returns true when this range is complete.
  bool prefetch(qsizetype first, qsizetype last, const RenderTheme& theme, int maxBlocks = 2, int budgetMs = 4);
  qsizetype trimDetails(qsizetype first, qsizetype last, const RenderTheme& theme,
                        const QVector<NodeId>& protectedIds = {}, qsizetype maxBlocks = 64);
  qsizetype residentDetailCount() const;
  void buildAll(const RenderTheme& theme);     // promote every slot (print)
  QVector<NodeId> promotedTopLevelIds() const; // slots currently holding full detail (spell-overlay refresh)

  // Geometry for the always-present virtual trailing empty paragraph below the
  // last block. The caret on this line is the click target for "append a new
  // paragraph"; typing materializes it. Shared by hit-test and cursor rebuild so
  // the trailing caret stays consistent across layout rebuilds.
  static QRectF trailingParagraphCursorRect(const BlockLayout& lastBlock, const RenderTheme& theme, qreal pageLeft);
  static qreal trailingSpaceForVirtualParagraph(const RenderTheme& theme);

  QVector<const BlockLayout*> promotedBlocks() const; // promoted slot details, in order
  QVector<const BlockLayout*> visibleBlocks(QRectF documentViewport, const RenderTheme& theme);
  const BlockLayout* block(NodeId id, const RenderTheme& theme); // promotes on demand
  const BlockLayout* block(NodeId id) const; // convenience: already-built block, no promotion (tests / read-only UI)
  const BlockLayout* blockIfPromoted(NodeId id) const; // no promotion; may be null
  NodeId topLevelBlockIdFor(NodeId id) const;
  const BlockLayout* blockAt(QPointF documentPos, const RenderTheme& theme);
  HitTestResult hitTest(QPointF documentPos, const RenderTheme& theme);

private:
  // A lazy document retains encountered images even while their block detail
  // is demoted. Reflow/scrolling must not turn a loaded remote image into a download.
  QHash<QString, std::shared_ptr<void>> imageResources_;
  QRectF refreshDependentStyles(const MarkdownDocument& document, const RenderTheme& theme, SelectionRange selection);
  bool refreshingStyles_ = false;
  bool resourceOnlyUpdate_ = false;
  bool stylesPrepared_ = false;
  quint64 styleDocumentRevision_ = 0;
  bool formattingRoot_ = false;
  bool incrementalFormatting_ = false;
  QSet<NodeId> formattingDirty_;
  FormattingReuseStats formattingReuseStats_;
  qreal formattingHeight_ = 0;
  const MarkdownNode* topLevelBlockFor(NodeId id, const MarkdownDocument& document) const;
  void indexLayoutBlock(const BlockLayout& block);
  void removeLayoutIndexFor(const BlockLayout& block);
  void buildNestedIndex(const MarkdownDocument& document);
  void collectNestedToTopLevel(const MarkdownNode& node, NodeId topLevelId);
  CooperativeTask collectNestedSteps(const MarkdownNode& node, NodeId topLevelId);
  void removeNestedIndexForTopLevel(NodeId topLevelId);
  // Walk the AST in document order and resolve each heading's ::before counter()
  // content (e.g. `counter(h1) ". "` → "1. ") against a live counter state machine,
  // storing the result keyed by NodeId. No-op for themes without heading counters.
  void recomputeHeadingCounters(const MarkdownDocument& document, const RenderTheme& theme);
  qreal slotShift(qsizetype index) const;
  // Synchronize retained geometry and its absolute source coordinate frame.
  void ensureSlotDetailPosition(qsizetype index) const;
  // True while every slot still renders the block that the document's render topology gives it.
  bool slotsFollowTopology(const MarkdownDocument& document) const;
  // Rebuild everything for an update the slots cannot take in place, and build again the blocks that
  // were built.
  void rebuildKeepingBuiltBlocks(const MarkdownDocument& document, const RenderTheme& theme, SelectionRange selection);

  // A changed range of a document that renders through containers, in the slots of the topology
  // the theme derives from the edited document: the slots are compared with it, and only what
  // differs, or holds the change, is laid out again. False asks for everything to be rebuilt.
  bool rebuildBorrowedRange(TopLevelRangeChange range, std::shared_ptr<const MarkdownFlow> flow,
                            const MarkdownDocument& document, const RenderTheme& theme, SelectionRange selection,
                            RangeRebuildResult& result);
  void configureBuilder(SelectionRange selection, bool reuseFormatting = false);
  void promoteSlot(qsizetype index, const RenderTheme& theme);
  CooperativeTask promoteSlotSteps(qsizetype index, const RenderTheme& theme);
  void shiftSuffixFrom(qsizetype index, qreal delta);
  void recomputeTotalHeight(const RenderTheme& theme);
  qsizetype slotIndexAtY(qreal y) const; // first slot whose top+height > y

  const MarkdownDocument* document_ = nullptr;
  std::shared_ptr<const MarkdownFlow> flow_;
  QString documentPath_;
  NodeId editingHtmlBlockId_;
  CodeFenceScrollController* codeFenceScroll_ = nullptr;
  mermaid::editor::MermaidRenderCache* mermaidCache_ = nullptr;
  bool mermaidSyncMode_ = false;
  SelectionRange selection_;
  QString preeditText_;
  QVector<QTextLayout::FormatRange> preeditFormats_;
  int preeditCursor_ = -1;
  qreal viewportWidth_ = 0;
  QSizeF cssViewport_;
  quint64 viewportGeneration_ = 1;
  qsizetype viewportEstimateCursor_ = 0;
  bool hasHtmlViewportUnits_ = false;
  BuildPolicy buildPolicy_ = BuildPolicy::Eager;

  std::vector<BlockSlot> slots_;
  quint64 indexDocumentRevision_ = 0;
  NodeId indexDocumentRoot_;
  LayoutPositionIndex positionIndex_;                         // stable slot order + lazy vertical suffix shifts
  QHash<NodeId, LayoutPositionToken*> topLevelIndex_;         // top-level node id -> stable position token
  QHash<NodeId, NodeId> nestedToTopLevel_;                    // any node id -> top-level node id
  QHash<NodeId, QVector<NodeId>> nestedIdsByTopLevel_;        // exact removal set for a structural splice
  QHash<NodeId, QPair<QString, QString>> headingCounterText_; // resolved before/after content in document order
  QVector<OutlineEntry> tocEntries_;                          // document headings for `[TOC]` block rendering
  quint64 tocOutlineRevision_ = 0;
  NodeId tocDocumentRoot_;
  QHash<NodeId, const BlockLayout*> layoutIndex_; // node id -> built BlockLayout* (lazy-populated)

  qreal pageLeft_ = 0;       // content left
  qreal pageWidth_ = 0;      // content width
  qreal pageOuterLeft_ = 0;  // #write card left
  qreal pageOuterWidth_ = 0; // #write card width
  qreal totalHeight_ = 0;
  BlockLayoutBuilder builder_;
};

} // namespace muffin
