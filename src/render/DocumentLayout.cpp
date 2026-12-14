#include "render/DocumentLayout.h"
#include "theme/MarkdownFlow.h"
#include "diagnostics/ThemePerformance.h"
#include "diagnostics/ScopedPerfProbe.h"
#include <QScopedValueRollback>

#include "blocks/code/CodeFenceScrollController.h"
#include "render/BlockLayoutBuilder.h"
#include "theme/CssContent.h"
#include "theme/CssStyleDebug.h"
#include "theme/NodeCssElement.h"

#include <QElapsedTimer>
#include "render/TextLayout.h"
#include <QLoggingCategory>
#include <QtConcurrentRun>

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>

namespace muffin {
namespace {

Q_LOGGING_CATEGORY(layoutPerf, "muffin.perf", QtWarningMsg)
Q_LOGGING_CATEGORY(layoutDetailPerf, "muffin.perf.detail", QtWarningMsg)

struct RebuildPerfStats {
  qint64 totalNs = 0;
  qint64 buildNs = 0;
  qint64 indexNs = 0;
  qint64 paragraphNs = 0;
  qint64 headingNs = 0;
  qint64 listNs = 0;
  qint64 blockQuoteNs = 0;
  qint64 codeFenceNs = 0;
  qint64 htmlNs = 0;
  qint64 mathNs = 0;
  qint64 tableNs = 0;
  qint64 otherNs = 0;
  qsizetype paragraphCount = 0;
  qsizetype headingCount = 0;
  qsizetype listCount = 0;
  qsizetype blockQuoteCount = 0;
  qsizetype codeFenceCount = 0;
  qsizetype htmlCount = 0;
  qsizetype mathCount = 0;
  qsizetype tableCount = 0;
  qsizetype otherCount = 0;

