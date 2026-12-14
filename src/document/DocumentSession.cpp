#include "document/DocumentSession.h"

#include <QElapsedTimer>
#include <QCoreApplication>
#include <QThread>
#include <QTimer>
#include <QSignalBlocker>
#include <QFileInfo>
#include <QLoggingCategory>
#include <QtConcurrent>
#include <algorithm>
#include <utility>

#include "diagnostics/OpenPerformance.h"
#include "diagnostics/ProcessMemory.h"
#include "document/InlineNode.h"
#include "document/PendingBlockMarker.h"
#include "document/SourceRangeUtil.h"
#include "parser/MarkdownSerializer.h"

namespace {

Q_LOGGING_CATEGORY(sessionPerf, "muffin.perf", QtWarningMsg)
Q_LOGGING_CATEGORY(sessionLog, "muffin.session", QtWarningMsg)

class PerfTimer {
public:
  explicit PerfTimer(const char* label) : label_(label), enabled_(sessionPerf().isDebugEnabled()) {
    if (enabled_) {
      timer_.start();
    }
  }

  ~PerfTimer() {
    if (enabled_) {
      qCDebug(sessionPerf).nospace() << label_ << " " << timer_.nsecsElapsed() / 1000000.0
                                     << " ms ws=" << (muffin::diag::workingSetBytes() >> 20) << "MB";
    }
  }

private:
  const char* label_;
  bool enabled_ = false;
  QElapsedTimer timer_;
};

struct TopLevelSlice {
  qsizetype first = -1;
  qsizetype count = 0;
  qsizetype sourceStart = -1;
  qsizetype sourceEnd = -1;
  qsizetype parseEnd = -1;        // optional unmodified right context, excluded from the splice
  bool startsAtEditStart = false; // the preceding block(s) were skipped (trailing-newline touch);
                                  // a leading VEP in the replacements is a separator artifact
};

// cmark numbers references in document order, but an edit is parsed in isolation.
// Compare just the affected subtrees. A changed reference/definition sequence
// can affect remote blocks, so only the full parser may commit that edit.
template <typename Block, typename Inline> struct SliceFootnotes {
  QVector<Block*> definitions;
  QVector<Inline*> references;

  void collect(Block& node) {
    if (node.type() == muffin::BlockType::FootnoteDefinition)
      definitions.append(&node);
    const auto visit = [&](const auto& self, auto& inlines) -> void {
      for (auto& item : inlines) {
        if (item.type() == muffin::InlineType::FootnoteReference)
          references.append(&item);
        if (!item.children().isEmpty())
          self(self, item.children());
      }
    };
    visit(visit, node.inlines());
    for (const auto& child : node.children())
      collect(*child);
  }
};

bool reuseFootnoteBindings(const muffin::MarkdownDocument& document, const TopLevelSlice& slice,
                           muffin::MarkdownNode& parsed) {
  SliceFootnotes<const muffin::MarkdownNode, const muffin::InlineNode> before;
  for (qsizetype i = slice.first; i < slice.first + slice.count; ++i)
    before.collect(*document.root().children()[i]);
  SliceFootnotes<muffin::MarkdownNode, muffin::InlineNode> after;
  after.collect(parsed);
  if (before.references.size() != after.references.size() || before.definitions.size() != after.definitions.size())
    return false;
  for (qsizetype i = 0; i < before.references.size(); ++i) {
    const auto* old = before.references.at(i);
    auto* current = after.references.at(i);
    if (old->marker() != current->marker())
      return false;
    current->setText(old->text());
    current->setHref(old->href());
  }
  for (qsizetype i = 0; i < before.definitions.size(); ++i) {
    const auto old = before.definitions.at(i)->definition();
    auto current = after.definitions.at(i)->definition();
    if (old.label != current.label)
      return false;
    current.footnoteNumber = old.footnoteNumber;
    after.definitions.at(i)->setDefinition(std::move(current));
  }
  return true;
}

bool staysOnOneLine(QStringView removed, QStringView inserted) {
  return !removed.contains(u'\n') && !removed.contains(u'\r') && !inserted.contains(u'\n') && !inserted.contains(u'\r');
}

QVector<qsizetype> pendingMarkersAfterEdit(const muffin::PieceTable& text, const QVector<qsizetype>& before,
                                           qsizetype start, qsizetype removed, QStringView inserted,
                                           muffin::PendingMarkerEdit options) {
  if (options.restoreOffsets)
    return *options.restoreOffsets;
  if (before.isEmpty())
    return {};
  auto shifted = muffin::shiftPendingMarkerOffsets(before, start, removed, inserted.size());
  if (inserted.contains(u'\n') || inserted.contains(u'\r')) {
    // Enter commits the marker on the line being split. Shifting alone would retain its
    // offset when the newline is inserted at the end of the marker.
    const qsizetype lineStart = text.lineStartOffset(text.lineForOffset(start));
    shifted.erase(std::lower_bound(shifted.begin(), shifted.end(), lineStart),
                  std::lower_bound(shifted.begin(), shifted.end(), start + inserted.size()));
  }
  return shifted;
}

void warnLocalEditRejected(const char* reason, qsizetype sourceStart, qsizetype sourceEnd, qsizetype replacementLength,
                           qsizetype documentSize) {
  qCWarning(sessionLog).nospace() << "Rejected local document edit: " << reason << " sourceStart=" << sourceStart
                                  << " sourceEnd=" << sourceEnd << " replacementLength=" << replacementLength
                                  << " documentSize=" << documentSize;
  // Mirror to the perf category (captured by MUFFIN_PERF_LOG) so a localized-edit rejection —
  // the trigger for the catastrophic full-reparse fallback on huge docs (Ctrl+Z ~20s) — is visible
  // in the perf trace, not just the (uncaptured) session log.
  qCDebug(sessionPerf).nospace() << "localEdit.rejected reason=" << reason << " start=" << sourceStart
                                 << " end=" << sourceEnd << " replLen=" << replacementLength
                                 << " docSize=" << documentSize;
}

void warnLocalEditSliceRejected(const char* reason, qsizetype sourceStart, qsizetype sourceEnd,
                                qsizetype replacementLength, qsizetype documentSize, const TopLevelSlice& slice) {
  qCWarning(sessionLog).nospace() << "Rejected local document edit: " << reason << " sourceStart=" << sourceStart
                                  << " sourceEnd=" << sourceEnd << " replacementLength=" << replacementLength
                                  << " documentSize=" << documentSize << " sliceFirst=" << slice.first
                                  << " sliceCount=" << slice.count << " sliceSourceStart=" << slice.sourceStart
                                  << " sliceSourceEnd=" << slice.sourceEnd;
  qCDebug(sessionPerf).nospace() << "localEdit.rejected reason=" << reason << " start=" << sourceStart
                                 << " end=" << sourceEnd << " replLen=" << replacementLength
                                 << " docSize=" << documentSize << " sliceFirst=" << slice.first
                                 << " sliceCount=" << slice.count << " sliceSrc=[" << slice.sourceStart << ","
                                 << slice.sourceEnd << "]";
}

muffin::SourceRange usableRange(const muffin::MarkdownNode& node) {
  return node.sourceRange();
}

// True when editStart sits inside the block's trailing-newline region: every byte from editStart
// to the block's byteEnd is a line terminator. Such a block's CONTENT is entirely before editStart,
// so a deletion beginning there leaves the block unchanged (cmark re-assigns the trailing newline
// from the new following context) — chooseTopLevelSlice skips it to keep its original node/range.
bool editStartInTrailingNewlines(const muffin::PieceTable& text, const muffin::MarkdownNode& block,
                                 qsizetype editStart) {
  const muffin::SourceRange r = block.sourceRange();
  if (r.byteStart < 0 || editStart < r.byteStart || editStart >= r.byteEnd) {
    return false;
  }
  for (qsizetype i = editStart; i < r.byteEnd; ++i) {
    const QChar c = text.at(i);
    if (c != QLatin1Char('\n') && c != QLatin1Char('\r')) {
      return false;
    }
  }
  return true;
}

bool isVirtualEmptyParagraph(const muffin::MarkdownNode& node) {
  const muffin::SourceRange range = node.sourceRange();
  return node.type() == muffin::BlockType::Paragraph && range.byteStart >= 0 && range.byteEnd == range.byteStart;
}

// A slice is parsed in isolation, so insertVirtualEmptyParagraphs can synthesize a virtual empty
// paragraph at the leading edge purely from the slice's own leading blank lines — without knowing
// the neighboring block on the other side of the slice boundary. For a pure insertion (count == 0)
// that lands after an existing block, a leading VEP followed by real content is a context artifact:
// it represents the single blank line that separates the new content from the preceding block,
// which the isolated slice mis-counts as a double-blank gap. Promoted to a permanent block it
// renders stale neighbor source (e.g. a phantom "---" after a thematic break). Such separator VEPs
// are dropped. A leading VEP that is itself the intended content (the slice yields only VEPs, e.g.
// the new empty paragraph created by insertParagraphBefore/After) is kept.
void stripSeparatorVirtualEmptyParagraphs(std::vector<std::unique_ptr<muffin::MarkdownNode>>& replacements) {
  const bool hasRealContent =
      std::any_of(replacements.begin(), replacements.end(),
                  [](const std::unique_ptr<muffin::MarkdownNode>& node) { return !isVirtualEmptyParagraph(*node); });
  if (!hasRealContent) {
    return;
  }
  while (!replacements.empty() && isVirtualEmptyParagraph(*replacements.front())) {
    replacements.erase(replacements.begin());
  }
}

bool isOnlyNewlines(QStringView text) {
  for (QChar ch : text) {
    if (ch != QLatin1Char('\n')) {
      return false;
    }
  }
  return true;
}

bool isBlankLineStructuralEdit(QStringView removedText, QStringView insertedText) {
  return isOnlyNewlines(removedText) && isOnlyNewlines(insertedText) &&
         (removedText.contains(QLatin1Char('\n')) || insertedText.contains(QLatin1Char('\n')));
}

int countNewlines(QStringView text) {
  int count = 0;
  for (QChar ch : text) {
    if (ch == QLatin1Char('\n')) {
      ++count;
    }
  }
  return count;
}

void demotePendingMarkersInSubtree(const QString& markdown, muffin::MarkdownNode& node) {
  muffin::demotePendingMarkerToParagraph(markdown, node);
  for (const auto& child : node.children()) {
    if (child) {
      demotePendingMarkersInSubtree(markdown, *child);
    }
  }
}

bool demotePendingMarkerAtOffset(const QString& markdown, muffin::MarkdownNode& node, qsizetype offset) {
  const muffin::SourceRange range = node.sourceRange();
  if (node.type() != muffin::BlockType::Document && (range.byteStart > offset || range.byteEnd < offset)) {
    return false;
  }
  for (const auto& child : node.children()) {
    if (child && demotePendingMarkerAtOffset(markdown, *child, offset)) {
      return true;
    }
  }
  const muffin::BlockType beforeType = node.type();
  muffin::demotePendingMarkerToParagraph(markdown, node, true);
  return node.type() != beforeType;
}

// Demote every pending marker whose source range contains one of `offsets` back to a paragraph.
// This lets the edit-driven full-reparse fallback keep still-incomplete openers (lone `###`, `-`,
// ``` ``` ```, `$$`/`\[`) as paragraphs even when the local-edit path was rejected. The search is
// recursive so pending markers behave the same inside block quotes and list items as they do at
// document root.
void demotePendingMarkersAtOffsets(const QString& markdown, muffin::MarkdownNode& root,
                                   const QVector<qsizetype>& offsets, qsizetype sourceBase = 0,
                                   qsizetype sourceEnd = std::numeric_limits<qsizetype>::max()) {
  for (const qsizetype offset : offsets) {
    if (offset >= sourceBase && offset <= sourceEnd) {
      demotePendingMarkerAtOffset(markdown, root, offset - sourceBase);
    }
  }
}

TopLevelSlice chooseTopLevelSlice(const muffin::MarkdownDocument& document, qsizetype editStart, qsizetype editEnd,
                                  bool blankLineStructuralEdit, bool isPureDeletion) {
  TopLevelSlice slice;
  const auto& blocks = document.root().children();
  if (blocks.empty()) {
    slice.first = 0;
    slice.count = 0;
    slice.sourceStart = 0;
    slice.sourceEnd = document.pieceText().size();
    return slice;
  }

  // Top-level block ranges are absolute and non-decreasing in document order, so binary-search to
  // the overlap window instead of scanning every block. lo = first block whose byteEnd >= editStart,
  // hiExcl = first block whose byteStart > editEnd; every block in [lo, hiExcl) overlaps the edit
  // (the original `editStart == byteStart/byteEnd` boundary cases are subsumed given editStart <=
  // editEnd). Then accumulate the editable ones exactly as before. Replaces an O(blocks) scan that
  // cost ~16ms @ 50MB on every keystroke with O(log n + overlap-window).
  qsizetype lo = 0;
  {
    qsizetype a = 0;
    qsizetype b = static_cast<qsizetype>(blocks.size());
    while (a < b) {
      const qsizetype mid = a + (b - a) / 2;
      if (usableRange(*blocks.at(static_cast<size_t>(mid))).byteEnd < editStart) {
        a = mid + 1;
      } else {
        b = mid;
      }
    }
    lo = a;
  }
  qsizetype hiExcl = static_cast<qsizetype>(blocks.size());
  {
    qsizetype a = lo;
    qsizetype b = static_cast<qsizetype>(blocks.size());
    while (a < b) {
      const qsizetype mid = a + (b - a) / 2;
      if (usableRange(*blocks.at(static_cast<size_t>(mid))).byteStart <= editEnd) {
        a = mid + 1;
      } else {
        b = mid;
      }
    }
    hiExcl = a;
  }

  if (blankLineStructuralEdit) {
    // Blank lines belong to the gap between blocks. Parsing only the touched
    // node cannot tell whether they separate blocks, create an empty paragraph,
    // or join a paragraph to a list's lazy continuation. Reparse the neighbors
    // and all virtual paragraphs in their gaps as one source region.
    qsizetype first = lo;
    while (first > 0) {
      --first;
      if (!isVirtualEmptyParagraph(*blocks.at(static_cast<size_t>(first))))
        break;
    }
    qsizetype end = hiExcl;
    while (end < static_cast<qsizetype>(blocks.size())) {
      const bool empty = isVirtualEmptyParagraph(*blocks.at(static_cast<size_t>(end)));
      ++end;
      if (!empty)
        break;
    }
    // Include the trailing gap, then parse one unchanged block as lookahead.
    // cmark's ranges and empty-paragraph synthesis depend on that right context;
    // the lookahead itself keeps its original node and is never spliced out.
    while (end < static_cast<qsizetype>(blocks.size()) &&
           isVirtualEmptyParagraph(*blocks.at(static_cast<size_t>(end)))) {
      ++end;
    }
    slice.first = first;
    slice.count = end - first;
    slice.sourceStart = first == 0
                            ? 0
                            : muffin::lineStartOffset(document.pieceText(),
                                                      blocks.at(static_cast<size_t>(first))->sourceRange().byteStart);
    if (end == static_cast<qsizetype>(blocks.size())) {
      slice.sourceEnd = slice.parseEnd = document.pieceText().size();
    } else {
      const muffin::SourceRange contextRange = blocks.at(static_cast<size_t>(end))->sourceRange();
      slice.sourceEnd = muffin::lineStartOffset(document.pieceText(), contextRange.byteStart);
      slice.parseEnd = contextRange.byteEnd;
    }
    return slice;
  }
  // A pure deletion that begins inside a block's trailing-newline region (caret at the end of a
  // block's content — the classic "delete at end of a paragraph/list eats the following divider")
  // leaves that block's CONTENT unchanged: only trailing whitespace is removed, and cmark
  // re-assigns the trailing newline from the new following context. Skip such blocks so they keep
  // their original node + source range; re-parsing them in slice isolation would give cmark a
  // context-dependent range (off by the trailing newline) that mismatches a full re-parse. The
  // deletion must extend past the block (editEnd >= byteEnd) so its trailing newlines are fully
  // consumed and cmark re-derives them — a deletion that stops mid-whitespace still owns the rest.
  bool sliceStartsAtEditStart = false;
  // Only when a surviving block follows the window (hiExcl < blocks.size()): cmark then re-assigns
  // the skipped block's trailing newline from that following content, so keeping its original node
  // + range stays correct. If the skipped block would become the last block (nothing follows), its
  // range would shrink and the original would go stale — so don't skip in that case (re-parse it).
  if (isPureDeletion && hiExcl < static_cast<qsizetype>(blocks.size())) {
    const muffin::PieceTable& src = document.pieceText();
    while (lo < hiExcl) {
      const muffin::MarkdownNode& blk = *blocks.at(static_cast<size_t>(lo));
      const muffin::SourceRange r = usableRange(blk);
      if (editEnd < r.byteEnd || !editStartInTrailingNewlines(src, blk, editStart)) {
        break;
      }
      ++lo;
      sliceStartsAtEditStart = true;
    }
  }
  // The slice spans the FULL overlap window [lo, hiExcl) — including NON-editable top-level
  // blocks (a thematic break). A slice is just a contiguous source region re-parsed in
  // isolation; editability is a rendering concern the parser ignores. Spanning the whole window
  // guarantees slice.sourceStart <= editStart and slice.sourceEnd >= editEnd, so the slice text
  // (built in tryApplyTopLevelLocalEdit as pre-edit + replacement + post-edit) is exactly the
  // post-edit text of that region — re-parsing it reproduces the correct blocks and
  // replaceTopLevelRange swaps them in. A `---` being deleted simply isn't among the re-parsed
  // blocks, so it is removed from the live tree instead of forcing a whole-document re-parse.
  // (Earlier this SKIPPED non-editable blocks, which left slice.sourceStart past editStart and a
  // stale divider node + duplicates; the refuse-and-full-reparse was the workaround. Including
  // them is the fundamental fix — guarded by testDeleteRuleFromNestedListItemKeepsLiveTreeConsistent.)
  for (qsizetype i = lo; i < hiExcl; ++i) {
    const muffin::MarkdownNode& block = *blocks.at(static_cast<size_t>(i));
    const muffin::SourceRange range = usableRange(block);
    if (range.byteStart < 0 || range.byteEnd < range.byteStart) {
      continue; // skip only invalid ranges — NOT non-editable blocks (see comment above)
    }
    if (slice.first < 0) {
      slice.first = i;
      slice.sourceStart = range.byteStart;
    }
    slice.count = i - slice.first + 1;
    slice.sourceEnd = range.byteEnd;
  }

  if (slice.first >= 0) {
    bool onlyVirtualEmptyParagraphs = slice.count > 0;
    for (qsizetype i = slice.first; i < slice.first + slice.count; ++i) {
      if (!isVirtualEmptyParagraph(*blocks.at(static_cast<size_t>(i)))) {
        onlyVirtualEmptyParagraphs = false;
        break;
      }
    }

    if (onlyVirtualEmptyParagraphs) {
      // Character edits in an empty paragraph stay isolated so typing a lone
      // marker cannot absorb it into a neighboring list before it is complete.
      const qsizetype end = slice.first + slice.count;
      slice.sourceStart = slice.first > 0 ? blocks.at(static_cast<size_t>(slice.first))->sourceRange().byteStart : 0;
      slice.sourceEnd = end < static_cast<qsizetype>(blocks.size())
                            ? blocks.at(static_cast<size_t>(end - 1))->sourceRange().byteEnd
                            : document.pieceText().size();
    }
  }

  if (slice.first >= 0) {
    // Snap the slice start to the line boundary (shared helper) so block-leading indentation —
    // notably indented-code blocks, whose node range begins at the content — is re-parsed intact.
    slice.sourceStart = muffin::lineStartOffset(document.pieceText(), slice.sourceStart);
    if (sliceStartsAtEditStart) {
      // Override the snap: the edit began in a skipped block's trailing whitespace, not at a
      // re-parseable line boundary. The slice must still cover editStart, so start exactly there.
      slice.sourceStart = editStart;
    }
    // A block's serialized span can include a line terminator excluded from
    // its node range (notably HTML literals). The overlap search already owns
    // every node touched by the edit; retain any edited separator bytes too.
    slice.sourceEnd = qMax(slice.sourceEnd, editEnd);
    slice.startsAtEditStart = sliceStartsAtEditStart;
    return slice;
  }

  for (qsizetype i = 0; i < static_cast<qsizetype>(blocks.size()); ++i) {
    const muffin::SourceRange range = usableRange(*blocks.at(static_cast<size_t>(i)));
    if (editStart < range.byteStart) {
      slice.first = i;
      slice.count = 0;
      slice.sourceStart = editStart;
      slice.sourceEnd = editStart;
      return slice;
    }
  }

  slice.first = blocks.size();
  slice.count = 0;
  slice.sourceStart = document.pieceText().size();
  slice.sourceEnd = document.pieceText().size();
  return slice;
}

// The old recursive shiftRanges is gone: under the block-relative offset model, a suffix
// top-level block only needs its OWN sourceRange shifted (descendants are relative and invariant).
// See tryApplyTopLevelLocalEdit's suffix loop. Slice nodes are made block-relative via
// MarkdownNode::relativizeDescendants + an own-range absolutize (no recursive shift).

void inheritIdsByStructure(const muffin::MarkdownNode& oldNode, muffin::MarkdownNode& newNode) {
  if (oldNode.type() != newNode.type()) {
    return;
  }
  newNode.setId(oldNode.id());
  const qsizetype childCount = qMin<qsizetype>(oldNode.children().size(), newNode.children().size());
  for (qsizetype i = 0; i < childCount; ++i) {
    inheritIdsByStructure(*oldNode.children().at(static_cast<size_t>(i)),
                          *newNode.children().at(static_cast<size_t>(i)));
  }
}

muffin::MarkdownNode* nodeAtSourceOffset(muffin::MarkdownNode& node, const muffin::LocalEditNodeHint& hint) {
  if (hint.targetSourceOffset < 0) {
    return nullptr;
  }
  const muffin::SourceRange range = node.sourceRange();
  if ((hint.type == muffin::BlockType::Unknown || node.type() == hint.type) &&
      range.byteStart <= hint.targetSourceOffset && range.byteEnd >= hint.targetSourceOffset) {
    return &node;
  }
  for (const auto& child : node.children()) {
    if (muffin::MarkdownNode* found = nodeAtSourceOffset(*child, hint)) {
      return found;
    }
  }
  return nullptr;
}

muffin::SourceRange stableRangeAfterEdit(muffin::SourceRange range, qsizetype editStart, qsizetype editEnd,
                                         qsizetype editDelta) {
  if (range.byteEnd <= editStart) {
    return range;
  }
  if (range.byteStart >= editEnd) {
    range.byteStart += editDelta;
    range.byteEnd += editDelta;
    return range;
  }
  range.byteStart = -1;
  range.byteEnd = -1;
  return range;
}

bool sameStableRange(const muffin::SourceRange& oldRange, const muffin::SourceRange& newRange) {
  return oldRange.byteStart >= 0 && oldRange.byteEnd >= oldRange.byteStart &&
         oldRange.byteStart == newRange.byteStart && oldRange.byteEnd == newRange.byteEnd;
}

void inheritIdsForUnchangedTopLevelBlocks(const muffin::MarkdownDocument& document, const TopLevelSlice& slice,
                                          const std::vector<std::unique_ptr<muffin::MarkdownNode>>& replacements,
                                          qsizetype editStart, qsizetype editEnd, qsizetype editDelta) {
  const auto& oldBlocks = document.root().children();
  for (qsizetype oldIndex = slice.first;
       oldIndex < slice.first + slice.count && oldIndex < static_cast<qsizetype>(oldBlocks.size()); ++oldIndex) {
    const muffin::MarkdownNode& oldNode = *oldBlocks.at(static_cast<size_t>(oldIndex));
    const muffin::SourceRange expectedRange =
        stableRangeAfterEdit(oldNode.sourceRange(), editStart, editEnd, editDelta);
    for (const auto& replacement : replacements) {
      if (replacement->type() == oldNode.type() && sameStableRange(expectedRange, replacement->sourceRange())) {
        inheritIdsByStructure(oldNode, *replacement);
        break;
      }
    }
  }
}

void applyNodeHints(const muffin::MarkdownDocument& document,
                    std::vector<std::unique_ptr<muffin::MarkdownNode>>& replacements,
                    const QVector<muffin::LocalEditNodeHint>& nodeHints) {
  for (const muffin::LocalEditNodeHint& hint : nodeHints) {
    if (!hint.nodeId.isValid()) {
      continue;
    }
    muffin::MarkdownNode* oldNode = document.node(hint.nodeId);
    if (!oldNode) {
      continue;
    }
    for (auto& replacement : replacements) {
      muffin::MarkdownNode* candidate = nodeAtSourceOffset(*replacement, hint);
      if (candidate && candidate->type() == oldNode->type()) {
        inheritIdsByStructure(*oldNode, *candidate);
        break;
      }
    }
  }
}

muffin::MarkdownNode* tableByIdOrIndex(muffin::MarkdownDocument& document, muffin::NodeId tableId, int tableIndex) {
  if (tableId.isValid()) {
    if (muffin::MarkdownNode* table = document.node(tableId)) {
      if (table->type() == muffin::BlockType::Table) {
        return table;
      }
    }
  }

  if (tableIndex < 0) {
    return nullptr;
  }

  int index = 0;
  const auto visit = [&](const auto& self, muffin::MarkdownNode& node) -> muffin::MarkdownNode* {
    if (node.type() == muffin::BlockType::Table) {
      if (index == tableIndex) {
        return &node;
      }
      ++index;
    }
    for (const auto& child : node.children()) {
      if (muffin::MarkdownNode* found = self(self, *child)) {
        return found;
      }
    }
    return nullptr;
  };
  return visit(visit, document.root());
}

bool topLevelStructureChanged(const std::vector<std::unique_ptr<muffin::MarkdownNode>>& oldBlocks, qsizetype first,
                              qsizetype count, const std::vector<std::unique_ptr<muffin::MarkdownNode>>& replacements) {
  if (count != static_cast<qsizetype>(replacements.size())) {
    return true;
  }
  for (qsizetype i = 0; i < count; ++i) {
    const muffin::MarkdownNode& oldNode = *oldBlocks.at(static_cast<size_t>(first + i));
    const muffin::MarkdownNode& newNode = *replacements.at(static_cast<size_t>(i));
    if (oldNode.id() != newNode.id() || oldNode.type() != newNode.type()) {
      return true;
    }
  }
  return false;
}

muffin::MarkdownNode* nodeByTypeIndex(muffin::MarkdownDocument& document, muffin::BlockType type, int targetIndex) {
  if (type == muffin::BlockType::Unknown || targetIndex < 0) {
    return nullptr;
  }

  int index = 0;
  const auto visit = [&](const auto& self, muffin::MarkdownNode& node) -> muffin::MarkdownNode* {
    if (node.type() == type) {
      if (index == targetIndex) {
        return &node;
      }
      ++index;
    }
    for (const auto& child : node.children()) {
      if (muffin::MarkdownNode* found = self(self, *child)) {
        return found;
      }
    }
    return nullptr;
  };
  return visit(visit, document.root());
}

muffin::MarkdownNode* nodeByIdOrTypeIndex(muffin::MarkdownDocument& document, muffin::NodeId nodeId,
                                          muffin::BlockType type, int nodeIndex) {
  if (nodeId.isValid()) {
    if (muffin::MarkdownNode* node = document.node(nodeId)) {
      if (node->type() == type) {
        return node;
      }
    }
  }
  return nodeByTypeIndex(document, type, nodeIndex);
}

} // namespace

