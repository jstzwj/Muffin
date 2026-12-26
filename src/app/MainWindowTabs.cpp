#include "app/MainWindow.h"
#include "app/ChromeIconButton.h"
#include "editor/ShortcutSettings.h"

#include "app/MarkdownSettings.h"
#include "app/FileOpenConfirmation.h"
#include "app/FileOpenProtection.h"
#include "app/SourceEditorBackend.h"
#include "app/RenderEditorBackend.h"
#include "app/StatusBarWidget.h"
#include "document/BlockPredicates.h"
#include "editor/EditorView.h"
#include "editor/BlockEditContext.h"
#include "editor/SourceEditorWidget.h"
#include "editor/FindBarWidget.h"

#include <QAction>
#include <QContextMenuEvent>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QIcon>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScopedValueRollback>
#include <QSettings>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QSplitter>
#include <QTabBar>
#include <QTabWidget>
#include <QToolButton>
#include <QTimer>
#include <QVariantMap>

#include <cmath>
#include <utility>

namespace {

class TabLockIndicator final : public QWidget {
public:
  explicit TabLockIndicator(QWidget* parent) : QWidget(parent) {
    setObjectName(QStringLiteral("TabLockIndicator"));
    setFixedSize(16, 20);
    setAttribute(Qt::WA_TransparentForMouseEvents);
  }

protected:
  void paintEvent(QPaintEvent*) override {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.translate(1, 3);
    painter.setPen(QPen(palette().color(QPalette::WindowText), 1.3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    QPainterPath shackle;
    shackle.moveTo(4.5, 6);
    shackle.lineTo(4.5, 4.5);
    shackle.cubicTo(4.5, 1, 9.5, 1, 9.5, 4.5);
    shackle.lineTo(9.5, 6);
    painter.drawPath(shackle);
    painter.drawRoundedRect(QRectF(3, 6, 8, 6.5), 1.4, 1.4);
  }
};

QString pathKey(const QString& path) {
  if (path.isEmpty()) {
    return {};
  }
  const QFileInfo info(path);
  QString key = info.canonicalFilePath();
  if (key.isEmpty()) {
    key = info.absoluteFilePath();
  }
#ifdef Q_OS_WIN
  key = key.toCaseFolded();
#endif
  return key;
}

qsizetype sourceOffset(muffin::DocumentTab* document, const muffin::CursorPosition& cursor) {
  muffin::BlockEditContextResolver resolver(&document->session, &document->editorController.selection());
  const auto* node = document->session.document().node(cursor.blockId);
  // Literal controllers also produce block-local source offsets. Their text
  // offset is authoritative; never persist it as a document-wide position.
  if (node && muffin::isLiteralBlockType(node->type()) && !cursor.afterBlock && !cursor.text.inMeta)
    return resolver.literalContentStartOffset(*node) + cursor.text.textOffset;
  if (cursor.text.sourceOffset >= 0)
    return cursor.text.sourceOffset;
  muffin::BlockEditContext context;
  const auto id = cursor.text.nodeId.isValid() ? cursor.text.nodeId : cursor.blockId;
  if (resolver.forBlock(id, context)) {
    qsizetype local = 0;
    if (context.inlineProjection.sourceOffsetForVisibleOffset(cursor.text.textOffset, local))
      return context.contentRange.byteStart + local;
  }
  if (const auto* sourceNode = document->session.document().node(id))
    return cursor.afterBlock ? sourceNode->sourceRange().byteEnd : sourceNode->sourceRange().byteStart;
  return 0;
}

QVariantMap literalPosition(muffin::DocumentTab* document, const muffin::CursorPosition& cursor) {
  const auto* node = document->session.document().node(cursor.blockId);
  if (!node || !muffin::isLiteralBlockType(node->type()) || cursor.afterBlock || cursor.text.inMeta)
    return {};
  return {{QStringLiteral("block"), qlonglong(node->sourceRange().byteStart)},
          {QStringLiteral("offset"), qlonglong(cursor.text.textOffset)}};
}

QVariantMap viewportState(const muffin::ViewportPosition& position) {
  return {{QStringLiteral("source"), qlonglong(position.sourceOffset)},
          {QStringLiteral("screenY"), position.screenOffset},
          {QStringLiteral("horizontal"), position.horizontal},
          {QStringLiteral("text"), position.textAnchor},
          {QStringLiteral("start"), position.atStart}};
}

muffin::ViewportPosition viewportPosition(const QVariantMap& state) {
  muffin::ViewportPosition position;
  position.sourceOffset = state.value(QStringLiteral("source"), -1).toLongLong();
  const auto y = state.value(QStringLiteral("screenY")).toDouble();
  position.screenOffset = std::isfinite(y) ? qBound(-1000000.0, y, 1000000.0) : 0;
  position.horizontal = qMax(0, state.value(QStringLiteral("horizontal")).toInt());
  position.textAnchor = state.value(QStringLiteral("text")).toBool();
  position.atStart = state.value(QStringLiteral("start")).toBool();
  return position;
}

} // namespace

QList<muffin::DocumentTab*> muffin::MainWindow::documentTabs() const {
  QList<DocumentTab*> documents;
  for (int i = 0; i < tabs_->count(); ++i) {
    documents.append(static_cast<DocumentTab*>(tabs_->widget(i)));
  }
  return documents;
}

bool muffin::MainWindow::isPathOpen(const QString& path, const DocumentSession* except) const {
  const QString key = pathKey(path);
  for (DocumentTab* document : documentTabs()) {
    if (&document->session != except && !key.isEmpty() &&
        (pathKey(document->session.filePath()) == key || pathKey(document->pendingOpenPath) == key)) {
      return true;
    }
  }
  return false;
}

void muffin::MainWindow::configureTab(DocumentTab* document) {
  const RenderTheme theme = themeManager_.currentTheme(zoomPercent_, fontSizePx_, TypographyOverrides::load());
  document->renderView->setTheme(theme);
  document->editor->setTheme(theme);
  document->setSplitTheme(theme);
  document->openConfirmation->setTheme(theme);
  document->renderView->setZoomPercent(zoomPercent_);
  document->editor->setZoomPercent(zoomPercent_);
  document->renderView->setFontSizePx(fontSizePx_);
  document->editor->setFontSizePx(fontSizePx_);
  document->renderView->setBlockHandlesEnabled(
      QSettings().value(QStringLiteral("editor/blockHandlesEnabled"), false).toBool());
  document->renderView->setContentWidthPx(contentWidthPx_);
  const bool smooth = !reducedMotion();
  document->renderView->setSmoothAnimationsEnabled(smooth);
  document->editor->setSmoothAnimationsEnabled(smooth);
  if (document->findBar)
    document->findBar->setSmoothAnimationsEnabled(smooth);
  document->setFocusMode(focusMode_);
  applyEditingLockedTo(document); // a tab opened while 锁定编辑 starts locked too
  document->setTypewriterMode(typewriterMode_,
                              QSettings().value(QStringLiteral("editor/typewriterCursorMiddle"), true).toBool());
  if (const QAction* wrap = commands_.action(QStringLiteral("view.word_wrap"))) {
    document->editor->setWordWrapEnabled(wrap->isChecked());
  }
}

muffin::DocumentTab* muffin::MainWindow::createDocumentTab() {
  auto* document = new DocumentTab(tabs_);
  document->renderView->setThemeViewport(this);
  document->session.setParseOptions(markdownParseOptions());
  document->editorController.inputController().setEmojiProvider(&emojiProvider_);
  configureTab(document);
  if (!tab_->searchSourceFallback)
    document->setViewMode(tab_->viewMode());
  connectEditorSignals(document);
  connectRenderSignals(document);
  connectSessionSignals(document);
  connectFindBarSignals(document);
  document->renderView->setDocument(document->session.document(), {});
  // The first tab remains active until the new page has been initialized.
  const QSignalBlocker blocker(tabs_);
  tabs_->addTab(document, document->session.displayName());
  setupTabButton(document);
  updateTabLabel(document);
  updateTabBarVisibility();
  return document;
}

bool muffin::MainWindow::eventFilter(QObject* watched, QEvent* event) {
  if (watched == tabs_->tabBar() && event->type() == QEvent::ContextMenu) {
    auto* context = static_cast<QContextMenuEvent*>(event);
    auto* bar = tabs_->tabBar();
    const int index =
        context->reason() == QContextMenuEvent::Keyboard ? tabs_->currentIndex() : bar->tabAt(context->pos());
    if (index >= 0)
      buildTabContextMenu(index, context->globalPos());
    return true;
  }
  if (watched == tabs_->tabBar() && event->type() == QEvent::MouseButtonRelease) {
    auto* mouse = static_cast<QMouseEvent*>(event);
    if (mouse->button() == Qt::MiddleButton) {
      const int index = tabs_->tabBar()->tabAt(mouse->position().toPoint());
      if (index >= 0 && !static_cast<DocumentTab*>(tabs_->widget(index))->pinned)
        closeTab(index);
      return true;
    }
  }
  return QMainWindow::eventFilter(watched, event);
}

void muffin::MainWindow::setupTabButton(DocumentTab* document) {
  const int index = tabs_->indexOf(document);
  if (QWidget* old = tabs_->tabBar()->tabButton(index, QTabBar::RightSide)) {
    old->deleteLater();
  }
  auto* controls = new QWidget(tabs_->tabBar());
  controls->setObjectName(QStringLiteral("TabControls"));
  auto* layout = new QHBoxLayout(controls);
  // Leave breathing room between the trailing button's hover circle and the
  // tab outline without shrinking its click target or shifting its artwork.
  layout->setContentsMargins(0, 0, 6, 0);
  layout->setSpacing(2);
  auto* lock = new TabLockIndicator(controls);
  lock->setVisible(editingLocked(document));
  layout->addWidget(lock);
  auto* button = new ChromeIconButton(controls, 20);
  button->setObjectName(document->pinned ? QStringLiteral("PinTabButton") : QStringLiteral("CloseTabButton"));
  if (document->pinned) {
    button->setSvgIcon(QStringLiteral(":/icons/ui/pin.svg"));
  } else {
    button->setSvgIcon(QStringLiteral(":/icons/ui/close.svg"));
  }
  button->setIconSize(QSize(14, 14));
  button->setFixedSize(20, 20);
  button->setAutoRaise(true);
  button->setToolTip(document->pinned ? tr("Unpin Tab") : tr("Close Tab"));
  button->setAccessibleName(button->toolTip());
  layout->addWidget(button);
  tabs_->tabBar()->setTabButton(index, QTabBar::RightSide, controls);
  connect(button, &QToolButton::clicked, document->windowConnections, [this, document] {
    if (document->pinned)
      setTabPinned(document, false);
    else
      closeTab(tabs_->indexOf(document));
  });
  updateTabLabel(document);
}

void muffin::MainWindow::updateTabBarVisibility() {
  const bool multipleDocuments = tabs_->count() > 1 || (tab_ && tab_->pinned);
  tabs_->tabBar()->setVisible(multipleDocuments);
  // A visible corner widget reserves a row even when QTabBar auto-hides.
  if (QWidget* button = tabs_->cornerWidget()) {
    button->setVisible(multipleDocuments);
  }
}

void muffin::MainWindow::retranslateTabs() {
  tabs_->tabBar()->setAccessibleName(tr("Open Documents"));
  auto* button = tabs_->findChild<QToolButton*>(QStringLiteral("NewTabButton"));
  if (button) {
    const auto key = ShortcutSettings::instance().sequence(QStringLiteral("file.new"), QKeySequence::New);
    button->setToolTip(tr("New Tab") + (key.isEmpty()
                                            ? QString()
                                            : QStringLiteral(" (%1)").arg(key.toString(QKeySequence::NativeText))));
    button->setAccessibleName(tr("New Tab"));
  }
  for (DocumentTab* document : documentTabs()) {
    document->openConfirmation->retranslateUi();
    updateTabLabel(document);
    if (auto* controls = tabs_->tabBar()->tabButton(tabs_->indexOf(document), QTabBar::RightSide)) {
      auto* close = controls->findChild<QToolButton*>();
      close->setToolTip(document->pinned ? tr("Unpin Tab") : tr("Close Tab"));
      close->setAccessibleName(close->toolTip());
    }
  }
}

bool muffin::MainWindow::hasOpenFile(const QString& path) const {
  return isPathOpen(path);
}

bool muffin::MainWindow::openFile(QString path) {
  return openFileImpl(std::move(path), false);
}

bool muffin::MainWindow::openFileImpl(QString path, bool importCopy) {
  if (workspaceWriteInProgress_)
    return false;
  if (path.isEmpty()) {
    path = tab_->fileController.chooseOpenPath(this);
    if (path.isEmpty()) {
      return false;
    }
  }
  const QString key = pathKey(path);
  for (DocumentTab* document : documentTabs()) {
    if (!importCopy && (pathKey(document->session.filePath()) == key || pathKey(document->pendingOpenPath) == key)) {
      tabs_->setCurrentWidget(document);
      if (document->pendingOpenPath.isEmpty())
        document->viewStack->currentWidget()->setFocus();
      else
        document->openConfirmation->setFocus();
      if (document->pendingOpenPath.isEmpty())
        addRecentFile(document->session.filePath());
      return true;
    }
  }
  // Reuse the pristine startup page; an edited untitled document is always retained.
  const bool reuse = !tab_->pinned && tab_->pendingOpenPath.isEmpty() && tab_->session.filePath().isEmpty() &&
                     !tab_->session.document().isModified() && tab_->session.markdownText().isEmpty() &&
                     !tab_->session.isOpenInProgress() && !tab_->editorController.canUndo() &&
                     !tab_->editorController.canRedo() && !tab_->editor->canUndo() && !tab_->editor->canRedo();
  DocumentTab* document = reuse ? tab_ : createDocumentTab();
  document->pendingImportCopy = importCopy;
  const QString absolutePath = QFileInfo(path).absoluteFilePath();
  const auto warnings = file_open_protection::warningsForFile(absolutePath);
  if (warnings.any()) {
    document->openReturnTab = tab_;
    document->pendingOpenPath = absolutePath;
    document->session.setOpenConfirmationPending(true);
    document->openConfirmation->setFile(absolutePath, warnings);
    document->contentStack->setCurrentWidget(document->openConfirmation);
    tabs_->setCurrentWidget(document);
    updateTitle();
    document->openConfirmation->setFocus();
    return true;
  }
  if (!loadFileIntoTab(document, absolutePath)) {
    document->pendingImportCopy = false;
    if (!reuse) {
      const QSignalBlocker blocker(tabs_);
      tabs_->removeTab(tabs_->indexOf(document));
      updateTabBarVisibility();
      delete document;
    }
    return false;
  }
  return true;
}

bool muffin::MainWindow::loadFileIntoTab(DocumentTab* document, const QString& path) {
  if (!document->fileController.open(document->session, this, path))
    return false;
  document->editorController.clearHistoryAndSelection();
  document->lastExport.reset();
  tabs_->setCurrentWidget(document);
  updateTabLabel(document);
  if (!document->pendingImportCopy)
    addRecentFile(document->session.filePath());
  saveSessionState();
  return true;
}

void muffin::MainWindow::confirmPendingFileOpen(DocumentTab* document) {
  if (document->pendingOpenPath.isEmpty())
    return;
  // Keep the guard up and the model read-only through the synchronous read/decode step.
  document->openConfirmation->setEnabled(false);
  if (!loadFileIntoTab(document, document->pendingOpenPath)) {
    cancelPendingFileOpen(document);
    return;
  }
  document->pendingOpenPath.clear();
  document->openReturnTab.clear();
  document->session.setOpenConfirmationPending(false);
  if (document->pendingRecoveredDraftText) {
    document->session.setMarkdownText(std::move(*document->pendingRecoveredDraftText), true);
    document->draftKey = std::move(document->pendingRecoveredDraftKey);
    document->pendingRecoveredDraftText.reset();
  }
  document->contentStack->setCurrentIndex(0);
  document->openConfirmation->setEnabled(true);
  updateTitle();
  saveSessionState();
  document->viewStack->currentWidget()->setFocus();
  QTimer::singleShot(0, document->windowConnections, [this, document] { restoreTabViewState(document); });
}

void muffin::MainWindow::cancelPendingFileOpen(DocumentTab* document) {
  if (document->pendingOpenPath.isEmpty())
    return;
  if (pendingNavigation_ && pendingNavigation_->destination == document)
    pendingNavigation_.reset();
  const auto previous = document->openReturnTab;
  document->pendingOpenPath.clear();
  document->openReturnTab.clear();
  document->pendingViewState.reset();
  document->pendingImportCopy = false;
  document->pendingRecoveredDraftText.reset();
  document->pendingRecoveredDraftKey.clear();
  document->pendingSearchFingerprint.reset();
  document->session.setOpenConfirmationPending(false);
  document->contentStack->setCurrentIndex(0);
  document->openConfirmation->setEnabled(true);
  if (previous == document) {
    updateTitle();
    document->viewStack->currentWidget()->setFocus();
    saveSessionState();
  } else {
    // Defer destruction until the clicked signal has unwound.
    QTimer::singleShot(0, document->windowConnections, [this, document, previous] {
      closeTab(tabs_->indexOf(document));
      if (previous && tabs_->indexOf(previous) >= 0)
        tabs_->setCurrentWidget(previous);
    });
  }
}

bool muffin::MainWindow::startNewDocument() {
  DocumentTab* document = createDocumentTab();
  tabs_->setCurrentWidget(document);
  return true;
}

void muffin::MainWindow::activateTab(int index) {
  if (index < 0) {
    return;
  }
  auto* next = static_cast<DocumentTab*>(tabs_->widget(index));
  if (tab_ != next && !suppressSaveOnTabSwitch_ && !tab_->session.filePath().isEmpty() &&
      tab_->session.document().isModified() && tab_->pendingExternalFileChangePath != tab_->session.filePath() &&
      QSettings().value(QStringLiteral("files/autoSaveOnSwitch"), false).toBool()) {
    tab_->fileController.save(tab_->session, this);
  }
  tab_ = next;
  applyEditingLockedTo(tab_); // 独立标签页: 各页签保持自己的锁定状态; 全局窗口: 统一重新落状态
  syncLockEditingAction();
  if (pendingNavigation_ && pendingNavigation_->destination != next)
    pendingNavigation_.reset();
  QTimer::singleShot(0, next->windowConnections, [this, next] { applySearchNavigation(next); });
  if (tab_->pendingTheme) {
    auto theme = std::move(*tab_->pendingTheme);
    tab_->pendingTheme.reset();
    tab_->renderView->setTheme(theme);
    tab_->editor->setTheme(theme);
    tab_->setSplitTheme(theme);
    tab_->openConfirmation->setTheme(theme);
  }
  wordCountTimer_->stop();
  outlineTimer_->stop();
  tab_->outlineDirty = true; // the shared sidebar last displayed another tab
  tab_->wordCountDirty = true;
  if (QAction* action = commands_.action(QStringLiteral("view.source_mode"))) {
    const QSignalBlocker blocker(action);
    action->setChecked(tab_->viewMode() == DocumentViewMode::Source);
  }
  if (auto* action = commands_.action(QStringLiteral("view.split")))
    action->setChecked(tab_->viewMode() == DocumentViewMode::Split);
  sourceModeButton_->setChecked(tab_->viewMode() == DocumentViewMode::Source);
  splitViewButton_->setChecked(tab_->viewMode() == DocumentViewMode::Split);
  if (tab_->renderViewDirty && tab_->hasRenderPane() && !tab_->session.isOpenInProgress()) {
    tab_->ensureRenderViewCurrent();
  }
  tab_->renderView->refreshPendingResources();
  updateTitle();
  updateStatus();
  updateAllActions();
  refreshSidebarDocumentInfo();
  refreshSidebarOutline();
  updateWordCountNow();
  updateRenderCursorStatus(tab_->editorController.selection().currentHit());
  updateBlockSourceLabel(tab_->editorController.selection().currentHit());
  if (!tab_->pendingOpenPath.isEmpty())
    tab_->openConfirmation->setFocus(Qt::OtherFocusReason);
  else
    tab_->viewStack->currentWidget()->setFocus(Qt::OtherFocusReason);
  scheduleSessionSave();
  QTimer::singleShot(0, next->windowConnections, [this, next] { restoreTabViewState(next); });
  QTimer::singleShot(0, next->windowConnections, [this, next] { applyLinkNavigation(next); });
  QTimer::singleShot(0, this, &MainWindow::showNextExternalFileChange);
}

bool muffin::MainWindow::closeTab(int index) {
  const QScopedValueRollback<bool> switchGuard(suppressSaveOnTabSwitch_, true);
  const bool updatesWerePaused = sessionUpdatesPaused_;
  const QScopedValueRollback<bool> sessionGuard(sessionUpdatesPaused_, true);
  if (index < 0 || index >= tabs_->count()) {
    return false;
  }
  auto* document = static_cast<DocumentTab*>(tabs_->widget(index));
  DocumentTab* original = tab_;
  tabs_->setCurrentWidget(document);
  performAutoSave(document);
  snapshotDraft(document);
  if (!maybeSaveChanges()) {
    tabs_->setCurrentWidget(original);
    return false;
  }
  // Remember only accepted closes of real files. Discarded edits stay
  // discarded; reopening reads the current disk file through the usual guard.
  if (!document->session.filePath().isEmpty() && document->pendingOpenPath.isEmpty()) {
    closedFiles_.append({document->session.filePath(), tabViewState(document), document->editingLocked});
    if (closedFiles_.size() > 32)
      closedFiles_.removeFirst();
  }
  const bool closingOriginal = document == original;
  if (tabs_->count() == 1) {
    createDocumentTab();
  }
  tabs_->removeTab(tabs_->indexOf(document));
  updateTabBarVisibility();
  if (!closingOriginal) {
    tabs_->setCurrentWidget(original);
  }
  delete document;
  updateAllActions();
  sessionUpdatesPaused_ = updatesWerePaused;
  refreshSidebarDocumentInfo();
  saveSessionState();
  return true;
}

void muffin::MainWindow::reopenClosedFile() {
  if (workspaceWriteInProgress_ || closedFiles_.isEmpty())
    return;
  const auto closed = closedFiles_.takeLast();
  const bool alreadyOpen = isPathOpen(closed.path);
  if (openFile(closed.path)) {
    auto* document = tab_;
    // An already-open file retains its current view and edits.
    if (!alreadyOpen) {
      document->pendingViewState = closed.view;
      document->editingLocked = closed.editingLocked;
      setTabPinned(document, closed.view.value(QStringLiteral("pinned")).toBool());
      document->restoreViewMode(closed.view);
      applyEditingLockedTo(document);
      restoreTabViewState(document);
      updateTabLabel(document);
      activateTab(tabs_->currentIndex());
    }
  }
  updateAllActions();
}

void muffin::MainWindow::buildTabContextMenu(int index, QPoint globalPos) {
  QPointer<DocumentTab> document = static_cast<DocumentTab*>(tabs_->widget(index));
  if (!document)
    return;
  QMenu menu(this);
  menu.setObjectName(QStringLiteral("TabContextMenu"));
  const auto add = [&](const QString& label, std::function<void()> handler) {
    auto* action = menu.addAction(label);
    connect(action, &QAction::triggered, &menu, [document, handler = std::move(handler)] {
      if (document)
        handler();
    });
    return action;
  };
  auto* close = add(tr("Close Tab"), [this, document] { closeTab(tabs_->indexOf(document)); });
  close->setShortcut(commands_.action(QStringLiteral("file.close"))->shortcut());

  enum class Scope { Others, Right, Saved, All };
  const auto candidates = [this, document](Scope scope) {
    QList<DocumentTab*> result;
    if (!document)
      return result;
    const int clicked = tabs_->indexOf(document);
    for (auto* tab : documentTabs()) {
      if (tab->pinned)
        continue;
      if (scope == Scope::Others && tab == document)
        continue;
      if (scope == Scope::Right && tabs_->indexOf(tab) <= clicked)
        continue;
      if (scope == Scope::Saved && (tab->session.filePath().isEmpty() || tab->session.isOpenInProgress() ||
                                    tab->session.document().isModified()))
        continue;
      result.append(tab);
    }
    return result;
  };
  const auto addClose = [&](const QString& label, Scope scope) {
    add(label, [this, candidates, scope] { closeTabs(candidates(scope)); })->setEnabled(!candidates(scope).isEmpty());
  };
  addClose(tr("Close Others"), Scope::Others);
  addClose(tr("Close Tabs to the Right"), Scope::Right);
  addClose(tr("Close Saved Tabs"), Scope::Saved);
  addClose(tr("Close All Tabs"), Scope::All);
  menu.addSeparator();
  add(document->pinned ? tr("Unpin Tab") : tr("Pin Tab"),
      [this, document] { setTabPinned(document, !document->pinned); });
  auto* lock = add(editingLocked(document) ? tr("Unlock Editing") : tr("Lock Editing"),
                   [this, document] { setEditingLocked(document, !editingLocked(document)); });
  lock->setCheckable(true);
  lock->setChecked(editingLocked(document));
  lock->setEnabled(lockEditingEnabled());
  if (const auto* command = commands_.action(QStringLiteral("edit.lock_editing")))
    lock->setShortcut(command->shortcut());
  menu.addSeparator();
  const QString path = document->pendingOpenPath.isEmpty() ? document->session.filePath() : document->pendingOpenPath;
  add(tr("Copy Path"), [this, path] { copyPathToClipboard(path); })->setEnabled(!path.isEmpty());
#ifdef Q_OS_MACOS
  const QString reveal = tr("Reveal in Finder");
#elif defined(Q_OS_WIN)
  const QString reveal = tr("Reveal in File Explorer");
#else
  const QString reveal = tr("Reveal in File Manager");
#endif
  add(reveal, [this, path] { revealPathInManager(path); })->setEnabled(!path.isEmpty() && QFileInfo::exists(path));
  menu.addSeparator();
  add(tr("Move Tab to New Window"), [this, document] {
    moveTabToNewWindow(document);
  })->setEnabled(!document->session.isOpenInProgress());
  add(tr("Copy Tab to New Window"), [this, document] {
    copyTabToNewWindow(document);
  })->setEnabled(!document->session.isOpenInProgress());
  menu.exec(globalPos);
}

void muffin::MainWindow::closeTabs(const QList<DocumentTab*>& documents) {
  QList<QPointer<DocumentTab>> pending;
  for (auto* document : documents)
    pending.append(document);
  for (const auto& document : pending) {
    if (!document || document->pinned)
      continue;
    const int index = tabs_->indexOf(document);
    // Stop immediately on Cancel (or a failed save), keeping all later tabs.
    if (index >= 0 && !closeTab(index))
      break;
  }
}

void muffin::MainWindow::setTabPinned(DocumentTab* document, bool pinned) {
  if (tabs_->indexOf(document) < 0 || document->pinned == pinned)
    return;
  document->pinned = pinned;
  normalizePinnedTabs();
  setupTabButton(document);
  updateTabBarVisibility();
  saveSessionState();
}

void muffin::MainWindow::normalizePinnedTabs() {
  if (normalizingPinnedTabs_)
    return;
  const QScopedValueRollback<bool> guard(normalizingPinnedTabs_, true);
  QList<DocumentTab*> ordered;
  const auto documents = documentTabs();
  for (auto* document : documents)
    if (document->pinned)
      ordered.append(document);
  for (auto* document : documents)
    if (!document->pinned)
      ordered.append(document);
  for (int index = 0; index < ordered.size(); ++index) {
    const int from = tabs_->indexOf(ordered[index]);
    if (from != index)
      tabs_->tabBar()->moveTab(from, index);
  }
}

void muffin::MainWindow::moveTabToNewWindow(DocumentTab* document) {
  if (tabs_->indexOf(document) < 0 || document->session.isOpenInProgress())
    return;
  sessionSaveTimer_->stop();
  const QScopedValueRollback<bool> switchGuard(suppressSaveOnTabSwitch_, true);
  const QScopedValueRollback<bool> sessionGuard(sessionUpdatesPaused_, true);
  const auto view = tabViewState(document);
  auto* window = new MainWindow();
  window->setAttribute(Qt::WA_DeleteOnClose);
  auto* placeholder = window->tab_;
  {
    const QScopedValueRollback<bool> targetSwitchGuard(window->suppressSaveOnTabSwitch_, true);
    const QScopedValueRollback<bool> targetSessionGuard(window->sessionUpdatesPaused_, true);
    // Keep the page and both undo histories. Only callbacks tied to the old
    // window are retired; the document/session/view connections stay intact.
    delete document->windowConnections;
    document->windowConnections = new QObject(document);
    if (tabs_->count() == 1)
      createDocumentTab();
    tabs_->removeTab(tabs_->indexOf(document));
    updateTabBarVisibility();
    document->setParent(window->tabs_);
    document->pendingTheme.reset();
    document->editorController.inputController().setEmojiProvider(&window->emojiProvider_);
    window->configureTab(document);
    window->connectEditorSignals(document);
    window->connectRenderSignals(document);
    window->connectSessionSignals(document);
    window->connectFindBarSignals(document);
    document->pendingViewState = view;
    window->tabs_->addTab(document, document->session.displayName());
    window->setupTabButton(document);
    window->updateTabLabel(document);
    window->tabs_->setCurrentWidget(document);
    window->tabs_->removeTab(window->tabs_->indexOf(placeholder));
    delete placeholder;
    window->updateTabBarVisibility();
  }
  refreshSidebarDocumentInfo();
  window->show();
  window->activateTab(window->tabs_->currentIndex());
  window->raise();
  window->activateWindow();
  // The new foreground window becomes the session restored on next launch.
  window->saveSessionState();
}

void muffin::MainWindow::copyTabToNewWindow(DocumentTab* document) {
  if (tabs_->indexOf(document) < 0 || document->session.isOpenInProgress())
    return;
  sessionSaveTimer_->stop();
  const auto view = tabViewState(document);
  auto* window = new MainWindow();
  window->setAttribute(Qt::WA_DeleteOnClose);
  {
    const QScopedValueRollback<bool> sessionGuard(window->sessionUpdatesPaused_, true);
    auto* copy = window->tab_;
    copy->session.copyFileStateFrom(document->session);
    copy->session.setMarkdownText(document->session.markdownText().toString(),
                                  document->session.document().isModified());
    copy->pinned = document->pinned;
    copy->pendingViewState = view;
    copy->restoreViewMode(view);
    window->setupTabButton(copy);
    window->updateTabLabel(copy);
    window->updateTabBarVisibility();
  }
  window->show();
  window->activateTab(window->tabs_->currentIndex());
  window->raise();
  window->activateWindow();
  window->saveSessionState();
}

void muffin::MainWindow::scheduleSessionSave() {
  if (!sessionUpdatesPaused_ && sessionSaveTimer_)
    sessionSaveTimer_->start();
}

void muffin::MainWindow::saveSessionState() {
  if (sessionUpdatesPaused_ || !tabs_ || !sidebar_)
    return;
  if (sessionSaveTimer_)
    sessionSaveTimer_->stop();
  QSettings settings;
  settings.setValue(QStringLiteral("session/window"), sessionState());
  settings.sync();
}

QVariantMap muffin::MainWindow::sessionState() const {
  QStringList files;
  QVariantList views;
  int active = -1;
  for (auto* document : documentTabs()) {
    if (!document->pendingOpenPath.isEmpty())
      continue;
    const QString path = document->session.filePath();
    // Unsaved contents belong to draft recovery, never to settings. Keep empty
    // tab placeholders only when they are part of a multi-document session.
    if (path.isEmpty() && (document->session.document().isModified() || (tabs_->count() == 1 && !document->pinned)))
      continue;
    if (document == tab_)
      active = files.size();
    files.append(path);
    views.append(tabViewState(document));
  }
  const QVariantMap snapshot{{QStringLiteral("version"), 1},
                             {QStringLiteral("files"), files},
                             {QStringLiteral("active"), active},
                             {QStringLiteral("views"), views},
                             {QStringLiteral("folder"), sidebar_->folderRoot()},
                             {QStringLiteral("folderState"), sidebar_->folderState()},
                             {QStringLiteral("expanded"), sidebar_->expandedFolders()}};
  return snapshot;
}

QVariantMap muffin::MainWindow::tabViewState(DocumentTab* document) const {
  if (document->pendingViewState) {
    auto state = *document->pendingViewState;
    state.insert(QStringLiteral("pinned"), document->pinned);
    return state;
  }
  const bool source = document->hasSourcePane();
  if (source && document->searchSourceFallback) {
    const auto offset = qMax<qsizetype>(0, document->editor->cursorPosition());
    return {{QStringLiteral("version"), 1},
            {QStringLiteral("sourceMode"), false},
            {QStringLiteral("pinned"), document->pinned},
            {QStringLiteral("hasCursor"), true},
            {QStringLiteral("anchor"), qlonglong(offset)},
            {QStringLiteral("focus"), qlonglong(offset)},
            {QStringLiteral("viewport"), viewportState({offset, 0, 0, true, false})}};
  }
  QVariantMap state{{QStringLiteral("version"), 1},
                    {QStringLiteral("sourceMode"), source},
                    {QStringLiteral("pinned"), document->pinned}};
  state.insert(QStringLiteral("splitView"), document->viewMode() == DocumentViewMode::Split);
  state.insert(QStringLiteral("splitReturnSource"), document->singleViewMode() == DocumentViewMode::Source);
  state.insert(QStringLiteral("synchronizedScrolling"), document->synchronizedScrolling());
  state.insert(QStringLiteral("splitVertical"), document->splitOrientation() == Qt::Vertical);
  state.insert(QStringLiteral("splitPreviewFirst"), document->previewFirst());
  const auto sizes = document->splitSizes();
  state.insert(QStringLiteral("splitSizes"), QVariantList{sizes[0], sizes[1]});
  if (document->viewMode() == DocumentViewMode::Split) {
    state.insert(QStringLiteral("previewViewport"), viewportState(document->renderView->viewportPosition()));
  }
  if (source) {
    state.insert(QStringLiteral("anchor"), qlonglong(document->editor->anchorPosition()));
    state.insert(QStringLiteral("focus"), qlonglong(document->editor->cursorPosition()));
    state.insert(QStringLiteral("hasCursor"), true);
    state.insert(QStringLiteral("viewport"), viewportState(document->editor->viewportPosition()));
  } else {
    const auto& selection = document->editorController.selection();
    state.insert(QStringLiteral("hasCursor"), selection.hasCursor());
    if (selection.hasCursor()) {
      const auto range = selection.selection();
      state.insert(QStringLiteral("anchor"), qlonglong(sourceOffset(document, range.anchor)));
      state.insert(QStringLiteral("focus"), qlonglong(sourceOffset(document, range.focus)));
      state.insert(QStringLiteral("anchorAfter"), range.anchor.afterBlock);
      state.insert(QStringLiteral("focusAfter"), range.focus.afterBlock);
      state.insert(QStringLiteral("anchorMeta"), range.anchor.text.inMeta);
      state.insert(QStringLiteral("focusMeta"), range.focus.text.inMeta);
      state.insert(QStringLiteral("anchorLiteral"), literalPosition(document, range.anchor));
      state.insert(QStringLiteral("focusLiteral"), literalPosition(document, range.focus));
      state.insert(QStringLiteral("htmlEditing"), document->editorController.htmlLiteral().isEditing());
    }
    state.insert(QStringLiteral("viewport"), viewportState(document->renderView->viewportPosition()));
  }
  return state;
}

void muffin::MainWindow::restoreTabViewState(DocumentTab* document) {
  if (!document->pendingViewState || document != tab_ || sessionUpdatesPaused_ ||
      !document->pendingOpenPath.isEmpty() || document->session.isOpenInProgress() || !document->isVisible())
    return;
  const QScopedValueRollback<bool> guard(restoringViewState_, true);
  const auto state = *document->pendingViewState;
  const auto& text = document->session.markdownText();
  const auto bounded = [&](qlonglong offset) {
    auto result = qBound<qsizetype>(0, offset, text.size());
    if (result > 0 && result < text.size() && text.at(result).isLowSurrogate() && text.at(result - 1).isHighSurrogate())
      --result;
    return result;
  };
  const auto anchor = bounded(state.value(QStringLiteral("anchor")).toLongLong());
  const auto focus = bounded(state.value(QStringLiteral("focus")).toLongLong());
  auto viewport = viewportPosition(state.value(QStringLiteral("viewport")).toMap());
  if (viewport.sourceOffset >= 0)
    viewport.sourceOffset = bounded(viewport.sourceOffset);
  if (document->hasSourcePane()) {
    document->editor->setSelection(anchor, focus);
    document->editor->restoreViewportPosition(viewport);
    if (document->viewMode() == DocumentViewMode::Split) {
      document->ensureRenderViewCurrent();
      auto previewViewport = viewportPosition(state.value(QStringLiteral("previewViewport")).toMap());
      if (document->synchronizedScrolling() || previewViewport.sourceOffset < 0)
        previewViewport = viewport;
      document->renderView->restoreViewportPosition(
          previewViewport, document->editorController.cursorForSourceOffset(previewViewport.sourceOffset));
    }
  } else {
    document->ensureRenderViewCurrent();
    // Literal editing modes need a real hit, so retain the whole restoration
    // request until the prepared layout can resolve the target accurately.
    if (document->renderView->isLayoutPending())
      return;
    if (state.value(QStringLiteral("hasCursor")).toBool()) {
      SelectionRange range{document->editorController.cursorForSourceOffset(anchor),
                           document->editorController.cursorForSourceOffset(focus)};
      const auto restoreLiteral = [&](CursorPosition& cursor, const QVariantMap& saved) {
        if (saved.isEmpty())
          return;
        auto target = document->editorController.cursorForSourceOffset(
            bounded(saved.value(QStringLiteral("block")).toLongLong()));
        const auto* node = document->session.document().node(target.blockId);
        if (!node || !isLiteralBlockType(node->type()))
          return;
        const auto literal = node->literal();
        target.text.textOffset =
            qBound<qsizetype>(0, saved.value(QStringLiteral("offset")).toLongLong(), literal.size());
        if (target.text.textOffset > 0 && target.text.textOffset < literal.size() &&
            literal.at(target.text.textOffset).isLowSurrogate() &&
            literal.at(target.text.textOffset - 1).isHighSurrogate())
          --target.text.textOffset;
        cursor = target;
        cursor.text.sourceOffset = sourceOffset(document, cursor);
      };
      restoreLiteral(range.anchor, state.value(QStringLiteral("anchorLiteral")).toMap());
      restoreLiteral(range.focus, state.value(QStringLiteral("focusLiteral")).toMap());
      range.anchor.afterBlock = state.value(QStringLiteral("anchorAfter")).toBool();
      range.focus.afterBlock = state.value(QStringLiteral("focusAfter")).toBool();
      range.anchor.text.inMeta = state.value(QStringLiteral("anchorMeta")).toBool();
      range.focus.text.inMeta = state.value(QStringLiteral("focusMeta")).toBool();
      const auto hit = document->renderView->hitForCursorPosition(range.focus);
      if (hit.zone == HitTestResult::Zone::Code || hit.zone == HitTestResult::Zone::Math ||
          hit.zone == HitTestResult::Zone::FrontMatter ||
          (hit.zone == HitTestResult::Zone::Html && state.value(QStringLiteral("htmlEditing")).toBool())) {
        document->editorController.activateHit(hit);
        if (hit.zone == HitTestResult::Zone::Html)
          document->editorController.enterHtmlEditMode();
      }
      document->editorController.selection().setSelection(range);
    } else {
      document->editorController.selection().clear();
    }
    document->renderView->restoreViewportPosition(
        viewport, document->editorController.cursorForSourceOffset(viewport.sourceOffset));
  }
  document->pendingViewState.reset();
}

void muffin::MainWindow::closeFolder() {
  sidebarFolderRoot_.clear();
  sidebar_->setFolderRoot({});
  saveSessionState();
}

void muffin::MainWindow::cycleTab(bool forward) {
  const int count = tabs_->count();
  tabs_->setCurrentIndex((tabs_->currentIndex() + (forward ? 1 : count - 1)) % count);
}

void muffin::MainWindow::updateTabLabel(DocumentTab* document) {
  const int index = tabs_->indexOf(document);
  if (index < 0) {
    return;
  }
  const QString path = document->pendingOpenPath.isEmpty() ? document->session.filePath() : document->pendingOpenPath;
  const QString name = path.isEmpty() ? document->session.displayName() : QFileInfo(path).fileName();
  tabs_->setTabText(index, name + (document->session.document().isModified() ? QStringLiteral(" *") : QString()));
  const bool locked = editingLocked(document);
  tabs_->setTabToolTip(
      index,
      (path.isEmpty() ? name : path) +
          (locked ? QLatin1Char('\n') + tr("Editing is locked. Unlock editing to change this document.") : QString()));
  tabs_->tabBar()->setAccessibleTabName(index, name + (locked ? tr(" (Editing Locked)") : QString()));
  if (auto* controls = tabs_->tabBar()->tabButton(index, QTabBar::RightSide)) {
    auto* lock = controls->findChild<QWidget*>(QStringLiteral("TabLockIndicator"));
    lock->setToolTip(tr("Editing is locked. Unlock editing to change this document."));
    lock->setAccessibleName(tr(" (Editing Locked)").trimmed());
    if (lock->isHidden() == locked) {
      lock->setVisible(locked);
      // Reattach the resized group so QTabBar reserves its new width. Clear
      // first: assigning the same widget directly hides it in Qt's setter.
      tabs_->tabBar()->setTabButton(index, QTabBar::RightSide, nullptr);
      controls->adjustSize();
      tabs_->tabBar()->setTabButton(index, QTabBar::RightSide, controls);
    }
  }
}