  void addBlock(BlockType type, qint64 elapsedNs) {
    switch (type) {
    case BlockType::Paragraph:
      paragraphNs += elapsedNs;
      ++paragraphCount;
      break;
    case BlockType::Heading:
      headingNs += elapsedNs;
      ++headingCount;
      break;
    case BlockType::List:
      listNs += elapsedNs;
      ++listCount;
      break;
    case BlockType::BlockQuote:
      blockQuoteNs += elapsedNs;
      ++blockQuoteCount;
      break;
    case BlockType::FrontMatter:
      codeFenceNs += elapsedNs;
      ++codeFenceCount;
      break;
    case BlockType::CodeFence:
      codeFenceNs += elapsedNs;
      ++codeFenceCount;
      break;
    case BlockType::HtmlBlock:
      htmlNs += elapsedNs;
      ++htmlCount;
      break;
    case BlockType::MathBlock:
      mathNs += elapsedNs;
      ++mathCount;
      break;
    case BlockType::Table:
      tableNs += elapsedNs;
      ++tableCount;
      break;
    case BlockType::LinkDefinition:
    case BlockType::FootnoteDefinition:
      paragraphNs += elapsedNs;
      ++paragraphCount;
      break;
    default:
      otherNs += elapsedNs;
      ++otherCount;
      break;
    }
  }
};

qreal nsToMs(qint64 ns) {
  return ns / 1000000.0;
}

void logTypeTiming(const char* label, qsizetype count, qint64 elapsedNs) {
  if (count <= 0) {
    return;
  }
  qCDebug(layoutPerf).nospace() << "layout.rebuild." << label << " count=" << count << " total=" << nsToMs(elapsedNs)
                                << " ms avg=" << nsToMs(elapsedNs) / count << " ms";
}

void logRebuildPerf(const RebuildPerfStats& stats, qreal viewportWidth, qreal pageWidth, qreal totalHeight) {
  if (!layoutPerf().isDebugEnabled()) {
    return;
  }
  const qsizetype blockCount = stats.paragraphCount + stats.headingCount + stats.listCount + stats.blockQuoteCount +
                               stats.codeFenceCount + stats.htmlCount + stats.mathCount + stats.tableCount +
                               stats.otherCount;
  qCDebug(layoutPerf).nospace() << "layout.rebuild.summary blocks=" << blockCount << " total=" << nsToMs(stats.totalNs)
                                << " ms build=" << nsToMs(stats.buildNs) << " ms index=" << nsToMs(stats.indexNs)
                                << " ms viewportWidth=" << viewportWidth << " pageWidth=" << pageWidth
                                << " totalHeight=" << totalHeight;
  logTypeTiming("paragraph", stats.paragraphCount, stats.paragraphNs);
  logTypeTiming("heading", stats.headingCount, stats.headingNs);
  logTypeTiming("list", stats.listCount, stats.listNs);
  logTypeTiming("blockquote", stats.blockQuoteCount, stats.blockQuoteNs);
  logTypeTiming("codeFence", stats.codeFenceCount, stats.codeFenceNs);
  logTypeTiming("html", stats.htmlCount, stats.htmlNs);
  logTypeTiming("math", stats.mathCount, stats.mathNs);
  logTypeTiming("table", stats.tableCount, stats.tableNs);
  logTypeTiming("other", stats.otherCount, stats.otherNs);
}

// Prototype-only spacing-after (no per-node structural cascade). Single source of truth shared by
// spacingAfterBlock(fast) AND recomputeTotalHeight (which has no live node, only the slot's
// type/level), so the lazy estimate, the promote-slot recompute, and the structural rebuild all
// agree on the trailing gap — no scrollbar jump when the last block promotes into view.
qreal spacingAfterBlockPrototype(BlockType type, int headingLevel, const RenderTheme& theme, qreal containingWidth) {
  const QMarginsF css = theme.blockMargin(type, headingLevel, nullptr, containingWidth);
  switch (type) {
  case BlockType::Paragraph:
  case BlockType::Heading:
  case BlockType::BlockQuote:
  case BlockType::CodeFence:
  case BlockType::FrontMatter:
  case BlockType::Table:
  case BlockType::List:
    return css.bottom();
  default:
    return theme.blockSpacing(); // Native objects outside the CSS box pipeline.
  }
}

qreal spacingAfterBlock(const MarkdownNode& node, const RenderTheme& theme, bool fast, qreal containingWidth) {
  if (node.type() == BlockType::HtmlBlock && theme.markdownFlow(node)->container(node))
    return theme.blockMargin(node.type(), 0, &node, containingWidth).bottom();
  // `fast` (Lazy estimate path) resolves the prototype style only — skips the per-node structural
  // cascade, which is the difference between an O(n) and O(n²) rebuild on a flat block list.
  if (fast) {
    return spacingAfterBlockPrototype(node.type(), node.headingLevel(), theme, containingWidth);
  }
  return !cssTagForNode(node).isEmpty()
             ? theme.blockMargin(node.type(), node.headingLevel(), &node, containingWidth).bottom()
             : theme.blockSpacing();
}

qreal spacingBeforeBlock(const MarkdownNode& node, const RenderTheme& theme, qreal, bool fast, qreal containingWidth) {
  return theme.blockMargin(node.type(), node.headingLevel(), fast ? nullptr : &node, containingWidth).top();
}

bool hasCssBlockMargin(const MarkdownNode& node, const RenderTheme& theme, bool fast = false) {
  return theme.hasBlockMargin(node.type(), node.headingLevel(), fast ? nullptr : &node);
}

qreal spacingBetweenBlocks(const MarkdownNode& prev, const MarkdownNode& next, const RenderTheme& theme, bool fast,
                           qreal containingWidth) {
  const qreal after = spacingAfterBlock(prev, theme, fast, containingWidth);
  const qreal before = spacingBeforeBlock(next, theme, theme.topMargin() + 1.0, fast, containingWidth);
  // CSS adjacent vertical margins collapse: the gap is the larger positive margin,
  // not bottom+top. Keep the legacy additive rhythm only for blocks with no CSS
  // margins at all.
  if (hasCssBlockMargin(prev, theme, fast) || hasCssBlockMargin(next, theme, fast)) {
    return qMax<qreal>(0, qMax(after, before)) + qMin<qreal>(0, qMin(after, before));
  }
  return after + before;
}

// Where the next sibling block starts after `built`, using STRUCTURAL (per-node) CSS
// spacing. Shared by rebuildBlock and promoteSlot so a block lands at the same Y whether
// it was promoted (lazy estimate → visible) or rebuilt (interaction). The Lazy estimate
// positions off-screen blocks with prototype spacing (fast=true); without this shared
// formula, promoteSlot left the promoted block's gap at the prototype value while
// rebuildBlock recomputed it structurally — so clicking a paragraph snapped the gap and
// shifted the suffix (the visible "bottom margin jumps" effect). Snapping to structural
// here, inside the caller's viewport pin, makes promotion and rebuild agree → no jump.
qreal nextTopAfterBuild(const MarkdownNode& node, const BlockLayout& built, const MarkdownNode* nextSibling,
                        const RenderTheme& theme, qreal containingWidth) {
  if (nextSibling) {
    return built.rect().bottom() + spacingBetweenBlocks(node, *nextSibling, theme, false, containingWidth);
  }
  return built.rect().bottom() + spacingAfterBlock(node, theme, false, containingWidth);
}

struct PageMetrics {
  qreal outerLeft = 0;
  qreal outerWidth = 0;
  qreal contentLeft = 0;
  qreal contentWidth = 0;
};

PageMetrics pageMetricsFor(const RenderTheme& theme, qreal viewportWidth) {
  const QMarginsF padding = theme.pagePadding();
  const bool cssPageBox =
      theme.hasDocumentCss() || !padding.isNull() || theme.pageBorderRadius() > 0.0 || theme.pageBorderWidth() > 0.0;
  // The card's horizontal gap to the viewport edge is the theme's OWN #write
  // margin — this is what `margin: 0 auto` means: the column fills the window
  // up to its max-width (margin 0 → no app-imposed gutter), and a theme that
  // declares a real margin (e.g. mist-blue's 32px) gets that as its minimum
  // gap. A fixed 32px app gutter (the previous behaviour) made the column
  // narrower than intended and pushed text further from the edges than the theme
  // asked for — the "huge L/R margins" on a margin-0 theme versus the tight 0 it specified.
  const QMarginsF margin = theme.pageMargin();
  const qreal horizontalInset =
      cssPageBox ? qMax(margin.left(), margin.right()) : qMin<qreal>(64.0, qMax<qreal>(16.0, viewportWidth * 0.08));
  const qreal maxOuter = qMax<qreal>(1.0, viewportWidth - horizontalInset * 2.0);
  const qreal border = theme.pageBorderWidth();
  const qreal extras = padding.left() + padding.right() + border * 2;
  const qreal outerWidth =
      qMin(theme.pageWidth() + (theme.hasDocumentCss() && !theme.pageUsesBorderBox() ? extras : 0.0), maxOuter);
  const qreal outerLeft = cssPageBox ? qMax<qreal>(0.0, (viewportWidth - outerWidth) / 2.0)
                                     : qMax<qreal>(16.0, (viewportWidth - outerWidth) / 2.0 - 12.0);
  const qreal contentLeft = outerLeft + border + padding.left();
  const qreal contentWidth = qMax<qreal>(1.0, outerWidth - extras);
  return {outerLeft, outerWidth, contentLeft, contentWidth};
}

// A paragraph that already serves as the "append content here" target: one
// with no inline content at all. This is checked on the inline set (via
// InlineLayout::isEmpty), not on flattened plain text — a paragraph holding
// only an image with empty alt text flattens to empty text but is real content,
// so the virtual trailing append line below it must still appear.
bool isTrailingEmptyParagraph(const BlockLayout& block) {
  if (block.type() != BlockType::Paragraph) {
    return false;
  }
  const InlineLayout* inlineLayout = block.inlineLayout();
  return inlineLayout == nullptr || inlineLayout->isEmpty();
}

// Vertical space reserved for the virtual trailing paragraph below the last
// block. Suppressed when the last block is itself an empty paragraph. When the
// last block is not yet promoted (lazy), we cannot check its inline set, so we
// return the default non-zero trailing — conservative and self-correcting once
// it scrolls into view and is measured.
qreal trailingHeightForLastBlock(const BlockLayout* lastBlock, const RenderTheme& theme) {
  if (lastBlock && isTrailingEmptyParagraph(*lastBlock)) {
    return 0.0;
  }
  return DocumentLayout::trailingSpaceForVirtualParagraph(theme);
}

qreal totalHeightAfterBlock(qreal contentEnd, const BlockLayout* lastBlock, const RenderTheme& theme) {
  const auto margin = theme.pageMargin(), padding = theme.pagePadding();
  return qMax(contentEnd + padding.bottom() + margin.bottom() + trailingHeightForLastBlock(lastBlock, theme),
              margin.top() + padding.top() + padding.bottom() + margin.bottom());
}

} // namespace

QRectF DocumentLayout::trailingParagraphCursorRect(const BlockLayout& lastBlock, const RenderTheme& theme,
                                                   qreal pageLeft) {
  const qreal lineHeight = TextFontMetrics(theme.paragraphFont()).height();
  const qreal x = pageLeft > 0 ? pageLeft : lastBlock.rect().left();
  return QRectF(x, lastBlock.rect().bottom() + theme.blockSpacing(), 1.0, lineHeight);
}

qreal DocumentLayout::trailingSpaceForVirtualParagraph(const RenderTheme& theme) {
  return theme.blockSpacing() + TextFontMetrics(theme.paragraphFont()).height();
}

void DocumentLayout::rebuild(const MarkdownDocument& document, const RenderTheme& theme, qreal viewportWidth,
                             QString documentPath) {
  rebuild(document, theme, viewportWidth, SelectionRange(), std::move(documentPath));
}

void DocumentLayout::rebuild(const MarkdownDocument& document, const RenderTheme& theme, qreal viewportWidth,
                             SelectionRange selection, QString documentPath) {
  rebuild(document, theme, viewportWidth, std::move(selection), std::move(documentPath), BuildPolicy::Eager);
}

void DocumentLayout::rebuild(const MarkdownDocument& document, const RenderTheme& theme, qreal viewportWidth,
                             SelectionRange selection, QString documentPath, BuildPolicy policy) {
  ThemePerfScope performance(ThemePerfStage::Layout);
  auto task = rebuildSteps(document, theme, viewportWidth, selection, std::move(documentPath), policy);
  task.resumeFor(-1);
}

CooperativeTask DocumentLayout::rebuildSteps(const MarkdownDocument& document, const RenderTheme& theme,
                                             qreal viewportWidth, SelectionRange selection, QString documentPath,
                                             BuildPolicy policy) {
  QElapsedTimer totalTimer;
  const bool collectPerf = layoutPerf().isDebugEnabled();
  if (collectPerf) {
    totalTimer.start();
  }

  // Navigation is independent of theme/fonts/viewport. Only reuse it for the
  // exact document generation; a reset can keep the same document address.
  const bool reuseIndex = (!flow_ || flow_->empty()) && document_ == &document &&
                          indexDocumentRoot_ == document.root().id() && indexDocumentRevision_ == document.revision() &&
                          slots_.size() == document.root().children().size();
  if (document_ != &document || indexDocumentRoot_ != document.root().id())
    imageResources_.clear();
  const bool reuseFormatting = incrementalFormatting_ && formattingRoot_ && document_ == &document;
  incrementalFormatting_ = false;
  formattingReuseStats_ = {};
  std::vector<BlockSlot> previousSlots;
  QHash<NodeId, size_t> previousIndices;
  if (reuseFormatting) {
    for (qsizetype i = 0; i < qsizetype(slots_.size()); ++i)
      ensureSlotDetailPosition(i);
    previousSlots = std::move(slots_);
    for (size_t i = 0; i < previousSlots.size(); ++i)
      previousIndices.insert(previousSlots[i].nodeId, i);
  }
  // Style snapshots and the sparse tree belong to this document generation.
  if (!resourceOnlyUpdate_ && !stylesPrepared_) {
    diag::ScopedPerfProbe perf("theme.invalidateStyles", layoutDetailPerf());
    theme.invalidateDocumentStyles();
  }
  styleDocumentRevision_ = document.revision();
  auto flowTask = theme.prepareMarkdownFlowSteps(document.root());
  while (flowTask.resumeFor(0))
    co_yield nullptr;
  flow_ = theme.markdownFlow(document.root());
  co_yield nullptr;
  document_ = &document;
  documentPath_ = std::move(documentPath);
  viewportWidth_ = viewportWidth;
  const auto environment = theme.documentCssEnvironment();
  cssViewport_ = QSizeF(environment.viewportWidth, environment.viewportHeight);
  buildPolicy_ = policy;
  selection_ = selection;

  {
    diag::ScopedPerfProbe perf("layout.release", layoutDetailPerf());
    layoutIndex_.clear();
    if (reuseIndex) {
      // Release old paint/layout owners promptly, including their raster cache.
      for (auto& slot : slots_)
        slot.detail.reset();
      positionIndex_.clearAdjustments();
    } else {
      slots_.clear();
      positionIndex_.reset(0);
      topLevelIndex_.clear();
      nestedToTopLevel_.clear();
      nestedIdsByTopLevel_.clear();
    }
  }
  ++viewportGeneration_;
  hasHtmlViewportUnits_ = false;

  const PageMetrics metrics = [&] {
    diag::ScopedPerfProbe perf("layout.pageMetrics", layoutDetailPerf());
    return pageMetricsFor(theme, viewportWidth);
  }();
  pageOuterLeft_ = metrics.outerLeft;
  pageOuterWidth_ = metrics.outerWidth;
  pageLeft_ = metrics.contentLeft;
  pageWidth_ = metrics.contentWidth;

  configureBuilder(selection, reuseFormatting);
  co_yield nullptr;
  // Full rebuild ⇒ recompute every heading's counter text from a clean document-order
  // walk. The build loop below then reads headingCounterText_ by NodeId.
  {
    diag::ScopedPerfProbe perf("layout.counters", layoutDetailPerf());
    auto counters = theme.resolveDocumentCounterSteps(document);
    for (;;) {
      bool pending;
      {
        ThemePerfScope performance(ThemePerfStage::Counters);
        pending = counters.resumeFor(0);
      }
      if (!pending)
        break;
      co_yield nullptr;
    }
    recomputeHeadingCounters(document, theme);
  }

  const auto children = flow_->children(document.root());
  co_yield nullptr;
  slots_.reserve(children.size());
  size_t slotCursor = 0;
  const auto storeSlot = [&](BlockSlot slot) {
    if (reuseIndex) {
      slot.positionToken = reuseFormatting ? previousSlots[slotCursor].positionToken : slots_[slotCursor].positionToken;
    }
    if (slotCursor < slots_.size())
      slots_[slotCursor] = std::move(slot);
    else
      slots_.push_back(std::move(slot));
    ++slotCursor;
  };
  const auto* rootStyle = theme.elementStyle(QStringLiteral("#write"));
  formattingRoot_ = rootStyle && rootStyle->layout.establishesFormattingContext();
  formattingHeight_ = 0;

  RebuildPerfStats perf;
  qreal estimateMs = 0.0;

  const QMarginsF pagePadding = theme.pagePadding();
  const QMarginsF pageMargin = theme.pageMargin();
  qreal cursorY = pageMargin.top() + pagePadding.top();
  if (formattingRoot_) {
    auto container = *rootStyle;
    const qreal zoom = theme.zoomPercent() / 100.0;
    container.layout.scaleLengths(zoom);
    std::vector<CssFormattingItem> items;
    for (const auto& child : children) {
      items.push_back(builder_.formattingItem(*child, theme, pageWidth_));
      co_yield nullptr;
    }
    const auto usedRoot = theme.elementBoxStyle(QStringLiteral("#write"), nullptr, pageOuterWidth_);
    const auto rootInset = LayoutBox::insets(usedRoot);
    container.box = usedRoot;
    const qreal rootHeight =
        usedRoot.heightLength.status == CssLengthStatus::Valid && !usedRoot.heightLength.hasPercentage
            ? qMax<qreal>(0, usedRoot.heightLength.px - (usedRoot.borderBox ? rootInset.top() + rootInset.bottom() : 0))
            : -1;
    for (auto& previous : previousSlots)
      builder_.retainLayouts(previous.detail);
    const auto formatted = builder_.solveFormatting({}, container, items, pageWidth_, rootHeight);
    formattingHeight_ = formatted.size.height();
    for (size_t i = 0; i < children.size(); ++i) {
      const auto allocation = formatted.items[i].translated(pageLeft_, cursorY);
      const auto old = previousIndices.constFind(children[i]->id());
      const auto* previous = old == previousIndices.cend() ? nullptr : previousSlots[old.value()].detail.get();
      auto block = builder_.buildAllocated(*children[i], theme, allocation, formatted.containingWidths[i], 0,
                                           formatted.inheritedGrids[i]);
      if (previous && block.get() == previous)
        ++formattingReuseStats_.reusedBlocks;
      else
        ++formattingReuseStats_.builtBlocks;
      BlockSlot slot;
      slot.nodeId = children[i]->id();
      slot.type = children[i]->type();
      slot.top = block->rect().top();
      slot.height = block->height();
      slot.measured = true;
      slot.detailLeft = pageLeft_;
      slot.viewportGeneration = viewportGeneration_;
      indexLayoutBlock(*block);
      slot.detail = std::move(block);
      storeSlot(std::move(slot));
      co_yield nullptr;
    }
  } else if (policy == BuildPolicy::Lazy) {
    diag::ScopedPerfProbe perf("layout.skeleton", layoutDetailPerf());
    QElapsedTimer estTimer;
    if (collectPerf) {
      estTimer.start();
    }
    const MarkdownNode* previous = nullptr;
    for (const auto& child : children) {
      cursorY += previous ? spacingBetweenBlocks(*previous, *child, theme, /*fast=*/true, pageWidth_)
                          : spacingBeforeBlock(*child, theme, cursorY, /*fast=*/true, pageWidth_);
      BlockLayoutBuilder::EstimateResult est;
      auto estimate = builder_.estimateHeightSteps(*child, theme, pageWidth_, est);
      while (estimate.resumeFor(0))
        co_yield nullptr;
      BlockSlot slot;
      slot.nodeId = child->id();
      slot.type = child->type();
      slot.top = cursorY;
      slot.height = est.height;
      slot.measured = false;
      slot.viewportGeneration = viewportGeneration_;
      cursorY += est.height;
      previous = child;
      storeSlot(std::move(slot));
      co_yield nullptr;
    }
    if (collectPerf) {
      estimateMs = nsToMs(estTimer.nsecsElapsed());
    }
  } else {
    const MarkdownNode* previous = nullptr;
    for (const auto& child : children) {
      cursorY += previous ? spacingBetweenBlocks(*previous, *child, theme, false, pageWidth_)
                          : spacingBeforeBlock(*child, theme, cursorY, false, pageWidth_);
      QElapsedTimer buildTimer;
      if (collectPerf) {
        buildTimer.start();
      }
      auto block = builder_.build(*child, theme, pageLeft_, cursorY, pageWidth_);
      if (collectPerf) {
        const qint64 elapsedNs = buildTimer.nsecsElapsed();
        perf.buildNs += elapsedNs;
        perf.addBlock(child->type(), elapsedNs);
      }
      BlockSlot slot;
      slot.nodeId = child->id();
      slot.type = child->type();
      slot.top = cursorY;
      slot.height = block->height();
      slot.measured = true;
      slot.detailLeft = pageLeft_;
      slot.viewportGeneration = viewportGeneration_;
      cursorY = block->rect().bottom();
      previous = child;
      indexLayoutBlock(*block);
      slot.detail = std::move(block);
      storeSlot(std::move(slot));
      co_yield nullptr;
    }
  }

  const auto measurementStats = builder_.finishFormattingPass();
  formattingReuseStats_.measurementHits = measurementStats.first;
  formattingReuseStats_.measurementMisses = measurementStats.second;
  formattingReuseStats_.reusedLayouts = builder_.reusedLayouts;
  formattingReuseStats_.builtLayouts = builder_.builtLayouts;
  formattingReuseStats_.reusedContexts = builder_.reusedContexts;
  formattingReuseStats_.solvedContexts = builder_.solvedContexts;
  {
    diag::ScopedPerfProbe perf("layout.positions", layoutDetailPerf());
    if (!reuseIndex) {
      positionIndex_.reset(0);
      for (auto& slot : slots_) {
        auto token = positionIndex_.makeToken();
        slot.positionToken = token.get();
        positionIndex_.replace(positionIndex_.size(), 0, std::move(token));
        co_yield nullptr;
      }
    }
  }
  {
    diag::ScopedPerfProbe perf("layout.documentIndex", layoutDetailPerf());
    if (!reuseIndex) {
      topLevelIndex_.clear();
      nestedToTopLevel_.clear();
      nestedIdsByTopLevel_.clear();
      for (qsizetype i = 0; i < qsizetype(children.size()); ++i) {
        const auto* child = children[size_t(i)];
        topLevelIndex_.insert(child->id(), slots_[size_t(i)].positionToken);
        auto nested = collectNestedSteps(*child, child->id());
        while (nested.resumeFor(0))
          co_yield nullptr;
        co_yield nullptr;
      }
    }
    indexDocumentRoot_ = document.root().id();
    indexDocumentRevision_ = document.revision();
  }
  viewportEstimateCursor_ = static_cast<qsizetype>(slots_.size());
  recomputeTotalHeight(theme);

  if (renderLayoutDebugLog().isDebugEnabled() && slots_.size() >= 5) {
    const QMarginsF pm = theme.blockMargin(BlockType::Paragraph, 0);
    const QMarginsF hm = theme.blockMargin(BlockType::Heading, 1);
    qCDebug(renderLayoutDebugLog).nospace()
        << "layout.theme zoom=" << theme.zoomPercent() << " fontPx=" << theme.fontSizePx()
        << " blockSpacing=" << theme.blockSpacing() << " paraMargin(top/bot)=" << pm.top() << "/" << pm.bottom()
        << " h1Margin(top/bot)=" << hm.top() << "/" << hm.bottom();
    const int n = qMin<int>(int(slots_.size()), 20);
    for (int i = 0; i < n; ++i) {
      const BlockSlot& sl = slots_[size_t(i)];
      qCDebug(renderLayoutDebugLog).nospace()
          << "layout.slot[" << i << "] type=" << static_cast<int>(sl.type) << " top=" << slotTop(i)
          << " h=" << sl.height << " bottom=" << (slotTop(i) + sl.height);
    }
  }

  if (collectPerf) {
    if (policy == BuildPolicy::Lazy) {
      qCDebug(layoutPerf).nospace() << "layout.estimate " << estimateMs << " ms";
      qCDebug(layoutPerf).nospace() << "layout.rebuild.summary blocks=" << slots_.size()
                                    << " total=" << nsToMs(totalTimer.nsecsElapsed())
                                    << " ms build=0 ms policy=lazy totalHeight=" << totalHeight_;
    } else {
      perf.totalNs = totalTimer.nsecsElapsed();
      logRebuildPerf(perf, viewportWidth_, pageWidth_, totalHeight_);
      builder_.dumpBuildBreakdown();
    }
  }
}

void DocumentLayout::setEditingHtmlBlock(NodeId id) {
  editingHtmlBlockId_ = id;
}

bool DocumentLayout::releaseDetails(int budgetMs) {
  QElapsedTimer timer;
  timer.start();
  while (!slots_.empty()) {
    auto* block = slots_.back().detail.get();
    if (block && !block->children().empty()) {
      // Containers may own most of a document. Release one leaf at a time,
      // including a partially built child left by a cancelled coroutine.
      while (block->children().back() && !block->children().back()->children().empty())
        block = block->children().back().get();
      block->children().pop_back();
    } else {
      slots_.pop_back();
    }
    if (timer.elapsed() >= budgetMs)
      return true;
  }
  // All Qt layout/paint owners have now been released on their owning thread.
  // The remaining document-sized indices contain only values and non-owning
  // node/token pointers. Reclaim them off-thread too; a final synchronous hash
  // or token-tree destructor would defeat the bounded detail release above.
  (void)QtConcurrent::run([positions = std::move(positionIndex_), top = std::move(topLevelIndex_),
                           nested = std::move(nestedToTopLevel_), nestedIds = std::move(nestedIdsByTopLevel_),
                           counters = std::move(headingCounterText_), toc = std::move(tocEntries_),
                           index = std::move(layoutIndex_), flow = std::move(flow_), blocks = std::move(slots_)] {});
  return false;
}

void DocumentLayout::setCodeFenceScroll(CodeFenceScrollController* controller) {
  codeFenceScroll_ = controller;
}

void DocumentLayout::setMermaidRenderCache(mermaid::editor::MermaidRenderCache* cache) {
  mermaidCache_ = cache;
}

void DocumentLayout::setMermaidSyncMode(bool sync) {
  mermaidSyncMode_ = sync;
}

CodeFenceScrollController* DocumentLayout::codeFenceScroll() const {
  return codeFenceScroll_;
}

bool DocumentLayout::relayoutForViewportWidth(const RenderTheme& theme, qreal viewportWidth, bool stylesChanged) {
  if (!document_ || slots_.empty()) {
    return false;
  }
  const PageMetrics metrics = pageMetricsFor(theme, viewportWidth);
  const auto environment = theme.documentCssEnvironment();
  const QSizeF cssViewport(environment.viewportWidth, environment.viewportHeight);
  const bool htmlViewportChanged =
      (hasHtmlViewportUnits_ || theme.hasInlineViewportUnits()) && cssViewport != cssViewport_;
  const bool reflow =
      stylesChanged || !qFuzzyCompare(metrics.contentWidth + 1.0, pageWidth_ + 1.0) || htmlViewportChanged;
  if (reflow) {
    const auto* rootStyle = theme.elementStyle(QStringLiteral("#write"));
    // A root flex/grid needs all sibling allocations together. Export/eager
    // layouts likewise retain their exact full-document geometry contract.
    if (buildPolicy_ != BuildPolicy::Lazy || formattingRoot_ || (flow_ && !flow_->empty()) ||
        (rootStyle && rootStyle->layout.establishesFormattingContext()))
      return false;
    ++viewportGeneration_;
    viewportEstimateCursor_ = 0;
    // Rewrapping unchanged nodes does not invalidate their CSS ancestry or
    // interaction recipes. Inline viewport lengths need fresh values, while
    // ordinary <kbd>/<br> markup leaves the Markdown style cache intact.
    if (stylesChanged)
      theme.invalidateDocumentStyles();
    else if (htmlViewportChanged)
      theme.invalidateInlineViewportStyles();
    configureBuilder(selection_);
    if (stylesChanged)
      recomputeHeadingCounters(*document_, theme);
  }
  cssViewport_ = cssViewport;
  viewportWidth_ = viewportWidth;
  pageOuterLeft_ = metrics.outerLeft;
  pageOuterWidth_ = metrics.outerWidth;
  pageLeft_ = metrics.contentLeft;
  pageWidth_ = metrics.contentWidth;
  // Absolute X/Y translations are applied on access, just like suffix shifts.
  // Neither centering nor rewrapping walks the full slot vector here.
  return true;
}

bool DocumentLayout::hasPendingViewportEstimates() const {
  return viewportEstimateCursor_ < static_cast<qsizetype>(slots_.size());
}

void DocumentLayout::refreshViewportEstimates(const RenderTheme& theme, int maxBlocks, int budgetMs) {
  if (!document_ || !hasPendingViewportEstimates())
    return;
  QElapsedTimer timer;
  timer.start();
  const auto& children = document_->root().children();
  int processed = 0;
  while (hasPendingViewportEstimates() && processed < maxBlocks) {
    const qsizetype i = viewportEstimateCursor_++;
    auto& slot = slots_[static_cast<size_t>(i)];
    const auto& node = *children[static_cast<size_t>(i)];
    const bool currentDetail = slot.detail && slot.viewportGeneration == viewportGeneration_;
    const qreal newTop =
        i > 0 ? slotTop(i - 1) + slotHeight(i - 1) +
                    spacingBetweenBlocks(*children[static_cast<size_t>(i - 1)], node, theme, !currentDetail, pageWidth_)
              : theme.pageMargin().top() + theme.pagePadding().top() +
                    spacingBeforeBlock(node, theme, 0, !currentDetail, pageWidth_);
    const qreal topDelta = newTop - slotTop(i);
    shiftSuffixFrom(i, topDelta);
    if (slot.viewportGeneration != viewportGeneration_) {
      if (slot.detail) {
        removeLayoutIndexFor(*slot.detail);
        slot.detail.reset();
      }
      const qreal oldHeight = slot.height;
      slot.height = builder_.estimateHeight(node, theme, pageWidth_).height;
      slot.measured = false;
      slot.viewportGeneration = viewportGeneration_;
      shiftSuffixFrom(i + 1, slot.height - oldHeight);
    }
    ++processed;
    if (timer.elapsed() >= budgetMs)
      break;
  }
  recomputeTotalHeight(theme);
}

DocumentLayout::BlockRebuildResult DocumentLayout::rebuildBlock(NodeId blockId, const MarkdownDocument& document,
                                                                const RenderTheme& theme, SelectionRange selection,
                                                                BlockUpdateReason reason) {
  diag::ScopedPerfProbe perf("layout.rebuildBlock", layoutDetailPerf());
  ThemePerfScope performance(ThemePerfStage::Layout);
  BlockRebuildResult result;
  if (!blockId.isValid() || document_ != &document || slots_.empty() || viewportWidth_ <= 0) {
    return result;
  }
  // Selection changes do not edit the AST or alter structural selectors. An
  // edit may arrive before its queued content refresh, so also check revision.
  const bool selectionOnly = reason == BlockUpdateReason::Selection && styleDocumentRevision_ == document.revision();
  // Source/preview switches must rebuild their representation even if the
  // selection is unchanged, while retaining the AST topology, styles and
  // measured surrounding blocks just like a selection-only update.
  const bool representationOnly =
      reason == BlockUpdateReason::Representation && styleDocumentRevision_ == document.revision();
  const bool renderOnly = selectionOnly || representationOnly;
  const bool contentUpdate = !renderOnly && !refreshingStyles_ && !resourceOnlyUpdate_;
  // A document with matched HTML boundaries borrows its slot list from the theme's flow. An edit
  // prepares the styles of the edited block the way it does for any other document, and the flow
  // follows the replaced block. That is a local edit: it keeps every boundary, so the slots still
  // follow. Anything else derives the styles and the flow of the whole document again, and the
  // slots are checked against it: a boundary that disappears or changes partner moves them.
  // The block asked for can be gone too: an edit replaces its block, and only one the caller named
  // keeps its id. Such an edit prepares the styles of the whole document.
  const bool borrowed = flow_ && !flow_->empty();
  const bool editInBorrowed = contentUpdate && borrowed;
  bool rederived = false;
  if (editInBorrowed && styleDocumentRevision_ != document.revision()) {
    const auto* edited = document.node(blockId);
    if (const auto* block = edited ? edited->topLevelBlock() : nullptr) {
      theme.invalidateDocumentStyles({block->siblingIndex(), 1, 1, document.revision()}, &document);
    } else {
      theme.invalidateDocumentStyles();
    }
    styleDocumentRevision_ = document.revision();
    recomputeHeadingCounters(document, theme);
    flow_ = theme.markdownFlow(document.root());
    rederived = !theme.hasLocalStyleChange();
  }
  const auto rebuildAll = [&] {
    const qreal oldHeight = totalHeight_;
    rebuildKeepingBuiltBlocks(document, theme, selection);
    result.blockId = blockId;
    result.oldRect = QRectF(pageLeft_, 0, pageWidth_, oldHeight);
    result.newRect = QRectF(pageLeft_, 0, pageWidth_, totalHeight_);
    result.heightDelta = totalHeight_ - oldHeight;
    result.rebuilt = true;
    return result;
  };
  const auto* node = topLevelBlockFor(blockId, document);
  if (!node || (rederived && !slotsFollowTopology(document))) {
    return editInBorrowed ? rebuildAll() : result;
  }
  if (selectionOnly && preeditText_.isEmpty()) {
    diag::ScopedPerfProbe perf("layout.selectionCheck", layoutDetailPerf());
    const auto* detail = blockIfPromoted(node->id());
    if (detail && detail->selectionLayoutMatches(selection, document)) {
      diag::ScopedPerfProbe perf("layout.selectionReuse", layoutDetailPerf());
      selection_ = selection;
      builder_.setSelection(selection);
      result.blockId = node->id();
      result.rebuilt = true;
      return result;
    }
  }
  if (formattingRoot_) {
    result.blockId = blockId;
    result.oldRect = QRectF(pageLeft_, 0, pageWidth_, totalHeight_);
    const qreal oldHeight = totalHeight_;
    incrementalFormatting_ = true;
    formattingDirty_.insert(blockId);
    if (!renderOnly) {
      theme.invalidateDocumentStyles({node->siblingIndex(), 1, 1, document.revision()}, &document);
      styleDocumentRevision_ = document.revision();
    }
    // Selection keeps existing styles; edits prepared the precise counter
    // replacement above. Neither should invalidate them again inside rebuild.
    const QScopedValueRollback<bool> preserveStyles(stylesPrepared_, true);
    rebuild(document, theme, viewportWidth_, selection, documentPath_, buildPolicy_);
    result.newRect = result.shiftedRect = QRectF(pageLeft_, 0, pageWidth_, totalHeight_);
    result.heightDelta = totalHeight_ - oldHeight;
    result.rebuilt = true;
    return result;
  }

  const auto& documentBlocks = document.root().children();
  const auto renderBlocks =
      flow_ && !flow_->empty() ? flow_->children(document.root()) : std::vector<const MarkdownNode*>{};
  const auto documentCount = renderBlocks.empty() ? documentBlocks.size() : renderBlocks.size();
  const auto nodeAt = [&](size_t i) { return renderBlocks.empty() ? documentBlocks[i].get() : renderBlocks[i]; };
  if (slots_.size() != documentCount) {
    return result;
  }
  auto indexIt = topLevelIndex_.constFind(node->id());
  if (indexIt == topLevelIndex_.constEnd()) {
    return result;
  }
  const qsizetype index = positionIndex_.rank(indexIt.value());
  if (index < 0 || index >= static_cast<qsizetype>(documentCount) ||
      nodeAt(static_cast<size_t>(index))->id() != node->id()) {
    return result;
  }

  // A caret update can precede the queued structural range rebuild. Reject a
  // stale single-block request before clearing styles or walking counters for
  // a layout that cannot accept it; the range update owns that invalidation.
  if (contentUpdate && !borrowed) {
    theme.invalidateDocumentStyles({node->siblingIndex(), 1, 1, document.revision()}, &document);
    styleDocumentRevision_ = document.revision();
    recomputeHeadingCounters(document, theme);
    // An edit can pair two boundaries into the document's first container: the paragraphs between
    // them stop being slots of their own.
    if (!theme.markdownFlow(document.root())->empty()) {
      return rebuildAll();
    }
  }

  configureBuilder(selection, true);
  BlockSlot& slot = slots_.at(static_cast<size_t>(index));
  ensureSlotDetailPosition(index);
  const qreal currentTop = slotTop(index);
  const qreal currentShift = slotShift(index);
  result.blockId = node->id();
  result.oldRect = slot.detail ? slot.detail->rect() : QRectF(pageLeft_, currentTop, pageWidth_, slot.height);

  // Drop the old subtree's layout-index entries before the detail is replaced.
  if (slot.detail) {
    removeLayoutIndexFor(*slot.detail);
  }
  qreal newTop = theme.pageMargin().top() + theme.pagePadding().top();
  if (index > 0) {
    const auto& previous = *nodeAt(static_cast<size_t>(index - 1));
    newTop =
        slotTop(index - 1) + slotHeight(index - 1) + spacingBetweenBlocks(previous, *node, theme, false, pageWidth_);
  } else
    newTop += spacingBeforeBlock(*node, theme, newTop, false, pageWidth_);
  builder_.retainLayouts(slot.detail);
  auto replacement = [&] {
    diag::ScopedPerfProbe perf("layout.replace", layoutDetailPerf());
    return builder_.build(*node, theme, pageLeft_, newTop, pageWidth_);
  }();
  builder_.clearRetainedLayouts();
  result.newRect = replacement->rect();

  // Shared structural-spacing formula (nextTopAfterBuild) — promoteSlot uses the same,
  // so a block lands at the same Y whether promoted or rebuilt (no click-induced jump).
  const MarkdownNode* nextNode =
      (index + 1 < static_cast<qsizetype>(documentCount)) ? nodeAt(static_cast<size_t>(index + 1)) : nullptr;
  const qreal newNextTop = nextTopAfterBuild(*node, *replacement, nextNode, theme, pageWidth_);
  const qreal delta = index + 1 < static_cast<qsizetype>(slots_.size())
                          ? newNextTop - slotTop(index + 1)
                          : totalHeightAfterBlock(newNextTop, replacement.get(), theme) - totalHeight_;
  result.heightDelta = delta;

  slot.height = replacement->height();
  slot.measured = true;
  slot.detailLeft = pageLeft_;
  slot.viewportGeneration = viewportGeneration_;
  slot.top = replacement->rect().top() - currentShift;
  slot.detailShift = currentShift;
  if (!renderOnly) {
    // A local reparse can replace descendants while preserving the top-level
    // list/quote identity. Index the new AST subtree as well as its layouts:
    // otherwise restored selection endpoints exist but their carets cannot be
    // found until a full document rebuild.
    removeNestedIndexForTopLevel(node->id());
    collectNestedToTopLevel(*node, node->id());
  }
  indexLayoutBlock(*replacement);
  slot.detail = std::move(replacement);

  // Most keystrokes do not change the paragraph's wrapped height. Keep that path strictly O(1):
  // no suffix rectangle allocation, walk, or dirty union. When height does change, every suffix
  // slot moves by the same delta, so its dirty bounding rectangle is derived from the first/last
  // slot in O(1); shiftSuffixFrom applies the geometry update itself.
  if (!qFuzzyIsNull(delta) && index + 1 < static_cast<qsizetype>(slots_.size())) {
    const BlockSlot& lastSuffix = slots_.back();
    const qreal oldTop = slotTop(index + 1);
    const qreal oldBottom = slotTop(static_cast<qsizetype>(slots_.size()) - 1) + lastSuffix.height;
    const QRectF oldSuffixRect(pageLeft_, oldTop, pageWidth_, qMax<qreal>(0.0, oldBottom - oldTop));
    shiftSuffixFrom(index + 1, delta);
    result.shiftedRect = oldSuffixRect.united(oldSuffixRect.translated(0.0, delta));
  }

  if (index + 1 < static_cast<qsizetype>(slots_.size())) {
    totalHeight_ += delta;
  } else {
    totalHeight_ = totalHeightAfterBlock(newNextTop, slot.detail.get(), theme);
  }

  result.rebuilt = true;
  if (resourceOnlyUpdate_ || renderOnly)
    return result;
  const qreal beforeRefresh = totalHeight_;
  result.shiftedRect = result.shiftedRect.united(refreshDependentStyles(document, theme, selection));
  result.heightDelta += totalHeight_ - beforeRefresh;
  return result;
}

bool DocumentLayout::resourceRefreshRequiresRebuild() const {
  return formattingRoot_ || (flow_ && !flow_->empty());
}

bool DocumentLayout::supportsLocalRangeRebuild(TopLevelRangeChange range, const MarkdownDocument& document) const {
  if (!range.isValid() || document_ != &document || resourceRefreshRequiresRebuild())
    return false;
  // Inspect only the replacement window. Do not construct MarkdownFlow just to
  // decide whether a GUI-thread local splice is possible.
  int remaining = 64;
  const auto localNode = [&](const auto& self, const MarkdownNode& node) -> bool {
    if (--remaining < 0 || node.type() == BlockType::HtmlBlock)
      return false;
    for (const auto& child : node.children())
      if (!self(self, *child))
        return false;
    return true;
  };
  const auto& blocks = document.root().children();
  for (auto i = range.first; i < qMin<qsizetype>(blocks.size(), range.first + range.newCount); ++i)
    if (i < 0 || !localNode(localNode, *blocks[size_t(i)]))
      return false;
  return true;
}

DocumentLayout::RangeRebuildResult DocumentLayout::rebuildTopLevelRange(TopLevelRangeChange range,
                                                                        const MarkdownDocument& document,
                                                                        const RenderTheme& theme,
                                                                        SelectionRange selection) {
  ThemePerfScope performance(ThemePerfStage::Layout);
  RangeRebuildResult result;
  result.first = range.first;
  result.oldCount = range.oldCount;
  result.newCount = range.newCount;
  // Prepare exactly one style generation. Repeating this invalidation loses
  // the local replacement/counter cache even for an ordinary paragraph edit.
  theme.invalidateDocumentStyles(range, &document);
  styleDocumentRevision_ = document.revision();
  if (range.isValid() && document_ == &document && viewportWidth_ > 0) {
    const bool hadContainers = flow_ && !flow_->empty();
    const auto flow = theme.markdownFlow(document.root());
    if (hadContainers || !flow->empty()) {
      // The slots are the blocks of the borrowed topology as the theme derives it from the edited
      // document. Only the slots the edit moved, or that hold it, are laid out again.
      if (rebuildBorrowedRange(range, flow, document, theme, selection, result)) {
        return result;
      }
      const qreal oldHeight = totalHeight_;
      rebuildKeepingBuiltBlocks(document, theme, selection);
      result.oldRect = QRectF(pageLeft_, 0, pageWidth_, oldHeight);
      result.newRect = result.shiftedRect = QRectF(pageLeft_, 0, pageWidth_, totalHeight_);
      result.heightDelta = totalHeight_ - oldHeight;
      result.rebuilt = true;
      return result;
    }
  }
  if (formattingRoot_ && range.isValid()) {
    result.oldRect = QRectF(pageLeft_, 0, pageWidth_, totalHeight_);
    const qreal oldHeight = totalHeight_;
    incrementalFormatting_ = true;
    const auto& current = document.root().children();
    for (qsizetype i = qMax<qsizetype>(0, range.first);
         i < qMin<qsizetype>(current.size(), range.first + range.newCount); ++i)
      formattingDirty_.insert(current[size_t(i)]->id());
    const QScopedValueRollback<bool> preserveStyles(stylesPrepared_, true);
    rebuild(document, theme, viewportWidth_, selection, documentPath_, buildPolicy_);
    result.newRect = result.shiftedRect = QRectF(pageLeft_, 0, pageWidth_, totalHeight_);
    result.heightDelta = totalHeight_ - oldHeight;
    result.rebuilt = true;
    return result;
  }
  if (!range.isValid() || document_ != &document || viewportWidth_ <= 0) {
    return result;
  }

  const auto& documentBlocks = document.root().children();
  const qsizetype layoutCount = static_cast<qsizetype>(slots_.size());
  const qsizetype documentCount = static_cast<qsizetype>(documentBlocks.size());
  // Splice invariant: removing oldCount slots and inserting newCount must reproduce the
  // document count. A violation is a programmer error (inconsistent range); the Q_ASSERT
  // surfaces it loudly in debug, while the guard below bails gracefully (returns an unbuilt
  // result) in release so the edit is re-parsed rather than corrupting the slot vector.
  Q_ASSERT(layoutCount - range.oldCount + range.newCount == documentCount);
  if (range.documentRevision != document.revision() || range.first < 0 || range.oldCount < 0 || range.newCount < 0 ||
      range.first > layoutCount || range.first > documentCount || range.first + range.oldCount > layoutCount ||
      range.first + range.newCount > documentCount || layoutCount - range.oldCount + range.newCount != documentCount) {
    return result;
  }

  // The change contract already supplies exact old/new counts. Validate only the unchanged
  // boundaries: scanning the complete prefix and suffix here made a one-block Enter edit O(n).
  if (range.first > 0 && slots_.at(static_cast<size_t>(range.first - 1)).nodeId !=
                             documentBlocks.at(static_cast<size_t>(range.first - 1))->id()) {
    return result;
  }
  const qsizetype oldSuffixFirst = range.first + range.oldCount;
  const qsizetype newSuffixFirst = range.first + range.newCount;
  if (oldSuffixFirst < layoutCount) {
    if (newSuffixFirst >= documentCount ||
        slots_.at(static_cast<size_t>(oldSuffixFirst)).nodeId !=
            documentBlocks.at(static_cast<size_t>(newSuffixFirst))->id() ||
        slots_.back().nodeId != documentBlocks.back()->id()) {
      return result;
    }
  }

  {
    QRectF oldRectUnion;
    for (qsizetype i = range.first; i < range.first + range.oldCount; ++i) {
      const BlockSlot& s = slots_.at(static_cast<size_t>(i));
      const QRectF r(pageLeft_, slotTop(i), pageWidth_, s.height);
      oldRectUnion = oldRectUnion.isNull() ? r : oldRectUnion.united(r);
    }
    result.oldRect = oldRectUnion;
  }

  // Drop layout-index entries for the about-to-be-removed slice BEFORE building replacements: an
  // unchanged block at the edit boundary (e.g. a heading) keeps its NodeId, so removing by id after
  // the replacements are indexed would wipe the freshly-added entry too.
  for (qsizetype i = range.first; i < range.first + range.oldCount; ++i) {
    const BlockSlot& oldSlot = slots_.at(static_cast<size_t>(i));
    if (oldSlot.detail) {
      removeLayoutIndexFor(*oldSlot.detail);
    }
    removeNestedIndexForTopLevel(oldSlot.nodeId);
    topLevelIndex_.remove(oldSlot.nodeId);
  }

  configureBuilder(selection, true);
  for (qsizetype i = range.first; i < range.first + range.oldCount; ++i) {
    ensureSlotDetailPosition(i);
    builder_.retainLayouts(slots_[size_t(i)].detail);
  }
  // A structural edit can change the heading outline (and shift every subsequent
  // heading's ordinal), so recompute the whole-document counter map before building
  // the range. Single-block rebuilds (rebuildBlock) deliberately skip this — they
  // reuse the map, since per-keystroke edits never change the outline.
  recomputeHeadingCounters(document, theme);
  std::vector<BlockSlot> replacements;
  replacements.reserve(static_cast<size_t>(range.newCount));
  std::unique_ptr<LayoutPositionToken> replacementPositions;

  qreal cursorY = theme.pageMargin().top() + theme.pagePadding().top();
  const MarkdownNode* previousNode = nullptr;
  if (range.first > 0) {
    previousNode = documentBlocks.at(static_cast<size_t>(range.first - 1)).get();
    const BlockSlot& prev = slots_.at(static_cast<size_t>(range.first - 1));
    cursorY = slotTop(range.first - 1) + prev.height;
  }

  QRectF newRectUnion;
  QElapsedTimer buildTimer;
  const bool dbg = layoutPerf().isDebugEnabled();
  if (dbg) {
    buildTimer.start();
  }
  for (qsizetype i = 0; i < range.newCount; ++i) {
    const MarkdownNode& node = *documentBlocks.at(static_cast<size_t>(range.first + i));
    cursorY += previousNode ? spacingBetweenBlocks(*previousNode, node, theme, false, pageWidth_)
                            : spacingBeforeBlock(node, theme, cursorY, false, pageWidth_);
    auto block = builder_.build(node, theme, pageLeft_, cursorY, pageWidth_);
    cursorY = block->rect().bottom();
    newRectUnion = newRectUnion.isNull() ? block->rect() : newRectUnion.united(block->rect());
    BlockSlot slot;
    slot.nodeId = node.id();
    slot.type = node.type();
    slot.top = block->rect().top();
    slot.height = block->height();
    auto positionToken = positionIndex_.makeToken();
    slot.positionToken = positionToken.get();
    replacementPositions = LayoutPositionIndex::merge(std::move(replacementPositions), std::move(positionToken));
    slot.measured = true;
    slot.detailLeft = pageLeft_;
    slot.viewportGeneration = viewportGeneration_;
    indexLayoutBlock(*block);
    slot.detail = std::move(block);
    previousNode = &node;
    replacements.push_back(std::move(slot));
  }
  if (dbg) {
    qCDebug(layoutPerf).nospace() << "layout.range.build n=" << range.newCount << " "
                                  << buildTimer.nsecsElapsed() / 1000000.0 << " ms";
  }
  builder_.clearRetainedLayouts();
  result.newRect = newRectUnion;

  qreal newNextTop = cursorY;
  if (newSuffixFirst < documentCount) {
    newNextTop += previousNode
                      ? spacingBetweenBlocks(*previousNode, *documentBlocks.at(static_cast<size_t>(newSuffixFirst)),
                                             theme, false, pageWidth_)
                      : spacingBeforeBlock(*documentBlocks.at(static_cast<size_t>(newSuffixFirst)), theme, newNextTop,
                                           false, pageWidth_);
  } else if (previousNode) {
    newNextTop += spacingAfterBlock(*previousNode, theme, false, pageWidth_);
  }

  const qreal oldNextTop = oldSuffixFirst < layoutCount ? slotTop(oldSuffixFirst) : totalHeight_;
  const BlockLayout* newLastBlock = nullptr;
  if (newSuffixFirst < documentCount) {
    // last block is in the unchanged suffix — may be un-promoted; trailing uses default then
    newLastBlock = slots_.back().detail ? slots_.back().detail.get() : nullptr;
  } else if (!replacements.empty()) {
    newLastBlock = replacements.back().detail.get();
  } else if (range.first > 0) {
    newLastBlock = slots_.at(static_cast<size_t>(range.first - 1)).detail
                       ? slots_.at(static_cast<size_t>(range.first - 1)).detail.get()
                       : nullptr;
  }
  const qreal newTotalHeight = totalHeightAfterBlock(newNextTop, newLastBlock, theme);
  result.heightDelta = oldSuffixFirst < layoutCount ? newNextTop - oldNextTop : newTotalHeight - totalHeight_;

  QRectF oldSuffixRect;
  if (oldSuffixFirst < layoutCount) {
    const qreal oldTop = slotTop(oldSuffixFirst);
    const BlockSlot& oldLast = slots_.back();
    oldSuffixRect =
        QRectF(pageLeft_, oldTop, pageWidth_, qMax<qreal>(0.0, slotTop(layoutCount - 1) + oldLast.height - oldTop));
  }

  // Erase the old slice, insert the replacements.
  const bool estimatesPending = hasPendingViewportEstimates();
  slots_.erase(slots_.begin() + range.first, slots_.begin() + range.first + range.oldCount);
  slots_.insert(slots_.begin() + range.first, std::make_move_iterator(replacements.begin()),
                std::make_move_iterator(replacements.end()));
  viewportEstimateCursor_ = estimatesPending ? 0 : static_cast<qsizetype>(slots_.size());
  positionIndex_.replace(range.first, range.oldCount, std::move(replacementPositions));

  // Index only the replacement subtrees. Stable position tokens keep every unchanged suffix id
  // valid through the splice, including its current rank and accumulated vertical adjustment.
  if (dbg) {
    buildTimer.start();
  }
  for (qsizetype i = 0; i < range.newCount; ++i) {
    const qsizetype index = range.first + i;
    const MarkdownNode& node = *documentBlocks.at(static_cast<size_t>(index));
    topLevelIndex_.insert(node.id(), slots_.at(static_cast<size_t>(index)).positionToken);
    collectNestedToTopLevel(node, node.id());
  }
  if (dbg) {
    qCDebug(layoutPerf).nospace() << "layout.range.localIndex " << buildTimer.nsecsElapsed() / 1000000.0 << " ms";
    buildTimer.start();
  }
  if (newSuffixFirst < static_cast<qsizetype>(slots_.size())) {
    shiftSuffixFrom(newSuffixFirst, result.heightDelta);
  }
  if (dbg) {
    qCDebug(layoutPerf).nospace() << "layout.range.shift from=" << newSuffixFirst
                                  << " n=" << (static_cast<qsizetype>(slots_.size()) - newSuffixFirst) << " "
                                  << buildTimer.nsecsElapsed() / 1000000.0 << " ms";
  }

  if (!oldSuffixRect.isEmpty() && newSuffixFirst < static_cast<qsizetype>(slots_.size())) {
    result.shiftedRect = oldSuffixRect.united(oldSuffixRect.translated(0.0, result.heightDelta));
  }
  totalHeight_ = oldSuffixFirst < layoutCount ? totalHeight_ + result.heightDelta : newTotalHeight;

  result.rebuilt = true;
  const qreal beforeRefresh = totalHeight_;
  result.shiftedRect = result.shiftedRect.united(refreshDependentStyles(document, theme, selection));
  result.heightDelta += totalHeight_ - beforeRefresh;
  return result;
}

QRectF DocumentLayout::refreshDependentStyles(const MarkdownDocument& document, const RenderTheme& theme,
                                              SelectionRange selection) {
  if (refreshingStyles_ || theme.hasLocalStyleChange() ||
      (!theme.hasStructuralRules() && !theme.hasGeneratedCounters()))
    return {};
  refreshingStyles_ = true;
  QRectF dirty;
  // Only materialized slots own snapshots. Unbuilt slots resolve fresh styles
  // on promotion; this keeps dependency propagation bounded by visible detail.
  for (qsizetype i = 0; i < static_cast<qsizetype>(slots_.size()); ++i) {
    auto& slot = slots_[static_cast<size_t>(i)];
    if (!slot.detail || slot.viewportGeneration != viewportGeneration_ || slot.detail->stylesMatch(theme, document))
      continue;
    const auto result = rebuildBlock(slot.nodeId, document, theme, selection);
    dirty = dirty.united(result.oldRect).united(result.newRect).united(result.shiftedRect);
  }
  refreshingStyles_ = false;
  return dirty;
}

qreal DocumentLayout::pageLeft() const {
  return pageLeft_;
}

qreal DocumentLayout::pageWidth() const {
  return pageWidth_;
}

qreal DocumentLayout::pageOuterLeft() const {
  return pageOuterLeft_;
}

qreal DocumentLayout::pageOuterWidth() const {
  return pageOuterWidth_;
}

QRectF DocumentLayout::pageRect(const RenderTheme& theme, qreal viewportHeight) const {
  const QMarginsF margin = theme.pageMargin();
  const qreal top = margin.top();
  const qreal minHeight = viewportHeight > 0 ? qMax<qreal>(0.0, viewportHeight - margin.top() - margin.bottom()) : 0.0;
  const qreal height = qMax(totalHeight_ - margin.top() - margin.bottom(), minHeight);
  return QRectF(pageOuterLeft_, top, pageOuterWidth_, height);
}

qreal DocumentLayout::totalHeight() const {
  return totalHeight_;
}

DocumentLayout::BuildPolicy DocumentLayout::buildPolicy() const {
  return buildPolicy_;
}

qsizetype DocumentLayout::slotCount() const {
  return static_cast<qsizetype>(slots_.size());
}

qreal DocumentLayout::slotTop(qsizetype index) const {
  return slots_.at(static_cast<size_t>(index)).top + slotShift(index);
}

qreal DocumentLayout::slotHeight(qsizetype index) const {
  return slots_.at(static_cast<size_t>(index)).height;
}

NodeId DocumentLayout::slotNodeId(qsizetype index) const {
  return slots_.at(static_cast<size_t>(index)).nodeId;
}

qsizetype DocumentLayout::topLevelIndexFor(NodeId id) const {
  const NodeId topId = nestedToTopLevel_.value(id);
  if (!topId.isValid()) {
    return -1;
  }
  return positionIndex_.rank(topLevelIndex_.value(topId, nullptr));
}

NodeId DocumentLayout::footnoteDefinitionIdForLabel(const QString& label) const {
  if (!document_ || label.isEmpty()) {
    return {};
  }
  for (const auto& child : document_->root().children()) {
    if (child->type() == BlockType::FootnoteDefinition && child->definition().label == label) {
      return child->id();
    }
  }
  return {};
}

CursorPosition DocumentLayout::footnoteReferenceForLabel(const QString& label, const CursorPosition& origin) const {
  if (!document_ || label.isEmpty())
    return {};
  const QString href = QStringLiteral("#fn:") + label;
  // Resolve against the current tree, including unbuilt blocks. The saved
  // click is only a preference, never a stale offset to jump to after an edit.
  CursorPosition first;
  const auto visit = [&](const auto& self, const MarkdownNode& node) -> bool {
    if (node.type() == BlockType::FootnoteDefinition)
      return false;
    const auto visitInlines = [&](const auto& recurse, const QVector<InlineNode>& inlines) -> bool {
      for (const auto& item : inlines) {
        if (item.type() == InlineType::FootnoteReference && item.href() == href && item.sourceRange().isValid()) {
          const auto start = item.sourceStart() + node.inlineAbsoluteDelta();
          const auto end = item.sourceEnd() + node.inlineAbsoluteDelta();
          const bool clicked =
              origin.text.nodeId == node.id() && origin.text.sourceOffset >= start && origin.text.sourceOffset <= end;
          if (!first.blockId.isValid() || clicked) {
            first.blockId = node.topLevelBlock()->id();
            first.text.nodeId = node.id();
            first.text.sourceOffset = end;
          }
          if (clicked || !origin.blockId.isValid())
            return true;
        }
        if (!item.children().isEmpty() && recurse(recurse, item.children()))
          return true;
      }
      return false;
    };
    if (visitInlines(visitInlines, node.inlines()))
      return true;
    for (const auto& child : node.children())
      if (self(self, *child))
        return true;
    return false;
  };
  visit(visit, document_->root());
  return first;
}

qsizetype DocumentLayout::slotIndexAtY(qreal y) const {
  if (slots_.empty()) {
    return -1;
  }
  // Last slot whose logical top <= y. Position-token adjustment is O(log n), making
  // this binary search O(log^2 n) while suffix shifts and structural splices stay O(log n).
  qsizetype low = 0;
  qsizetype high = static_cast<qsizetype>(slots_.size());
  while (low < high) {
    const qsizetype mid = low + (high - low) / 2;
    if (slotTop(mid) <= y) {
      low = mid + 1;
    } else {
      high = mid;
    }
  }
  return qBound(qsizetype(0), low - 1, static_cast<qsizetype>(slots_.size()) - 1);
}

QPair<qsizetype, qsizetype> DocumentLayout::slotRangeOverlappingY(qreal yTop, qreal yBottom) const {
  if (formattingRoot_) {
    qsizetype first = -1, last = -1;
    for (qsizetype i = 0; i < static_cast<qsizetype>(slots_.size()); ++i) {
      if (slotTop(i) + slots_[static_cast<size_t>(i)].height < yTop || slotTop(i) > yBottom)
        continue;
      if (first < 0)
        first = i;
      last = i;
    }
    return {first, last};
  }
  if (slots_.empty()) {
    return {-1, -1};
  }
  qsizetype first = slotIndexAtY(yTop);
  // Skip slots entirely above the window.
  while (first < static_cast<qsizetype>(slots_.size()) &&
         slotTop(first) + slots_.at(static_cast<size_t>(first)).height <= yTop) {
    ++first;
  }
  qsizetype last = slotIndexAtY(yBottom);
  if (last < first) {
    return {-1, -1};
  }
  return {first, last};
}

void DocumentLayout::ensureBuilt(qsizetype first, qsizetype last, const RenderTheme& theme) {
  ThemePerfScope performance(ThemePerfStage::Layout);
  auto task = ensureBuiltSteps(first, last, theme);
  task.resumeFor(-1);
}

CooperativeTask DocumentLayout::ensureBuiltSteps(qsizetype first, qsizetype last, const RenderTheme& theme) {
  if (slots_.empty()) {
    co_return;
  }
  first = qBound(qsizetype(0), first, static_cast<qsizetype>(slots_.size()) - 1);
  last = qBound(qsizetype(0), last, static_cast<qsizetype>(slots_.size()) - 1);
  for (qsizetype i = first; i <= last; ++i) {
    if (!slots_.at(static_cast<size_t>(i)).detail ||
        slots_.at(static_cast<size_t>(i)).viewportGeneration != viewportGeneration_) {
      auto task = promoteSlotSteps(i, theme);
      while (task.resumeFor(0))
        co_yield nullptr;
    } else {
      ensureSlotDetailPosition(i);
    }
    co_yield nullptr;
  }
}

void DocumentLayout::buildAll(const RenderTheme& theme) {
  for (qsizetype i = 0; i < static_cast<qsizetype>(slots_.size()); ++i) {
    if (!slots_.at(static_cast<size_t>(i)).detail ||
        slots_.at(static_cast<size_t>(i)).viewportGeneration != viewportGeneration_) {
      promoteSlot(i, theme);
    } else {
      ensureSlotDetailPosition(i);
    }
  }
}

bool DocumentLayout::prefetch(qsizetype first, qsizetype last, const RenderTheme& theme, int maxBlocks, int budgetMs) {
  if (slots_.empty() || first < 0 || last < first)
    return true;
  QElapsedTimer timer;
  timer.start();
  int built = 0;
  for (qsizetype i = first; i <= qMin(last, slotCount() - 1); ++i) {
    const auto& slot = slots_[size_t(i)];
    if (!slot.detail || slot.viewportGeneration != viewportGeneration_) {
      if (built >= maxBlocks || (built > 0 && timer.elapsed() >= budgetMs))
        return false;
      promoteSlot(i, theme);
      ++built;
    }
  }
  return true;
}

qsizetype DocumentLayout::residentDetailCount() const {
  qsizetype count = 0;
  for (const auto& slot : slots_)
    if (slot.detail)
      ++count;
  return count;
}

qsizetype DocumentLayout::trimDetails(qsizetype first, qsizetype last, const RenderTheme& theme,
                                      const QVector<NodeId>& protectedIds, qsizetype maxBlocks) {
  if (buildPolicy_ != BuildPolicy::Lazy || formattingRoot_ || first < 0 || layoutIndex_.size() <= maxBlocks)
    return 0;
  QSet<NodeId> protectedTop;
  for (const auto id : protectedIds)
    protectedTop.insert(topLevelBlockIdFor(id));
  QVector<QPair<qsizetype, qsizetype>> candidates;
  qsizetype retained = 0;
  for (qsizetype i = 0; i < slotCount(); ++i) {
    if (!slots_[size_t(i)].detail)
      continue;
    ++retained;
    if ((i >= first && i <= last) || protectedTop.contains(slots_[size_t(i)].nodeId))
      continue;
    candidates.append({i < first ? first - i : i - last, i});
  }
  std::sort(candidates.begin(), candidates.end(), std::greater<>());
  QSet<NodeId> removed;
  for (const auto& candidate : candidates) {
    if (retained <= maxBlocks)
      break;
    auto& slot = slots_[size_t(candidate.second)];
    removeLayoutIndexFor(*slot.detail);
    slot.detail.reset();
    // Keep measured height, position tokens and viewport generation. Returning
    // to an evicted block rebuilds detail without replacing geometry by estimates.
    removed.insert(slot.nodeId);
    --retained;
  }
  if (!removed.isEmpty()) {
    builder_.resetStyleCache();
    theme.releaseInlineStyles(removed);
  }
  return removed.size();
}

QVector<NodeId> DocumentLayout::promotedTopLevelIds() const {
  QVector<NodeId> ids;
  for (const BlockSlot& slot : slots_) {
    if (slot.detail && slot.viewportGeneration == viewportGeneration_) {
      ids.append(slot.nodeId);
    }
  }
  return ids;
}

QVector<const BlockLayout*> DocumentLayout::promotedBlocks() const {
  QVector<const BlockLayout*> result;
  for (qsizetype i = 0; i < static_cast<qsizetype>(slots_.size()); ++i) {
    ensureSlotDetailPosition(i);
    const BlockSlot& slot = slots_.at(static_cast<size_t>(i));
    if (slot.detail && slot.viewportGeneration == viewportGeneration_) {
      result.push_back(slot.detail.get());
    }
  }
  if (formattingRoot_)
    std::stable_sort(result.begin(), result.end(),
                     [](const auto* a, const auto* b) { return a->formattingOrder() < b->formattingOrder(); });
  return result;
}

QVector<const BlockLayout*> DocumentLayout::visibleBlocks(QRectF documentViewport, const RenderTheme& theme) {
  QVector<const BlockLayout*> result;
  if (slots_.empty()) {
    return result;
  }
  const auto [first, last] = slotRangeOverlappingY(documentViewport.top(), documentViewport.bottom());
  if (first < 0) {
    return result;
  }
  ensureBuilt(first, last, theme);
  for (qsizetype i = first; i <= last; ++i) {
    const BlockSlot& slot = slots_.at(static_cast<size_t>(i));
    if (slot.detail && slot.detail->intersects(documentViewport)) {
      result.push_back(slot.detail.get());
    }
  }
  if (formattingRoot_)
    std::stable_sort(result.begin(), result.end(),
                     [](const auto* a, const auto* b) { return a->formattingOrder() < b->formattingOrder(); });
  return result;
}

const BlockLayout* DocumentLayout::block(NodeId id, const RenderTheme& theme) {
  if (!id.isValid()) {
    return nullptr;
  }
  const NodeId topId = nestedToTopLevel_.value(id);
  if (!topId.isValid()) {
    return nullptr;
  }
  const auto indexIt = topLevelIndex_.constFind(topId);
  if (indexIt == topLevelIndex_.constEnd()) {
    return nullptr;
  }
  const qsizetype index = positionIndex_.rank(indexIt.value());
  if (index < 0 || index >= static_cast<qsizetype>(slots_.size())) {
    return nullptr;
  }
  if (!slots_.at(static_cast<size_t>(index)).detail ||
      slots_.at(static_cast<size_t>(index)).viewportGeneration != viewportGeneration_) {
    promoteSlot(index, theme);
  } else {
    ensureSlotDetailPosition(index);
  }
  return layoutIndex_.value(id, nullptr);
}

const BlockLayout* DocumentLayout::blockIfPromoted(NodeId id) const {
  const qsizetype index = topLevelIndexFor(id);
  if (index < 0 || slots_[static_cast<size_t>(index)].viewportGeneration != viewportGeneration_)
    return nullptr;
  if (index >= 0) {
    ensureSlotDetailPosition(index);
  }
  return layoutIndex_.value(id, nullptr);
}

const BlockLayout* DocumentLayout::block(NodeId id) const {
  return blockIfPromoted(id);
}

NodeId DocumentLayout::topLevelBlockIdFor(NodeId id) const {
  if (!id.isValid()) {
    return {};
  }
  return nestedToTopLevel_.value(id);
}

const BlockLayout* DocumentLayout::blockAt(QPointF documentPos, const RenderTheme& theme) {
  if (formattingRoot_) {
    const BlockLayout* topmost = nullptr;
    for (qsizetype i = 0; i < qsizetype(slots_.size()); ++i) {
      ensureSlotDetailPosition(i);
      const auto& slot = slots_[size_t(i)];
      if (slot.detail && slot.detail->rect().contains(documentPos) &&
          (!topmost || slot.detail->formattingOrder() >= topmost->formattingOrder()))
        topmost = slot.detail.get();
    }
    return topmost;
  }
  if (slots_.empty()) {
    return nullptr;
  }
  const qsizetype idx = slotIndexAtY(documentPos.y());
  if (idx < 0) {
    return nullptr;
  }
  ensureBuilt(idx, idx, theme);
  const BlockLayout* block = slots_.at(static_cast<size_t>(idx)).detail.get();
  return block && block->rect().contains(documentPos) ? block : nullptr;
}

HitTestResult DocumentLayout::hitTest(QPointF documentPos, const RenderTheme& theme) {
  if (formattingRoot_ && !slots_.empty()) {
    if (const auto* block = blockAt(documentPos, theme))
      return block->hitTest(documentPos, theme, codeFenceScroll_);
    const BlockLayout* nearest = nullptr;
    qreal distance = std::numeric_limits<qreal>::max();
    for (const auto& slot : slots_)
      if (slot.detail) {
        const auto rect = slot.detail->rect();
        const qreal dx = qMax<qreal>(0, qMax(rect.left() - documentPos.x(), documentPos.x() - rect.right()));
        const qreal dy = qMax<qreal>(0, qMax(rect.top() - documentPos.y(), documentPos.y() - rect.bottom()));
        if (dx * dx + dy * dy < distance) {
          distance = dx * dx + dy * dy;
          nearest = slot.detail.get();
        }
      }
    return nearest ? nearest->hitTest(documentPos, theme, codeFenceScroll_) : HitTestResult{};
  }
  if (slots_.empty()) {
    return {};
  }
  const qsizetype idx = slotIndexAtY(documentPos.y());
  // Search a small window around the hit so interactive-content padding (which extends a
  // half-line above/below a block) is covered even when the point sits in a spacing gap.
  const qsizetype first = qBound(qsizetype(0), idx - 1, static_cast<qsizetype>(slots_.size()) - 1);
  const qsizetype last = qBound(qsizetype(0), idx + 1, static_cast<qsizetype>(slots_.size()) - 1);
  ensureBuilt(first, last, theme);

  for (qsizetype i = last; i >= first; --i) {
    const BlockLayout* block = slots_.at(static_cast<size_t>(i)).detail.get();
    if (block && block->containsInteractiveContent(documentPos, theme)) {
      HitTestResult result = block->hitTest(documentPos, theme, codeFenceScroll_);
      if (result.isValid()) {
        return result;
      }
    }
  }

  // slotIndexAtY found the last top at/before the point, so only that slot and its
  // immediate successor can have the nearest centre. Avoid a whole-document scan.
  qsizetype nearestIdx = qBound(qsizetype(0), idx, static_cast<qsizetype>(slots_.size()) - 1);
  qreal nearestCenter = slotTop(nearestIdx) + slots_.at(static_cast<size_t>(nearestIdx)).height / 2.0;
  if (nearestIdx + 1 < static_cast<qsizetype>(slots_.size())) {
    const qreal nextCenter = slotTop(nearestIdx + 1) + slots_.at(static_cast<size_t>(nearestIdx + 1)).height / 2.0;
    if (std::abs(nextCenter - documentPos.y()) < std::abs(nearestCenter - documentPos.y())) {
      nearestCenter = nextCenter;
      ++nearestIdx;
    }
  }
  ensureBuilt(nearestIdx, nearestIdx, theme);
  const BlockLayout* nearestBlock = slots_.at(static_cast<size_t>(nearestIdx)).detail.get();
  if (!nearestBlock) {
    return {};
  }
  // The trailing BlockAfter zone (click below the document to append a paragraph) must apply ONLY
  // to the last block. A heading's CSS margin-bottom enlarges the gap after it, and the heading's
  // centre-Y is the nearest for clicks in the upper part of that gap — so without this guard, such
  // a click returned BlockAfter(heading) and typing inserted a brand-new paragraph between the
  // heading and the following block (the user's "empty paragraph I can click into and type"). For
  // any non-trailing block, fall through to snapping into the nearest block instead.
  const bool isLastSlot = nearestIdx == static_cast<qsizetype>(slots_.size()) - 1;
  if (isLastSlot && documentPos.y() > nearestBlock->rect().bottom() && !isTrailingEmptyParagraph(*nearestBlock)) {
    HitTestResult result;
    result.blockId = nearestBlock->nodeId();
    result.textNodeId = nearestBlock->nodeId();
    result.zone = HitTestResult::Zone::BlockAfter;
    result.blockRect = nearestBlock->rect();
    result.textOffset = 0;
    result.cursorRect = trailingParagraphCursorRect(*nearestBlock, theme, pageLeft_);
    return result;
  }
  return nearestBlock->hitTest(
      QPointF(qBound(nearestBlock->rect().left(), documentPos.x(), nearestBlock->rect().right()),
              nearestBlock->rect().center().y()),
      theme, codeFenceScroll_);
}

const MarkdownNode* DocumentLayout::topLevelBlockFor(NodeId id, const MarkdownDocument& document) const {
  if (flow_ && !flow_->empty())
    return document.node(nestedToTopLevel_.value(id));
  const MarkdownNode* node = document.node(id);
  if (!node) {
    return nullptr;
  }
  return node->parent() ? node->topLevelBlock() : nullptr;
}

void DocumentLayout::indexLayoutBlock(const BlockLayout& block) {
  hasHtmlViewportUnits_ = hasHtmlViewportUnits_ || (block.htmlLayout() && block.htmlLayout()->hasViewportUnits());
  if (block.nodeId().isValid()) {
    layoutIndex_.insert(block.nodeId(), &block);
  }
  for (const BlockLayout::TableRowLayout& row : block.tableRows()) {
    for (const BlockLayout::TableCellLayout& cell : row.cells) {
      if (cell.nodeId.isValid()) {
        layoutIndex_.insert(cell.nodeId, &block);
      }
    }
  }
  for (const auto& child : block.children()) {
    indexLayoutBlock(*child);
  }
}

void DocumentLayout::removeLayoutIndexFor(const BlockLayout& block) {
  if (block.nodeId().isValid()) {
    layoutIndex_.remove(block.nodeId());
  }
  for (const BlockLayout::TableRowLayout& row : block.tableRows()) {
    for (const BlockLayout::TableCellLayout& cell : row.cells) {
      if (cell.nodeId.isValid()) {
        layoutIndex_.remove(cell.nodeId);
      }
    }
  }
  for (const auto& child : block.children()) {
    removeLayoutIndexFor(*child);
  }
}

void DocumentLayout::buildNestedIndex(const MarkdownDocument& document) {
  topLevelIndex_.clear();
  nestedToTopLevel_.clear();
  nestedIdsByTopLevel_.clear();
  const auto children = flow_->children(document.root());
  for (qsizetype i = 0; i < static_cast<qsizetype>(children.size()); ++i) {
    topLevelIndex_.insert(children.at(static_cast<size_t>(i))->id(), slots_.at(static_cast<size_t>(i)).positionToken);
    collectNestedToTopLevel(*children.at(static_cast<size_t>(i)), children.at(static_cast<size_t>(i))->id());
  }
}

void DocumentLayout::collectNestedToTopLevel(const MarkdownNode& node, NodeId topLevelId) {
  auto task = collectNestedSteps(node, topLevelId);
  task.resumeFor(-1);
}

CooperativeTask DocumentLayout::collectNestedSteps(const MarkdownNode& node, NodeId topLevelId) {
  nestedToTopLevel_.insert(node.id(), topLevelId);
  // Flat paragraphs/headings dominate large documents. Do not allocate one QVector/QHash entry
  // per leaf top-level block; the top id is removed directly and only real descendants need a list.
  if (node.id() != topLevelId) {
    nestedIdsByTopLevel_[topLevelId].push_back(node.id());
  }
  if (flow_ && !flow_->empty()) {
    for (const auto* child : flow_->children(node)) {
      auto task = collectNestedSteps(*child, topLevelId);
      while (task.resumeFor(0))
        co_yield nullptr;
    }
    if (const auto* container = flow_->container(node)) {
      auto task = collectNestedSteps(*container->closing, topLevelId);
      while (task.resumeFor(0))
        co_yield nullptr;
    }
  } else
    for (const auto& child : node.children()) {
      auto task = collectNestedSteps(*child, topLevelId);
      while (task.resumeFor(0))
        co_yield nullptr;
    }
  co_yield nullptr;
}

void DocumentLayout::removeNestedIndexForTopLevel(NodeId topLevelId) {
  nestedToTopLevel_.remove(topLevelId);
  const QVector<NodeId> nestedIds = nestedIdsByTopLevel_.take(topLevelId);
  for (NodeId id : nestedIds) {
    nestedToTopLevel_.remove(id);
  }
}

void DocumentLayout::recomputeHeadingCounters(const MarkdownDocument& document, const RenderTheme& theme) {
  headingCounterText_ = theme.resolveDocumentCounters(document);
}

qreal DocumentLayout::slotShift(qsizetype index) const {
  if (index < 0 || index >= static_cast<qsizetype>(slots_.size())) {
    return 0.0;
  }
  return positionIndex_.adjustmentFor(slots_.at(static_cast<size_t>(index)).positionToken);
}

void DocumentLayout::ensureSlotDetailPosition(qsizetype index) const {
  if (index < 0 || index >= static_cast<qsizetype>(slots_.size())) {
    return;
  }
  BlockSlot& slot = const_cast<BlockSlot&>(slots_.at(static_cast<size_t>(index)));
  if (!slot.detail) {
    return;
  }
  // Local edits shift source positions of otherwise unchanged suffix blocks.
  // Their shaped text stays valid, but its absolute source origin must be
  // synchronized before paint, hit testing, selection or cursor lookup.
  // Resolve lazily from the document, just like the vertical suffix shift;
  // rebuilding or walking every following block on each keystroke is unnecessary.
  if (const auto* node = document_->node(slot.nodeId)) {
    const qsizetype sourceDelta = node->sourceRange().byteStart - slot.detail->reuse.sourceStart;
    if (sourceDelta != 0)
      slot.detail->shiftSourceOffsets(sourceDelta);
  }
  const qreal shift = slotShift(index);
  const qreal delta = shift - slot.detailShift;
  const qreal dx = pageLeft_ - slot.detailLeft;
  if (!qFuzzyIsNull(delta) || !qFuzzyIsNull(dx)) {
    slot.detail->translate(dx, delta);
  }
  slot.detailShift = shift;
  slot.detailLeft = pageLeft_;
}

bool DocumentLayout::slotsFollowTopology(const MarkdownDocument& document) const {
  const auto children = flow_->children(document.root());
  if (children.size() != slots_.size()) {
    return false;
  }
  for (size_t i = 0; i < children.size(); ++i) {
    if (children[i]->id() != slots_[i].nodeId) {
      return false;
    }
  }
  return true;
}

void DocumentLayout::rebuildKeepingBuiltBlocks(const MarkdownDocument& document, const RenderTheme& theme,
                                               SelectionRange selection) {
  QVector<NodeId> built;
  for (const auto& slot : slots_) {
    if (slot.detail) {
      built.append(slot.nodeId);
    }
  }
  // The caller has prepared this revision's styles.
  const QScopedValueRollback<bool> preserveStyles(stylesPrepared_, true);
  rebuild(document, theme, viewportWidth_, selection, documentPath_, buildPolicy_);
  // The Lazy skeleton estimates every block again. A block that was built is measured once more
  // before anything reads the layout: the reading window keeps its geometry, so the viewport and
  // the caret that follow are resolved against measured blocks instead of estimates.
  for (const NodeId id : built) {
    const qsizetype index = topLevelIndexFor(id);
    if (index >= 0) {
      ensureBuilt(index, index, theme);
    }
  }
}

bool DocumentLayout::rebuildBorrowedRange(TopLevelRangeChange range, std::shared_ptr<const MarkdownFlow> flow,
                                          const MarkdownDocument& document, const RenderTheme& theme,
                                          SelectionRange selection, RangeRebuildResult& result) {
  // From here on the layout reads the topology of the edited document.
  flow_ = std::move(flow);
  // The range describes the edit only for the revision it was made in.
  if (range.documentRevision != document.revision()) {
    return false;
  }
  // The slots that hold the changed blocks, or that a changed block lies next to. A block that was
  // just inserted is not indexed yet; its container shows up through its neighbours instead.
  const auto& blocks = document.root().children();
  QVector<NodeId> holding;
  const auto take = [&](qsizetype index) {
    if (index < 0 || index >= qsizetype(blocks.size()))
      return;
    const NodeId owner = nestedToTopLevel_.value(blocks[size_t(index)]->id());
    if (owner.isValid() && !holding.contains(owner))
      holding.append(owner);
  };
  take(range.first - 1);
  take(range.first + range.newCount);
  for (qsizetype i = range.first; i < range.first + range.newCount; ++i)
    take(i);
  // Slots laid out by the splice itself are left alone.
  const auto layOutHolders = [&](qsizetype laidOutFirst, qsizetype laidOutCount) {
    for (const NodeId owner : holding) {
      // A holder is a top-level block: its position token is the direct way to its slot.
      const auto token = topLevelIndex_.constFind(owner);
      const qsizetype index = token == topLevelIndex_.cend() ? -1 : positionIndex_.rank(token.value());
      if (index < 0 || (index >= laidOutFirst && index < laidOutFirst + laidOutCount))
        continue; // gone with the edit, or just laid out as part of it
      const BlockRebuildResult rebuilt = rebuildBlock(owner, document, theme, selection);
      if (!rebuilt.rebuilt)
        return false;
      result.oldRect = result.oldRect.united(rebuilt.oldRect);
      result.newRect = result.newRect.united(rebuilt.newRect);
      result.shiftedRect = result.shiftedRect.united(rebuilt.shiftedRect);
      result.heightDelta += rebuilt.heightDelta;
    }
    return true;
  };

  const auto children = flow_->children(document.root());
  const qsizetype oldCount = static_cast<qsizetype>(slots_.size());
  const qsizetype newCount = static_cast<qsizetype>(children.size());
  // What the edit left in place: the slots that lead the changed ones and those that trail them.
  qsizetype lead = 0;
  while (lead < oldCount && lead < newCount && slots_[size_t(lead)].nodeId == children[size_t(lead)]->id())
    ++lead;
  qsizetype trail = 0;
  while (trail < oldCount - lead && trail < newCount - lead &&
         slots_[size_t(oldCount - 1 - trail)].nodeId == children[size_t(newCount - 1 - trail)]->id())
    ++trail;
  const qsizetype first = lead, removed = oldCount - lead - trail, inserted = newCount - lead - trail;
  if (removed == 0 && inserted == 0) {
    // Every slot is where it was, so the edit happened inside them.
    // A structural edit can change the heading outline, and with it every later heading's ordinal.
    recomputeHeadingCounters(document, theme);
    result.rebuilt = layOutHolders(first, inserted);
    return result.rebuilt;
  }

  // The slots in between are the edit. They go, and the blocks that now stand between the kept
  // ones take their place, laid out one after another from where the kept ones end.
  for (qsizetype i = first; i < first + removed; ++i) {
    const QRectF rect(pageLeft_, slotTop(i), pageWidth_, slots_.at(size_t(i)).height);
    result.oldRect = result.oldRect.isNull() ? rect : result.oldRect.united(rect);
  }
  // The entries of the slots being removed go before the replacements are indexed: an unchanged
  // block at the edge of the edit keeps its id, and removing by id afterwards would take the new
  // entry with the old one.
  for (qsizetype i = first; i < first + removed; ++i) {
    const BlockSlot& old = slots_.at(size_t(i));
    if (old.detail) {
      removeLayoutIndexFor(*old.detail);
    }
    removeNestedIndexForTopLevel(old.nodeId);
    topLevelIndex_.remove(old.nodeId);
  }
  // A slot the edit keeps loses the index of what it used to group before the slots that took
  // those blocks in are indexed: removing the old entries afterwards would take the new ones too.
  // Its own entry stays, or the holder could not be found again below.
  for (const NodeId owner : holding) {
    const QVector<NodeId> grouped = nestedIdsByTopLevel_.take(owner);
    for (const NodeId id : grouped)
      nestedToTopLevel_.remove(id);
  }
  configureBuilder(selection, true);
  for (qsizetype i = first; i < first + removed; ++i) {
    ensureSlotDetailPosition(i);
    builder_.retainLayouts(slots_[size_t(i)].detail);
  }
  // A structural edit can change the heading outline, and with it every later heading's ordinal.
  recomputeHeadingCounters(document, theme);
  qreal cursorY = theme.pageMargin().top() + theme.pagePadding().top();
  const MarkdownNode* previous = nullptr;
  if (first > 0) {
    previous = children[size_t(first - 1)];
    cursorY = slotTop(first - 1) + slots_.at(size_t(first - 1)).height;
  }
  std::vector<BlockSlot> replacements;
  replacements.reserve(size_t(inserted));
  std::unique_ptr<LayoutPositionToken> replacementPositions;
  for (qsizetype i = 0; i < inserted; ++i) {
    const MarkdownNode& node = *children[size_t(first + i)];
    cursorY += previous ? spacingBetweenBlocks(*previous, node, theme, false, pageWidth_)
                        : spacingBeforeBlock(node, theme, cursorY, false, pageWidth_);
    auto block = builder_.build(node, theme, pageLeft_, cursorY, pageWidth_);
    cursorY = block->rect().bottom();
    const QRectF rect = block->rect();
    result.newRect = result.newRect.isNull() ? rect : result.newRect.united(rect);
    auto token = positionIndex_.makeToken();
    BlockSlot slot;
    slot.nodeId = node.id();
    slot.type = node.type();
    slot.top = rect.top();
    slot.height = block->height();
    slot.positionToken = token.get();
    replacementPositions = LayoutPositionIndex::merge(std::move(replacementPositions), std::move(token));
    slot.measured = true;
    slot.detailLeft = pageLeft_;
    slot.viewportGeneration = viewportGeneration_;
    indexLayoutBlock(*block);
    slot.detail = std::move(block);
    previous = &node;
    replacements.push_back(std::move(slot));
  }
  builder_.clearRetainedLayouts();

  const qsizetype oldSuffixFirst = first + removed, newSuffixFirst = first + inserted;
  qreal newNextTop = cursorY;
  if (newSuffixFirst < newCount) {
    newNextTop += previous
                      ? spacingBetweenBlocks(*previous, *children[size_t(newSuffixFirst)], theme, false, pageWidth_)
                      : spacingBeforeBlock(*children[size_t(newSuffixFirst)], theme, newNextTop, false, pageWidth_);
  } else if (previous) {
    newNextTop += spacingAfterBlock(*previous, theme, false, pageWidth_);
  }
  const qreal oldNextTop = oldSuffixFirst < oldCount ? slotTop(oldSuffixFirst) : totalHeight_;
  const BlockLayout* newLastBlock = nullptr;
  if (newSuffixFirst < newCount) {
    newLastBlock = slots_.back().detail ? slots_.back().detail.get() : nullptr;
  } else if (!replacements.empty()) {
    newLastBlock = replacements.back().detail.get();
  } else if (first > 0) {
    newLastBlock = slots_.at(size_t(first - 1)).detail ? slots_.at(size_t(first - 1)).detail.get() : nullptr;
  }
  const qreal newTotalHeight = totalHeightAfterBlock(newNextTop, newLastBlock, theme);
  result.heightDelta = oldSuffixFirst < oldCount ? newNextTop - oldNextTop : newTotalHeight - totalHeight_;
  QRectF oldSuffixRect;
  if (oldSuffixFirst < oldCount) {
    const qreal oldTop = slotTop(oldSuffixFirst);
    const BlockSlot& oldLast = slots_.back();
    oldSuffixRect =
        QRectF(pageLeft_, oldTop, pageWidth_, qMax<qreal>(0.0, slotTop(oldCount - 1) + oldLast.height - oldTop));
  }
  const bool estimatesPending = hasPendingViewportEstimates();
  slots_.erase(slots_.begin() + first, slots_.begin() + first + removed);
  slots_.insert(slots_.begin() + first, std::make_move_iterator(replacements.begin()),
                std::make_move_iterator(replacements.end()));
  viewportEstimateCursor_ = estimatesPending ? 0 : static_cast<qsizetype>(slots_.size());
  positionIndex_.replace(first, removed, std::move(replacementPositions));
  // Only the replacement subtrees are indexed: the position tokens of everything kept still rank
  // their slots, with the adjustment the suffix shift adds below.
  for (qsizetype i = 0; i < inserted; ++i) {
    const MarkdownNode& node = *children[size_t(first + i)];
    topLevelIndex_.insert(node.id(), slots_.at(size_t(first + i)).positionToken);
    collectNestedToTopLevel(node, node.id());
  }
  if (newSuffixFirst < static_cast<qsizetype>(slots_.size())) {
    shiftSuffixFrom(newSuffixFirst, result.heightDelta);
  }
  if (!oldSuffixRect.isEmpty() && newSuffixFirst < static_cast<qsizetype>(slots_.size())) {
    result.shiftedRect = oldSuffixRect.united(oldSuffixRect.translated(0.0, result.heightDelta));
  }
  totalHeight_ = oldSuffixFirst < oldCount ? totalHeight_ + result.heightDelta : newTotalHeight;
  // A slot the edit kept can still hold changed blocks, or have lost the blocks it grouped.
  if (!layOutHolders(first, inserted))
    return false;
  result.rebuilt = true;
  const qreal beforeRefresh = totalHeight_;
  result.shiftedRect = result.shiftedRect.united(refreshDependentStyles(document, theme, selection));
  result.heightDelta += totalHeight_ - beforeRefresh;
  return true;
}

DocumentLayout::ResourceRefreshResult DocumentLayout::refreshResources(const RenderTheme& theme,
                                                                       SelectionRange selection, bool deferRebuild) {
  ResourceRefreshResult result;
  if (!document_)
    return result;
  formattingReuseStats_ = {};
  QVector<NodeId> affected;
  bool fontsChanged = false;
  for (qsizetype i = 0; i < qsizetype(slots_.size()); ++i) {
    auto& slot = slots_[size_t(i)];
    if (slot.detail && slot.viewportGeneration == viewportGeneration_ &&
        !LayoutResources::instance().matches(slot.detail->reuse.resources)) {
      const auto font = slot.detail->reuse.resources.constFind(LayoutResources::fontKey());
      if (font != slot.detail->reuse.resources.cend() &&
          font->geometry != LayoutResources::instance().read(LayoutResources::fontKey()).geometry)
        fontsChanged = true;
      ensureSlotDetailPosition(i);
      ++result.updatedBlocks;
      result.dirty = result.dirty.united(slot.detail->visualOverflowRect());
      if (LayoutResources::instance().matches(slot.detail->reuse.resources, false))
        slot.detail->refreshPaintResources();
      else
        affected.push_back(slot.nodeId);
    }
  }
  if (affected.isEmpty())
    return result;
  if (deferRebuild && resourceRefreshRequiresRebuild()) {
    result.needsRebuild = true;
    return result;
  }
  // Image/diagram pixels cannot change CSS selectors or computed text styles.
  // Font metrics can, so font database updates retain the style refresh path.
  QScopedValueRollback resourceUpdate(resourceOnlyUpdate_, !fontsChanged);
  // HTML flow refreshes rebuild the document just like a root formatting
  // context. Rebuild once: iterating the old affected ids after the first
  // rebuild would dereference details discarded by the lazy skeleton.
  if (resourceRefreshRequiresRebuild()) {
    const auto oldHeight = totalHeight_;
    QHash<NodeId, QRectF> oldRects;
    for (qsizetype i = 0; i < qsizetype(slots_.size()); ++i) {
      const auto& slot = slots_[size_t(i)];
      if (slot.detail) {
        ensureSlotDetailPosition(i);
        oldRects.insert(slot.nodeId, slot.detail->rect());
      }
    }
    incrementalFormatting_ = true;
    rebuild(*document_, theme, viewportWidth_, selection, documentPath_, buildPolicy_);
    // Preserve the materialized reading window. Its replacement geometry must
    // be measured before comparing rectangles or restoring the viewport pin;
    // other slots remain lazy.
    for (qsizetype i = 0; i < qsizetype(slots_.size()); ++i)
      if (oldRects.contains(slots_[size_t(i)].nodeId))
        ensureBuilt(i, i, theme);
    result.geometryChanged = oldHeight != totalHeight_;
    for (qsizetype i = 0; i < qsizetype(slots_.size()); ++i) {
      const auto& slot = slots_[size_t(i)];
      if (slot.detail) {
        ensureSlotDetailPosition(i);
        const auto before = oldRects.value(slot.nodeId);
        if (before != slot.detail->rect()) {
          result.geometryChanged = true;
          result.dirty = result.dirty.united(before).united(slot.detail->visualOverflowRect());
        } else if (affected.contains(slot.nodeId))
          result.dirty = result.dirty.united(slot.detail->visualOverflowRect());
      }
    }
  } else {
    formattingReuseStats_ = {};
    for (const auto id : affected) {
      const auto before = block(id)->rect();
      const auto refresh = rebuildBlock(id, *document_, theme, selection);
      if (refresh.rebuilt) {
        result.geometryChanged =
            result.geometryChanged || refresh.newRect != before || !qFuzzyIsNull(refresh.heightDelta);
        result.dirty = result.dirty.united(refresh.oldRect).united(refresh.newRect).united(refresh.shiftedRect);
      }
      formattingReuseStats_.reusedLayouts += builder_.reusedLayouts;
      formattingReuseStats_.builtLayouts += builder_.builtLayouts;
      formattingReuseStats_.reusedContexts += builder_.reusedContexts;
      formattingReuseStats_.solvedContexts += builder_.solvedContexts;
    }
  }
  return result;
}

void DocumentLayout::configureBuilder(SelectionRange selection, bool reuseFormatting) {
  diag::ScopedPerfProbe perf("layout.configure", layoutDetailPerf());
  {
    diag::ScopedPerfProbe perf("layout.configure.cache", layoutDetailPerf());
    builder_.beginFormattingPass(reuseFormatting, std::move(formattingDirty_));
    formattingDirty_.clear();
    if (!refreshingStyles_)
      builder_.resetStyleCache();
  }
  selection_ = selection;
  if (document_) {
    diag::ScopedPerfProbe perf("layout.configure.document", layoutDetailPerf());
    builder_.setMarkdownText(document_->pieceText(), document_->lineOffsets());
    if (tocDocumentRoot_ != document_->root().id() || tocOutlineRevision_ != document_->outlineRevision()) {
      tocDocumentRoot_ = document_->root().id();
      tocEntries_ = document_->outline();
      tocOutlineRevision_ = document_->outlineRevision();
    }
  }
  {
    diag::ScopedPerfProbe perf("layout.configure.settings", layoutDetailPerf());
    builder_.refreshRenderSettings(); // read settings once per pass
  }
  builder_.setSelection(selection);
  builder_.setPreedit(preeditText_, preeditFormats_, preeditCursor_);
  builder_.setEditingHtmlBlock(editingHtmlBlockId_);
  builder_.setDocumentPath(documentPath_);
  builder_.setImageResources(&imageResources_);
  builder_.setCodeFenceScroll(codeFenceScroll_);
  builder_.setMermaidRenderCache(mermaidCache_);
  builder_.setMermaidSyncMode(mermaidSyncMode_);
  builder_.setHeadingCounterText(&headingCounterText_);
  builder_.setTocEntries(&tocEntries_);
}

void DocumentLayout::setPreedit(QString text, QVector<QTextLayout::FormatRange> formats, int cursor) {
  preeditText_ = std::move(text);
  preeditFormats_ = std::move(formats);
  preeditCursor_ = cursor;
}

void DocumentLayout::promoteSlot(qsizetype index, const RenderTheme& theme) {
  auto task = promoteSlotSteps(index, theme);
  task.resumeFor(-1);
}

CooperativeTask DocumentLayout::promoteSlotSteps(qsizetype index, const RenderTheme& theme) {
  if (!document_ || index < 0 || index >= static_cast<qsizetype>(slots_.size())) {
    co_return;
  }
  // A resize can arrive after the AST edit and before its queued layout
  // refresh. Old slots must never be resolved against that newer generation.
  if (styleDocumentRevision_ != document_->revision())
    co_return;
  const auto nodeAt = [&](qsizetype i) -> const MarkdownNode* {
    return i >= 0 && i < qsizetype(slots_.size()) ? document_->node(slots_[size_t(i)].nodeId) : nullptr;
  };
  const auto* currentNode = nodeAt(index);
  const auto* previousNode = nodeAt(index - 1);
  const auto* nextNode = nodeAt(index + 1);
  if (!currentNode || (index > 0 && !previousNode) || (index + 1 < qsizetype(slots_.size()) && !nextNode))
    co_return;
  BlockSlot& slot = slots_.at(static_cast<size_t>(index));
  if (slot.detail && slot.viewportGeneration == viewportGeneration_) {
    ensureSlotDetailPosition(index);
    co_return; // already promoted
  }
  if (slot.detail) {
    removeLayoutIndexFor(*slot.detail);
    slot.detail.reset();
  }
  const MarkdownNode& node = *currentNode;
  // Promotion replaces prototype spacing on both sides of the block. Resolving
  // its own gap matters when :first-child or a sibling selector changes margins.
  const qreal oldTop = slotTop(index);
  const qreal pageTop = theme.pageMargin().top() + theme.pagePadding().top();
  const qreal newTop = index > 0 ? slotTop(index - 1) + slots_[static_cast<size_t>(index - 1)].height +
                                       spacingBetweenBlocks(*previousNode, node, theme, false, pageWidth_)
                                 : pageTop + spacingBeforeBlock(node, theme, pageTop, false, pageWidth_);
  const qreal ownDelta = newTop - oldTop;
  shiftSuffixFrom(index, ownDelta);
  const qreal currentShift = slotShift(index);
  auto& built = slot.detail;
  auto task = builder_.buildSteps(node, theme, pageLeft_, newTop, pageWidth_, built);
  while (task.resumeFor(0))
    co_yield nullptr;
  slot.height = built->height();
  slot.measured = true;
  slot.detailLeft = pageLeft_;
  slot.viewportGeneration = viewportGeneration_;
  slot.top = built->rect().top() - currentShift;
  slot.detailShift = currentShift;
  indexLayoutBlock(*built);
  // Snap the gap below to STRUCTURAL spacing (the same nextTopAfterBuild rebuildBlock
  // uses). The Lazy estimate positioned this block with prototype spacing (fast=true);
  // without this, the promoted block kept the prototype gap while a later click/rebuild
  // recomputed it structurally → the suffix jumped (visible "bottom margin shrinks").
  // The shift runs inside the caller's viewport pin, so it is invisible on scroll.
  const qreal newNextTop = nextTopAfterBuild(node, *built, nextNode, theme, pageWidth_);
  qreal delta = 0.0;
  if (index + 1 < static_cast<qsizetype>(slots_.size())) {
    delta = newNextTop - slotTop(index + 1);
  }
  shiftSuffixFrom(index + 1, delta);
  recomputeTotalHeight(theme);
}

void DocumentLayout::shiftSuffixFrom(qsizetype index, qreal delta) {
  if (qFuzzyIsNull(delta) || index < 0 || index >= static_cast<qsizetype>(slots_.size())) {
    return;
  }
  positionIndex_.addSuffix(index, delta);
}

void DocumentLayout::recomputeTotalHeight(const RenderTheme& theme) {
  const QMarginsF pageMargin = theme.pageMargin();
  const QMarginsF pagePadding = theme.pagePadding();
  qreal cursorY = pageMargin.top() + pagePadding.top();
  if (formattingRoot_) {
    for (const auto& slot : slots_)
      if (slot.detail)
        formattingHeight_ = qMax(formattingHeight_, slot.detail->bottom() - cursorY);
    totalHeight_ = cursorY + formattingHeight_ + pagePadding.bottom() + pageMargin.bottom() +
                   trailingHeightForLastBlock(nullptr, theme);
    return;
  }
  const BlockLayout* lastBlock = nullptr;
  if (!slots_.empty()) {
    const BlockSlot& last = slots_.back();
    const auto* lastNode = document_->node(last.nodeId);
    if (!lastNode)
      return;
    const qreal spacingAfter = spacingAfterBlock(*lastNode, theme, !last.detail, pageWidth_);
    cursorY = slotTop(static_cast<qsizetype>(slots_.size()) - 1) + last.height + spacingAfter;
    lastBlock = last.detail.get();
  }
  totalHeight_ = totalHeightAfterBlock(cursorY, lastBlock, theme);
}

} // namespace muffin