struct muffin::DocumentSession::LocalParseInput {
  TopLevelSlice slice;
  TextDelta delta;
  QString markdown;
  ParseOptions options;
  ParseResult parsed;
};

struct muffin::DocumentSession::AsyncParseResult {
  ParseResult parsed;
  std::unique_ptr<MarkdownDocument::PreparedState> state;
  QVector<qsizetype> pendingMarkers;
  QString publishedText;
  std::optional<TextDelta> candidate;
  SourceTextChange sourceChange;
  std::shared_ptr<LocalParseInput> local;
  bool unchanged = false;

  static std::shared_ptr<AsyncParseResult> create() {
    return std::shared_ptr<AsyncParseResult>(new AsyncParseResult, [](AsyncParseResult* result) {
      if (QCoreApplication::instance() && QThread::currentThread() == QCoreApplication::instance()->thread())
        (void)QtConcurrent::run([result] { delete result; });
      else
        delete result;
    });
  }
};

std::shared_ptr<muffin::DocumentSession::AsyncParseResult>
muffin::DocumentSession::prepareParse(PieceTable text, ParseOptions options, QVector<qsizetype> markers, bool metrics,
                                      BatchCancellation cancel) {
  const auto canceled = [&] { return cancel && cancel->load(); };
  if (canceled())
    return {};
  auto result = AsyncParseResult::create();
  auto source = std::make_shared<const QString>(text.toString());
  result->publishedText = *source;
  CmarkGfmParser parser;
  result->parsed = parser.parseDocumentShared(source, options, metrics);
  if (canceled())
    return {};
  if (!result->parsed.root)
    result->parsed.root = std::make_unique<MarkdownNode>(BlockType::Document);
  if (!markers.isEmpty())
    demotePendingMarkersAtOffsets(*source, *result->parsed.root, markers);
  for (const auto& child : result->parsed.root->children()) {
    if (canceled())
      return {};
    child->bindSharedInlineText(source);
    child->relativizeDescendants();
  }
  result->pendingMarkers = collectPendingMarkerOffsets(QStringView(*source), *result->parsed.root);
  result->state = MarkdownDocument::prepareState(std::move(text), std::move(result->parsed.root));
  return canceled() ? nullptr : result;
}

void muffin::DocumentSession::cancelBatch() {
  if (auto cancel = std::exchange(batchCancellation_, {})) {
    cancel->store(true);
    emit batchEditFinished(false);
  }
}

void muffin::DocumentSession::applyBatchAsync(PieceTable target, QString label, qsizetype beforeAnchor,
                                              qsizetype beforeCursor, qsizetype afterAnchor, qsizetype afterCursor,
                                              ViewportPosition beforeViewport, ViewportPosition afterViewport,
                                              SourceTextChange sourceChange) {
  if (!isEditingAllowed())
    return;
  auto command = std::make_shared<BatchTextCommand>();
  command->before = markdownText();
  command->after = std::move(target);
  command->beforeMarkers = pendingMarkerOffsets_;
  command->beforeAnchor = beforeAnchor;
  command->beforeCursor = beforeCursor;
  command->afterAnchor = afterAnchor;
  command->afterCursor = afterCursor;
  command->beforeViewport = beforeViewport;
  command->afterViewport = afterViewport;
  command->sourceChange = std::move(sourceChange);
  prepareBatch(std::move(command), std::move(label), 0);
}

bool muffin::DocumentSession::replayBatchAsync(bool undo) {
  const auto* transaction = undo ? undoStack_.peekUndo() : undoStack_.peekRedo();
  if (!isEditingAllowed() || !transaction || !transaction->isBatchTextCommand())
    return false;
  prepareBatch(std::make_shared<BatchTextCommand>(*transaction->batchTextCommand()), transaction->label(),
               undo ? -1 : 1);
  return true;
}

std::shared_ptr<muffin::DocumentSession::LocalParseInput>
muffin::DocumentSession::batchLocalInput(const TextDelta& delta) const {
  // This bounded optimization shares the ordinary local edit parser and splice.
  // Reference definitions, HTML boundaries and large structural windows require
  // document-wide context, so they always use the complete worker parse.
  const auto end = delta.start + delta.removedText.size();
  const auto slice = chooseTopLevelSlice(document_, delta.start, end, false, delta.insertedText.isEmpty());
  if (slice.first < 0 || slice.sourceStart < 0 || slice.sourceStart > delta.start || slice.sourceEnd < end ||
      slice.sourceEnd > markdownText().size() || slice.count > 16 ||
      qMax(slice.sourceEnd, slice.parseEnd) - slice.sourceStart > 64 * 1024)
    return {};
  for (qsizetype i = slice.first; i < slice.first + slice.count; ++i) {
    const auto type = document_.root().children()[size_t(i)]->type();
    if (type != BlockType::Paragraph && type != BlockType::Heading)
      return {};
  }
  auto input = std::make_shared<LocalParseInput>();
  input->slice = slice;
  input->delta = delta;
  input->markdown = markdownText().mid(slice.sourceStart, delta.start - slice.sourceStart) + delta.insertedText +
                    markdownText().mid(end, qMax(slice.sourceEnd, slice.parseEnd) - end);
  if (input->markdown.contains(u'[') || input->markdown.contains(u']') || input->markdown.contains(u'<') ||
      input->markdown.contains(u'>'))
    return {};
  input->options = parseOptions_;
  input->options.enableFrontMatter = slice.sourceStart == 0;
  return input;
}

void muffin::DocumentSession::prepareBatch(std::shared_ptr<BatchTextCommand> command, QString label, int direction,
                                           std::shared_ptr<LocalParseInput> local, bool allowLocal) {
  cancelBatch();
  const auto cancel = batchCancellation_ = std::make_shared<std::atomic_bool>(false);
  const auto revision = document_.revision(), generation = parseGeneration_, history = undoStack_.stateId();
  const auto options = parseOptions_;
  const bool metrics = fullParsePerformanceMetricsEnabled_;
  auto* watcher = new QFutureWatcher<std::shared_ptr<AsyncParseResult>>(this);
  connect(this, &QObject::destroyed, watcher, [cancel] { cancel->store(true); });
  connect(watcher, &QFutureWatcher<std::shared_ptr<AsyncParseResult>>::finished, this,
          [this, watcher, cancel, revision, generation, history, command, label = std::move(label), direction] {
            std::shared_ptr<AsyncParseResult> prepared;
            try {
              prepared = watcher->future().takeResult();
            } catch (...) {
              watcher->deleteLater();
              qCWarning(sessionLog) << "Batch document preparation failed";
              if (batchCancellation_ == cancel)
                cancelBatch();
              return;
            }
            watcher->deleteLater();
            if (cancel->load() || !prepared || !isEditingAllowed() || document_.revision() != revision ||
                parseGeneration_ != generation || undoStack_.stateId() != history) {
              if (batchCancellation_ == cancel)
                cancelBatch();
              // Failed/stale ASTs are pure data too; do not destroy a large tree in this slot.
              (void)QtConcurrent::run([prepared = std::move(prepared)] {});
              return;
            }
            batchCancellation_.reset();
            if (prepared->unchanged) {
              emit batchEditFinished(false);
              return;
            }
            if (prepared->candidate) {
              prepareBatch(command, label, direction, batchLocalInput(*prepared->candidate), false);
              return;
            }
            const bool wasModified = document_.isModified();
            std::unique_ptr<MarkdownDocument::PreparedState> retired;
            bool localCommitted = false;
            if (prepared->local) {
              const QSignalBlocker sessionSignals(this), documentSignals(&document_);
              const auto& delta = prepared->local->delta;
              const auto* markers = direction < 0   ? &command->beforeMarkers
                                    : direction > 0 ? &command->afterMarkers
                                                    : nullptr;
              localCommitted =
                  tryApplyTopLevelLocalEdit(delta.start, delta.start + delta.removedText.size(), delta.insertedText,
                                            wasModified, {}, prepared->local, {.restoreOffsets = markers});
            }
            if (prepared->local && !localCommitted) {
              prepareBatch(command, label, direction, {}, false);
              return;
            }
            {
              const QSignalBlocker sessionSignals(this), documentSignals(&document_), historySignals(&undoStack_);
              if (!localCommitted) {
                retired = document_.installState(std::move(prepared->state), false);
                pendingMarkerOffsets_ = std::move(prepared->pendingMarkers);
                lastParseWasLocalEdit_ = false;
                lastLocalEditChangedTopLevelStructure_ = false;
                lastLocalTopLevelRangeChange_ = {};
                lastParseElapsedMs_ = prepared->parsed.elapsedMs;
                lastFullParsePerformanceMetrics_ = std::move(prepared->parsed.performanceMetrics);
              }
              if (direction >= 0)
                command->afterMarkers = pendingMarkerOffsets_;
              if (direction == 0)
                command->sourceChange = prepared->sourceChange;
              if (direction < 0)
                undoStack_.takeUndo();
              else if (direction > 0)
                undoStack_.takeRedo();
              else
                undoStack_.push(EditTransaction(label, command));
              document_.setModified(!undoStack_.isClean());
            }
            ++parseGeneration_;
            const auto committedGeneration = parseGeneration_, committedRevision = document_.revision();
            const auto current = [&] {
              return parseGeneration_ == committedGeneration && document_.revision() == committedRevision;
            };
            lastChangeWasBatch_ = true;
            emit sourceTextChanged(prepared->sourceChange);
            if (current())
              document_.publishPreparedState();
            if (current())
              emit undoStack_.stateChanged();
            if (current() && wasModified != document_.isModified())
              emit document_.modifiedChanged(document_.isModified());
            const auto anchor = direction < 0 ? command->beforeAnchor : command->afterAnchor;
            const auto cursor = direction < 0 ? command->beforeCursor : command->afterCursor;
            if (current())
              emit parsed(lastParseElapsedMs_);
            if (current())
              emit batchSelectionRestored(anchor, cursor);
            if (current())
              emit documentTextChanged(std::move(prepared->publishedText));
            if (current())
              emit batchViewportRestored(direction < 0 ? command->beforeViewport : command->afterViewport);
            lastChangeWasBatch_ = false;
            emit batchEditFinished(true);
            (void)QtConcurrent::run([retired = std::move(retired)] {});
          });
  watcher->setFuture(QtConcurrent::run([command, direction, options, metrics, cancel, local, allowLocal] {
    const auto& target = direction < 0 ? command->before : command->after;
    if (local) {
      auto result = AsyncParseResult::create();
      result->local = local;
      CmarkGfmParser parser;
      local->parsed = parser.parseDocument(QStringView(local->markdown), local->options);
      result->publishedText = target.toString();
      result->sourceChange = direction < 0 ? command->sourceChange.reversed() : command->sourceChange;
      if (result->sourceChange.edits.isEmpty())
        result->sourceChange =
            SourceTextChange::between(direction < 0 ? command->after : command->before, result->publishedText);
      return result;
    }
    if (allowLocal) {
      const auto before = (direction < 0 ? command->after : command->before).toString();
      const auto after = target.toString();
      qsizetype prefix = 0, oldEnd = before.size(), newEnd = after.size();
      while (prefix < oldEnd && prefix < newEnd && before[prefix] == after[prefix]) {
        if ((prefix & 0xffff) == 0 && cancel->load())
          return std::shared_ptr<AsyncParseResult>{};
        ++prefix;
      }
      if (prefix == oldEnd && prefix == newEnd) {
        auto result = AsyncParseResult::create();
        result->unchanged = true;
        return result;
      }
      while (oldEnd > prefix && newEnd > prefix && before[oldEnd - 1] == after[newEnd - 1]) {
        if ((oldEnd & 0xffff) == 0 && cancel->load())
          return std::shared_ptr<AsyncParseResult>{};
        --oldEnd;
        --newEnd;
      }
      if (oldEnd - prefix < 32 * 1024 && newEnd - prefix < 32 * 1024) {
        TextDelta delta{prefix, before.mid(prefix, oldEnd - prefix), after.mid(prefix, newEnd - prefix)};
        if (!delta.removedText.contains(u'\n') && !delta.insertedText.contains(u'\n') &&
            !delta.removedText.contains(u'\r') && !delta.insertedText.contains(u'\r')) {
          auto result = AsyncParseResult::create();
          result->candidate = std::move(delta);
          return result;
        }
      }
    }
    auto result =
        prepareParse(target, options, direction < 0 ? command->beforeMarkers : command->afterMarkers, metrics, cancel);
    if (result) {
      result->sourceChange = direction < 0 ? command->sourceChange.reversed() : command->sourceChange;
      if (result->sourceChange.edits.isEmpty())
        result->sourceChange =
            SourceTextChange::between(direction < 0 ? command->after : command->before, result->publishedText);
    }
    return result;
  }));
  emit batchEditStarted();
}

muffin::DocumentSession::DocumentSession(QObject* parent) : QObject(parent) {
  connect(this, &DocumentSession::documentAboutToBeReplaced, &undoStack_, &UndoStack::clear);
  connect(&document_, &MarkdownDocument::modifiedChanged, this, [this](bool modified) {
    if (!modified)
      undoStack_.markClean();
  });
  connect(&document_, &MarkdownDocument::modifiedChanged, this, &DocumentSession::modifiedChanged);
  connect(this, &DocumentSession::parseBusy, this, [this] { emit editingAvailabilityChanged(isEditingAllowed()); });
  newDocument();
  fileWatcher_ = new QFileSystemWatcher(this);
  connect(fileWatcher_, &QFileSystemWatcher::fileChanged, this, &DocumentSession::onFileChanged);
  connect(fileWatcher_, &QFileSystemWatcher::directoryChanged, this, &DocumentSession::onFileChanged);
}

muffin::MarkdownDocument& muffin::DocumentSession::document() {
  return document_;
}

const muffin::MarkdownDocument& muffin::DocumentSession::document() const {
  return document_;
}

QString muffin::DocumentSession::filePath() const {
  return filePath_;
}

QString muffin::DocumentSession::displayName() const {
  if (filePath_.isEmpty()) {
    return tr("Untitled");
  }
  return QFileInfo(filePath_).fileName();
}

qint64 muffin::DocumentSession::lastParseElapsedMs() const {
  return lastParseElapsedMs_;
}

void muffin::DocumentSession::setFullParsePerformanceMetricsEnabled(bool enabled) {
  fullParsePerformanceMetricsEnabled_ = enabled;
  if (!enabled) {
    lastFullParsePerformanceMetrics_ = {};
  }
}

const muffin::ParsePerformanceMetrics& muffin::DocumentSession::lastFullParsePerformanceMetrics() const {
  return lastFullParsePerformanceMetrics_;
}

bool muffin::DocumentSession::lastParseWasLocalEdit() const {
  return lastParseWasLocalEdit_;
}

bool muffin::DocumentSession::lastLocalEditChangedTopLevelStructure() const {
  return lastLocalEditChangedTopLevelStructure_;
}

muffin::TopLevelRangeChange muffin::DocumentSession::lastLocalTopLevelRangeChange() const {
  return lastLocalTopLevelRangeChange_;
}

void muffin::DocumentSession::newDocument() {
  emit documentAboutToBeReplaced();
  if (fileWatcher_ && !filePath_.isEmpty()) {
    fileWatcher_->removePath(filePath_);
    fileWatcher_->removePath(QFileInfo(filePath_).absolutePath());
  }
  filePath_.clear();
  fileFormat_ = {};
  baselineMtime_ = QDateTime();
  baselineSize_ = -1;
  suppressExternalChange_ = false;
  lastNotifiedMtime_ = QDateTime();
  lastNotifiedSize_ = -2;
  emit filePathChanged(filePath_);
  parseAndStore(QString(), false);
  undoStack_.markClean();
  emit documentTextChanged(QString());
}

void muffin::DocumentSession::setFilePath(QString path) {
  if (filePath_ == path) {
    return;
  }
  if (fileWatcher_ && !filePath_.isEmpty()) {
    fileWatcher_->removePath(filePath_); // stop watching the old path
    fileWatcher_->removePath(QFileInfo(filePath_).absolutePath());
  }
  filePath_ = std::move(path);
  baselineMtime_ = QDateTime();
  baselineSize_ = -1; // new path: no baseline until FileController records one after open/write
  suppressExternalChange_ = false;
  lastNotifiedMtime_ = QDateTime();
  lastNotifiedSize_ = -2;
  refreshFileWatch();
  emit filePathChanged(filePath_);
}

void muffin::DocumentSession::copyFileStateFrom(const DocumentSession& other) {
  setFilePath(other.filePath_);
  fileFormat_ = other.fileFormat_;
  baselineMtime_ = other.baselineMtime_;
  baselineSize_ = other.baselineSize_;
  lastNotifiedMtime_ = other.lastNotifiedMtime_;
  lastNotifiedSize_ = other.lastNotifiedSize_;
  refreshFileWatch();
}

void muffin::DocumentSession::recordFileBaseline() {
  if (filePath_.isEmpty()) {
    baselineMtime_ = QDateTime();
    baselineSize_ = -1;
    lastNotifiedMtime_ = QDateTime();
    lastNotifiedSize_ = -2;
    return;
  }
  const QFileInfo info(filePath_);
  baselineMtime_ = info.lastModified();
  baselineSize_ = info.size();
  lastNotifiedMtime_ = QDateTime();
  lastNotifiedSize_ = -2;
  refreshFileWatch();
}

void muffin::DocumentSession::refreshFileWatch() {
  if (!fileWatcher_ || filePath_.isEmpty()) {
    return;
  }
  const QString directory = QFileInfo(filePath_).absolutePath();
#if defined(Q_OS_WIN)
  // Overlapping Windows file/directory watches can race atomic replacement
  // and make QSaveFile::commit fail with access denied. Watch the file while
  // it exists, or its directory while missing so recreation is still detected.
  if (QFileInfo::exists(filePath_)) {
    if (fileWatcher_->directories().contains(directory)) {
      fileWatcher_->removePath(directory);
    }
    if (fileWatcher_->files().contains(filePath_) || fileWatcher_->addPath(filePath_)) {
      return;
    }
  } else if (fileWatcher_->files().contains(filePath_)) {
    fileWatcher_->removePath(filePath_);
  }
#endif
  if (!fileWatcher_->directories().contains(directory)) {
    fileWatcher_->addPath(directory);
  }
#if !defined(Q_OS_WIN)
  if (QFileInfo::exists(filePath_) && !fileWatcher_->files().contains(filePath_)) {
    fileWatcher_->addPath(filePath_);
  }
#endif
}

void muffin::DocumentSession::onFileChanged() {
  // Atomic writers replace the watched inode/file entry. Re-arm before any
  // early return; the directory watch keeps this callback alive even when the
  // file watch itself was dropped by the platform backend.
  refreshFileWatch();
  if (suppressExternalChange_ || !hasFileBaseline() || filePath_.isEmpty()) {
    return;
  }
  // A real external change: re-stat and compare to the baseline. Our own save re-baselines
  // synchronously after commit, so even a self-triggered signal that slips past the suppress flag
  // finds stat == baseline and is ignored.
  const QFileInfo info(filePath_);
  if (!info.exists() || info.lastModified() != baselineMtime_ || info.size() != baselineSize_) {
    const QDateTime observedMtime = info.exists() ? info.lastModified() : QDateTime();
    const qint64 observedSize = info.exists() ? info.size() : -1;
    if (observedMtime == lastNotifiedMtime_ && observedSize == lastNotifiedSize_) {
      return;
    }
    lastNotifiedMtime_ = observedMtime;
    lastNotifiedSize_ = observedSize;
    emit externalFileChanged();
  }
}

void muffin::DocumentSession::replaceDocument(QString text) {
  emit documentAboutToBeReplaced();
  setMarkdownText(std::move(text), false);
}

void muffin::DocumentSession::setMarkdownText(QString text, bool modified) {
  undoStack_.clear();
  parseAndStore(std::move(text), modified);
  if (modified)
    undoStack_.invalidateClean();
  else
    undoStack_.markClean();
  emit documentTextChanged(document_.markdownText().toString());
}

void muffin::DocumentSession::acceptSavedText(const QString& text) {
  const auto& old = markdownText();
  qsizetype prefix = 0;
  bool matching = true;
  old.forEachChunk([&](QStringView chunk) {
    if (!matching)
      return;
    const auto saved = QStringView(text).mid(prefix, qMin(chunk.size(), text.size() - prefix));
    if (chunk == saved) {
      prefix += chunk.size();
    } else {
      qsizetype common = 0;
      while (common < saved.size() && common < chunk.size() && saved[common] == chunk[common])
        ++common;
      prefix += common;
      matching = false;
    }
  });
  qsizetype suffix = 0;
  while (suffix < old.size() - prefix && suffix < text.size() - prefix &&
         old.at(old.size() - 1 - suffix) == text.at(text.size() - 1 - suffix))
    ++suffix;
  TextDelta delta{prefix, old.mid(prefix, old.size() - prefix - suffix),
                  text.mid(prefix, text.size() - prefix - suffix)};
  if (delta.isValid()) {
    ++parseGeneration_;
    lastLocalEditChangedTopLevelStructure_ = false;
    lastLocalTopLevelRangeChange_ = {};
    // Saving is allowed for a dirty, subsequently locked document too. This
    // internal normalization does not temporarily unlock user editing.
    if (tryApplyTopLevelLocalEdit(prefix, prefix + delta.removedText.size(), delta.insertedText, true, {})) {
      emit documentLocallyEdited(prefix, delta.removedText.size(), delta.insertedText);
    } else {
      parseAndStore(text, true);
      emit documentTextChanged(text);
    }
    undoStack_.push(EditTransaction(EditTransaction::Kind::ReplaceDocumentText, {}, SourceTextCommand{delta}));
    emit savedTextNormalized();
  }
  undoStack_.markClean();
  document_.setModified(false);
}

void muffin::DocumentSession::updateFromEditor(QString text) {
  applyMarkdownText(std::move(text));
}

void muffin::DocumentSession::setEditingReadOnly(bool readOnly) {
  if (editingReadOnly_ == readOnly)
    return;
  cancelBatch();
  editingReadOnly_ = readOnly;
  emit editingAvailabilityChanged(isEditingAllowed());
}

bool muffin::DocumentSession::applyMarkdownText(QString text, QVector<qsizetype> demoteAtOffsets) {
  if (!isEditingAllowed())
    return false;
  parseAndStore(std::move(text), true, std::move(demoteAtOffsets));
  emit documentTextChanged(document_.markdownText().toString());
  return true;
}

bool muffin::DocumentSession::isAsyncParseInProgress() const {
  return asyncParsePending_;
}

bool muffin::DocumentSession::isOpenInProgress() const {
  return asyncParsePending_ || openConfirmationPending_;
}

void muffin::DocumentSession::setOpenConfirmationPending(bool pending) {
  if (openConfirmationPending_ == pending)
    return;
  openConfirmationPending_ = pending;
  emit parseBusy(isOpenInProgress());
}

muffin::TextEditResult muffin::DocumentSession::applyTextEdit(qsizetype sourceStart, qsizetype removedLength,
                                                              QString insertedText,
                                                              QVector<LocalEditNodeHint> nodeHints,
                                                              PendingMarkerEdit markers) {
  // Reject edits before touching history or parseGeneration_. During an async open the current
  // document is still the old buffer; superseding the worker here would discard the opened file.
  if (!isEditingAllowed()) {
    warnLocalEditRejected(editingReadOnly_ ? "editing locked" : "async open in progress", sourceStart,
                          sourceStart >= 0 && removedLength >= 0 ? sourceStart + removedLength : qsizetype(-1),
                          insertedText.size(), document_.pieceText().size());
    return TextEditResult::Rejected;
  }
  cancelBatch();
  lastChangeWasBatch_ = false;
  ++parseGeneration_; // record this edit as a state change (no in-flight worker remains to supersede)
  lastLocalEditChangedTopLevelStructure_ = false;
  lastLocalTopLevelRangeChange_ = {};
  if (sourceStart < 0 || removedLength < 0 || sourceStart + removedLength > document_.pieceText().size()) {
    warnLocalEditRejected("invalid text delta range", sourceStart,
                          sourceStart >= 0 && removedLength >= 0 ? sourceStart + removedLength : qsizetype(-1),
                          insertedText.size(), document_.pieceText().size());
    return TextEditResult::Rejected;
  }
  if (tryApplyTopLevelLocalEdit(sourceStart, sourceStart + removedLength, insertedText, true, nodeHints, {}, markers)) {
    emit documentLocallyEdited(sourceStart, removedLength, insertedText);
    qCDebug(sessionPerf).nospace() << "localEdit.applied start=" << sourceStart << " removedLen=" << removedLength
                                   << " insertedLen=" << insertedText.size();
    return TextEditResult::AppliedLocally;
  }
  qCDebug(sessionPerf).nospace() << "localEdit.rejected start=" << sourceStart << " removedLen=" << removedLength
                                 << " insertedLen=" << insertedText.size() << " -> full reparse";
  lastLocalEditChangedTopLevelStructure_ = false;
  lastLocalTopLevelRangeChange_ = {};
  // The slice parser could not take the edit on its own: it reaches into a construct whose context
  // lies outside the touched top-level blocks. The whole document is re-parsed instead.
  auto offsets = pendingMarkersAfterEdit(document_.pieceText(), pendingMarkerOffsets_, sourceStart, removedLength,
                                         insertedText, markers);
  QString text = document_.markdownText().toString();
  const bool singleLine = staysOnOneLine(QStringView(text).mid(sourceStart, removedLength), insertedText);
  text.replace(sourceStart, removedLength, insertedText);
  if (!markers.restoreOffsets && singleLine) {
    const qsizetype edited = pendingBlockMarkerOffset(text, sourceStart, markers.deferThematicBreak);
    if (edited >= 0)
      offsets.append(edited);
  }
  parseAndStore(std::move(text), true, std::move(offsets));
  emit documentTextChanged(document_.markdownText().toString());
  return TextEditResult::Reparsed;
}

muffin::TextEditResult muffin::DocumentSession::applyTableSnapshot(NodeId tableId, int tableIndex,
                                                                   const MarkdownNode& tableSnapshot) {
  if (!isEditingAllowed()) {
    return TextEditResult::Rejected; // 锁定编辑: table structure/content changes are user edits
  }
  if (tableSnapshot.type() != BlockType::Table) {
    return TextEditResult::Rejected;
  }

  MarkdownNode* currentTable = tableByIdOrIndex(document_, tableId, tableIndex);
  if (!currentTable) {
    return TextEditResult::Rejected;
  }

  const SourceRange range = currentTable->sourceRange();
  if (range.byteStart < 0 || range.byteEnd < range.byteStart || range.byteEnd > document_.pieceText().size()) {
    return TextEditResult::Rejected;
  }

  MarkdownSerializer serializer;
  const QString replacementText = serializer.serializeBlock(tableSnapshot);
  QVector<LocalEditNodeHint> nodeHints{
      LocalEditNodeHint{tableId.isValid() ? tableId : currentTable->id(), range.byteStart, BlockType::Table}};
  return applyTextEdit(range.byteStart, range.byteEnd - range.byteStart, replacementText, std::move(nodeHints));
}

muffin::TextEditResult muffin::DocumentSession::applyNodeSnapshot(NodeId nodeId, BlockType nodeType, int nodeIndex,
                                                                  const MarkdownNode& nodeSnapshot) {
  if (!isEditingAllowed()) {
    return TextEditResult::Rejected; // 锁定编辑: block rewrites are user edits
  }
  if (nodeType == BlockType::Unknown || nodeSnapshot.type() != nodeType) {
    return TextEditResult::Rejected;
  }

  MarkdownNode* currentNode = nodeByIdOrTypeIndex(document_, nodeId, nodeType, nodeIndex);
  if (!currentNode) {
    return TextEditResult::Rejected;
  }

  const SourceRange range = fullBlockSourceRange(*currentNode, document_.markdownText());
  if (range.byteStart < 0 || range.byteEnd < range.byteStart || range.byteEnd > document_.pieceText().size()) {
    return TextEditResult::Rejected;
  }

  MarkdownSerializer serializer;
  const QString replacementText = serializer.serializeBlock(nodeSnapshot);
  QVector<LocalEditNodeHint> nodeHints{
      LocalEditNodeHint{nodeId.isValid() ? nodeId : currentNode->id(), range.byteStart, nodeType}};
  return applyTextEdit(range.byteStart, range.byteEnd - range.byteStart, replacementText, std::move(nodeHints));
}

muffin::TextEditResult muffin::DocumentSession::applyInsertedNode(NodeId nodeId, BlockType nodeType,
                                                                  qsizetype sourceStart, qsizetype targetSourceOffset,
                                                                  qsizetype removedLength, QString insertedText) {
  if (!isEditingAllowed()) {
    return TextEditResult::Rejected; // 锁定编辑: node insertion/removal are user edits
  }
  if (!nodeId.isValid() || nodeType == BlockType::Unknown) {
    return TextEditResult::Rejected;
  }

  QVector<LocalEditNodeHint> nodeHints;
  if (!insertedText.isEmpty()) {
    nodeHints.push_back(LocalEditNodeHint{nodeId, targetSourceOffset, nodeType});
  }
  return applyTextEdit(sourceStart, removedLength, std::move(insertedText), std::move(nodeHints));
}

void muffin::DocumentSession::parseAndStore(QString text, bool modified, QVector<qsizetype> demoteAtOffsets,
                                            bool async) {
  cancelBatch();
  lastChangeWasBatch_ = false;
  ++parseGeneration_; // any new parse supersedes an in-flight async worker
  if (async) {
    // The unpublished AST, text index and shared source slices have no QObject
    // affinity. Prepare them on the existing worker; only installation and
    // signals touch the GUI-owned document after the generation check.
    pendingText_ = text;
    pendingModified_ = modified;
    pendingDemoteAtOffsets_ = std::move(demoteAtOffsets);
    const ParseOptions options = parseOptions_;
    const bool collectPerformanceMetrics = fullParsePerformanceMetricsEnabled_;
    const auto demoteOffsets = pendingDemoteAtOffsets_;
    const auto generation = parseGeneration_;
    auto* watcher = new QFutureWatcher<std::shared_ptr<AsyncParseResult>>(this);
    connect(watcher, &QFutureWatcher<std::shared_ptr<AsyncParseResult>>::finished, this,
            [this, watcher, generation] { finishAsyncParse(watcher, generation); });
    asyncParsePending_ = true;
    emit parseBusy(true);
    watcher->setFuture(QtConcurrent::run([text = std::move(text), options, collectPerformanceMetrics,
                                          demoteOffsets]() mutable -> std::shared_ptr<AsyncParseResult> {
      muffin::diag::OpenPerfScope workerScope("open.worker");
      return prepareParse(PieceTable(std::move(text)), options, demoteOffsets, collectPerformanceMetrics);
    }));
    return;
  }
  const auto generation = parseGeneration_;
  const bool replacedAsync = std::exchange(asyncParsePending_, false);
  pendingText_.clear();
  pendingDemoteAtOffsets_.clear();
  PerfTimer perf("session.fullParse");
  const auto sharedText = std::make_shared<const QString>(text);
  const auto sourceChange = SourceTextChange::between(markdownText(), *sharedText);
  ParseResult result;
  {
    PerfTimer parsePerf("session.parse");
    result = parser_.parseDocumentShared(sharedText, parseOptions_, fullParsePerformanceMetricsEnabled_);
  }
  lastParseElapsedMs_ = result.elapsedMs;
  lastFullParsePerformanceMetrics_ = std::move(result.performanceMetrics);
  lastParseWasLocalEdit_ = false;
  lastLocalEditChangedTopLevelStructure_ = false;
  lastLocalTopLevelRangeChange_ = {};
  {
    PerfTimer buildPerf("session.buildDocument");
    document_.setMarkdownText(std::move(text), std::move(result.root));
  }
  document_.setModified(modified);
  if (!demoteAtOffsets.isEmpty()) {
    demotePendingMarkersAtOffsets(document_.markdownText().toString(), document_.root(), demoteAtOffsets);
  }
  // Block-relative offsets: convert each top-level block's subtree to relative now that every
  // parse/demote pass has written absolute offsets. Runs once per full parse (not per keystroke).
  {
    PerfTimer relativizePerf("session.relativize");
    for (const auto& child : document_.root().children()) {
      if (child) {
        child->bindSharedInlineText(sharedText);
        child->relativizeDescendants();
      }
    }
  }
  pendingMarkerOffsets_ = collectPendingMarkerOffsets(QStringView(*sharedText), document_.root());
  if (!sourceChange.edits.isEmpty())
    emit sourceTextChanged(sourceChange);
  if (generation != parseGeneration_)
    return;
  emit parsed(lastParseElapsedMs_);
  if (replacedAsync && generation == parseGeneration_)
    emit parseBusy(isOpenInProgress());
}

void muffin::DocumentSession::finishAsyncParse(QFutureWatcher<std::shared_ptr<AsyncParseResult>>* watcher,
                                               quint64 generation) {
  muffin::diag::OpenPerfScope installScope("open.install");
  // Consume both successful and obsolete results. A finished watcher must not
  // keep an old AST/source alive for the lifetime of the session.
  auto prepared = watcher->future().takeResult();
  watcher->deleteLater();
  // A newer parse/edit may have landed while this worker ran; its result would clobber the live
  // document, so discard it. (The worker still ran to completion — cmark isn't cancellable.)
  if (generation != parseGeneration_) {
    return;
  }
  PerfTimer perf("session.fullParse");
  auto publishedText = std::exchange(pendingText_, {});
  const bool modified = pendingModified_;
  pendingDemoteAtOffsets_.clear();
  ParseResult& result = prepared->parsed;
  lastParseElapsedMs_ = result.elapsedMs;
  lastFullParsePerformanceMetrics_ = std::move(result.performanceMetrics);
  lastParseWasLocalEdit_ = false;
  lastLocalEditChangedTopLevelStructure_ = false;
  lastLocalTopLevelRangeChange_ = {};
  {
    PerfTimer buildPerf("session.buildDocument");
    auto retired = document_.installState(std::move(prepared->state));
    (void)QtConcurrent::run([retired = std::move(retired)] {});
  }
  if (generation != parseGeneration_)
    return; // A documentReset observer started a newer operation.
  document_.setModified(modified);
  if (generation != parseGeneration_)
    return;
  pendingMarkerOffsets_ = std::move(prepared->pendingMarkers);
  asyncParsePending_ = false;
  {
    muffin::diag::OpenPerfScope scope("open.publish");
    emit parsed(lastParseElapsedMs_);
    if (generation != parseGeneration_)
      return;
    emit documentTextChanged(std::move(publishedText));
    if (generation == parseGeneration_)
      emit parseBusy(isOpenInProgress());
  }
}

void muffin::DocumentSession::openDocumentAsync(QString text) {
  emit documentAboutToBeReplaced();
  // Async open: document_ isn't updated until finishAsyncParse, so documentTextChanged is emitted
  // there (not here) to avoid broadcasting stale text. filePath is set by the caller (FileController).
  parseAndStore(std::move(text), false, {}, /*async=*/true);
}

void muffin::DocumentSession::setParseOptions(ParseOptions options) {
  if (options == parseOptions_) {
    return;
  }
  parseOptions_ = options;
  if (openConfirmationPending_)
    return;
  if (isAsyncParseInProgress()) {
    // Preferences can change while a background tab is opening. Reparse its pending file,
    // rather than superseding that open with the previous (possibly empty) document buffer.
    parseAndStore(pendingText_, pendingModified_, pendingDemoteAtOffsets_, /*async=*/true);
    return;
  }
  // Re-parse in place, preserving the current text and modified flag. parseAndStore sets
  // lastParseWasLocalEdit_=false, so the rendered view rebuilds via the `parsed` signal.
  parseAndStore(document_.markdownText().toString(), document_.isModified(), pendingMarkerOffsets_);
}

bool muffin::DocumentSession::tryApplyTopLevelLocalEdit(qsizetype sourceStart, qsizetype sourceEnd,
                                                        const QString& replacementText, bool modified,
                                                        const QVector<LocalEditNodeHint>& nodeHints,
                                                        std::shared_ptr<LocalParseInput> prepared,
                                                        PendingMarkerEdit markers) {
  PerfTimer perf("session.localParse");
  const PieceTable& oldText = document_.pieceText(); // Phase 2a: read the piece-table, not the QString cache
  const QString removedText = oldText.mid(sourceStart, sourceEnd - sourceStart);
  TopLevelSlice slice = prepared ? prepared->slice
                                 : chooseTopLevelSlice(document_, sourceStart, sourceEnd,
                                                       isBlankLineStructuralEdit(removedText, replacementText),
                                                       replacementText.isEmpty());
  qCDebug(sessionPerf).nospace() << "slice.chosen first=" << slice.first << " count=" << slice.count << " src=["
                                 << slice.sourceStart << "," << slice.sourceEnd << "]";
  if (slice.first < 0 || slice.sourceStart < 0 || slice.sourceStart > sourceStart || slice.sourceEnd < sourceEnd ||
      slice.sourceEnd > oldText.size()) {
    warnLocalEditSliceRejected("could not choose a valid top-level slice", sourceStart, sourceEnd,
                               replacementText.size(), oldText.size(), slice);
    return false;
  }

  const qsizetype editDelta = replacementText.size() - (sourceEnd - sourceStart);
  const qsizetype nextSliceEnd = slice.sourceEnd + editDelta;
  const qsizetype nextTextSize = oldText.size() + editDelta;
  if (nextSliceEnd < slice.sourceStart || nextSliceEnd > nextTextSize) {
    warnLocalEditSliceRejected("edited slice would exceed updated document bounds", sourceStart, sourceEnd,
                               replacementText.size(), oldText.size(), slice);
    return false;
  }

  QString sliceMarkdown;
  ParseResult parsedSlice;
  {
    PerfTimer sliceParsePerf("session.local.sliceParse");
    if (prepared) {
      sliceMarkdown = std::move(prepared->markdown);
      parsedSlice = std::move(prepared->parsed);
    } else {
      sliceMarkdown = oldText.mid(slice.sourceStart, sourceStart - slice.sourceStart);
      sliceMarkdown += replacementText;
      sliceMarkdown += oldText.mid(sourceEnd, slice.sourceEnd - sourceEnd);
      if (slice.parseEnd > slice.sourceEnd) {
        sliceMarkdown += oldText.mid(slice.sourceEnd, slice.parseEnd - slice.sourceEnd);
      }
      ParseOptions sliceOptions = parseOptions_;
      sliceOptions.enableFrontMatter = slice.sourceStart == 0;
      parsedSlice = parser_.parseDocument(QStringView(sliceMarkdown), sliceOptions);
    }
  }
  if (!parsedSlice.root) {
    warnLocalEditSliceRejected("local slice parse produced no root node", sourceStart, sourceEnd,
                               replacementText.size(), oldText.size(), slice);
    return false;
  }

  if (slice.parseEnd > slice.sourceEnd) {
    const qsizetype spliceEnd = slice.sourceEnd - slice.sourceStart + editDelta;
    while (!parsedSlice.root->children().empty() &&
           parsedSlice.root->children().back()->sourceRange().byteStart >= spliceEnd) {
      parsedSlice.root->detachChild(parsedSlice.root->children().size() - 1);
    }
    for (const auto& child : parsedSlice.root->children()) {
      if (child->sourceRange().byteEnd > spliceEnd) {
        // The edit changed the parse beyond this window (for example removing
        // an opening fence's newline). Let the caller take the full parse path.
        return false;
      }
    }
  }

  // Lazy markers: keep a still-incomplete list bullet / fence / math opener as a paragraph
  // instead of letting cmark snap it into a block while the user is mid-keystroke. Demote while
  // the freshly-parsed nodes are still SLICE-RELATIVE (they index into sliceMarkdown, which is
  // exactly the post-edit text of the slice region). The previous code shifted them to absolute
  // offsets first and then built a FULL-document postEditText copy to demote against — an O(doc)
  // cost on every keystroke. Demoting slice-relative nodes against sliceMarkdown is equivalent
  // (demotePendingMarkerToParagraph is frame-consistent: it only reads node.range against the
  // passed text) and avoids the copy.
  {
    PerfTimer demoteWalkPerf("session.local.demoteWalk");
    for (const auto& child : parsedSlice.root->children()) {
      if (child) {
        demotePendingMarkersInSubtree(sliceMarkdown, *child);
      }
    }
    auto offsets = pendingMarkersAfterEdit(oldText, pendingMarkerOffsets_, sourceStart, sourceEnd - sourceStart,
                                           replacementText, markers);
    if (!markers.restoreOffsets && markers.deferThematicBreak && staysOnOneLine(removedText, replacementText)) {
      const qsizetype edited = pendingBlockMarkerOffset(sliceMarkdown, sourceStart - slice.sourceStart, true);
      if (edited >= 0)
        offsets.append(slice.sourceStart + edited);
    }
    demotePendingMarkersAtOffsets(sliceMarkdown, *parsedSlice.root, offsets, slice.sourceStart, nextSliceEnd);
  }
  if (!reuseFootnoteBindings(document_, slice, *parsedSlice.root))
    return false;
  const QVector<qsizetype> slicePendingMarkerOffsets =
      collectPendingMarkerOffsets(QStringView(sliceMarkdown), *parsedSlice.root);
  const auto sharedSliceText = std::make_shared<const QString>(sliceMarkdown);

  std::vector<std::unique_ptr<MarkdownNode>> replacements;
  int sliceLineDelta;
  {
    PerfTimer lineProbe("session.local.lineForOffset");
    // oldText == document_.markdownText() here (replaceTopLevelRange has not run yet), and
    // document_.lineOffsets() is maintained incrementally against that exact text via applyEdit on
    // every edit — so the cache answers in O(log n) instead of an O(offset) scan of oldText that
    // dominated per-keystroke cost near the end of a large document (~64ms@50MB).
    sliceLineDelta = document_.lineOffsets().lineForOffset(slice.sourceStart) - 1;
  }
  while (!parsedSlice.root->children().empty()) {
    auto child = parsedSlice.root->detachChild(0);
    // Block-relative offsets: relativize this block's descendants while its own range is still
    // SLICE-RELATIVE (the base is the block's slice-relative byteStart), THEN absolutize the
    // block's own range. Descendants stay relative-to-block; sourceRange() resolves them to
    // absolute via the block's now-absolute byteStart.
    child->bindSharedInlineText(sharedSliceText);
    child->relativizeDescendants();
    SourceRange own = child->sourceRange(); // detached top-level block: stored, slice-relative
    if (own.byteStart >= 0 && own.byteEnd >= own.byteStart) {
      own.byteStart += slice.sourceStart;
      own.byteEnd += slice.sourceStart;
    }
    if (own.lineStart > 0) {
      own.lineStart += sliceLineDelta;
    }
    if (own.lineEnd > 0) {
      own.lineEnd += sliceLineDelta;
    }
    child->setSourceRange(own);
    replacements.push_back(std::move(child));
  }
  // For a pure insertion after an existing block, drop the context-dependent leading VEP the
  // isolated slice parse synthesized from its own leading blank line (see
  // stripLeadingVirtualEmptyParagraphsForInsertion). Slices that replace real blocks (count > 0)
  // or start at the document root (slice.first == 0) keep their VEPs — those are anchored to real
  // content or document start, not to a neighbor the slice can't see.
  if (slice.count == 0 && slice.first > 0) {
    stripSeparatorVirtualEmptyParagraphs(replacements);
  }
  // When the slice started at editStart because the preceding block was skipped (its trailing
  // newlines were touched by the deletion), any leading VEP in the replacements is a separator
  // artifact synthesized from residual whitespace after the removed block — not intended content.
  // The skipped block is the real preceding content, so drop the leading VEP(s).
  if (slice.startsAtEditStart) {
    while (!replacements.empty() && isVirtualEmptyParagraph(*replacements.front())) {
      replacements.erase(replacements.begin());
    }
  }
  inheritIdsForUnchangedTopLevelBlocks(document_, slice, replacements, sourceStart, sourceEnd, editDelta);
  applyNodeHints(document_, replacements, nodeHints);
  const qsizetype replacementCount = static_cast<qsizetype>(replacements.size());
  lastLocalEditChangedTopLevelStructure_ =
      topLevelStructureChanged(document_.root().children(), slice.first, slice.count, replacements);

  {
    PerfTimer shiftSuffixPerf("session.local.shiftSuffix");
    const int editLineDelta =
        countNewlines(QStringView(replacementText)) - countNewlines(oldText.mid(sourceStart, sourceEnd - sourceStart));
    const qsizetype firstFollowing = slice.first + slice.count;
    const auto& existingBlocks = document_.root().children();
    // Descendants are block-relative and invariant. The implicit position tree applies this
    // suffix delta lazily in O(log n), including across later top-level insert/remove splices.
    document_.shiftTopLevelSuffix(firstFollowing, editDelta, editLineDelta);
    qCDebug(sessionPerf).nospace() << "session.local.shiftSuffixCount n="
                                   << (static_cast<qsizetype>(existingBlocks.size()) - firstFollowing);
  }

  QVector<qsizetype> nextPendingMarkerOffsets;
  nextPendingMarkerOffsets.reserve(pendingMarkerOffsets_.size() + slicePendingMarkerOffsets.size());
  for (const qsizetype offset : pendingMarkerOffsets_) {
    if (offset < slice.sourceStart) {
      nextPendingMarkerOffsets.push_back(offset);
    } else if (offset >= slice.sourceEnd) {
      nextPendingMarkerOffsets.push_back(offset + editDelta);
    }
  }
  for (const qsizetype offset : slicePendingMarkerOffsets) {
    nextPendingMarkerOffsets.push_back(slice.sourceStart + offset);
  }
  std::sort(nextPendingMarkerOffsets.begin(), nextPendingMarkerOffsets.end());
  nextPendingMarkerOffsets.erase(std::unique(nextPendingMarkerOffsets.begin(), nextPendingMarkerOffsets.end()),
                                 nextPendingMarkerOffsets.end());
  pendingMarkerOffsets_ = std::move(nextPendingMarkerOffsets);

  document_.replaceTopLevelRange(slice.first, slice.count, std::move(replacements), sourceStart, sourceEnd,
                                 replacementText);
  lastLocalTopLevelRangeChange_ = {slice.first, slice.count, replacementCount, document_.revision()};
  document_.setModified(modified);
  lastParseElapsedMs_ = parsedSlice.elapsedMs;
  lastParseWasLocalEdit_ = true;
  const auto committedRevision = document_.revision();
  emit sourceTextChanged(SourceTextChange{{{sourceStart, sourceEnd - sourceStart, replacementText.size()}}});
  if (document_.revision() == committedRevision)
    emit parsed(lastParseElapsedMs_);
  return true;
}
