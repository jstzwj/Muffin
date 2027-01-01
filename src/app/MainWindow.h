#pragma once

#include "app/CommandRegistry.h"
#include "app/DocumentTab.h"
#include "app/CommandDeclarations.h"
#include "document/DocumentSession.h"
#include "app/EditorBackend.h"
#include "app/RenderCommandFacade.h"
#include "app/SidebarWidget.h"
#include "editor/EditorController.h"
#include "editor/EmojiProvider.h"
#include "io/FileController.h"
#include "app/DraftRecovery.h"
#include "app/DraftSnapshotWriter.h"
#include "app/WorkspaceSearch.h"
#include "app/WorkspaceReplace.h"
#include "export/ExportFormat.h"
#include "theme/ThemeManager.h"

#include <QHash>
#include <QMainWindow>
#include <QString>
#include <memory>

class QLabel;
class QMenu;
class QPrinter;
class QActionGroup;
class QTimer;
class QSplitter;
class QStackedWidget;
class QTabWidget;
class QToolButton;
class QWidget;
class QVariantAnimation;
class QPropertyAnimation;

namespace muffin {
namespace diag {
struct MemoryAccounting;
}

class EditorView;
class FindBarWidget;
class IntegratedMenuBar;
class SourceEditorWidget;
class StatusBarWidget;

class MainWindow final : public QMainWindow {
  friend struct diag::MemoryAccounting;
  Q_OBJECT

  // The command declaration table (CommandDeclarations.cpp) defines every
  // command's handler and enable/checked predicates against MainWindow state, so
  // it needs private access — a single narrow free-function friend rather than
  // the friend-classes removed in the binder→member split.
  friend const std::vector<CommandDeclaration>& commandDeclarations();

public:
  explicit MainWindow(QWidget* parent = nullptr);
  ~MainWindow() override;

  // True when opened or awaiting confirmation in its tab. Rejection happens asynchronously.
  bool openFile(QString path);
  bool hasOpenFile(const QString& path) const;
  // Open <path> as the sidebar folder root (switches to the Files panel).
  // Shared body of the File → Open Folder command and the new-window path,
  // and the entry point for the command-line --folder argument and the
  // Explorer "Open with Muffin" directory verb.
  void openFolderAtPath(QString path);
  // Restore the actual open tabs/workspace, independently of recent-file history.
  // Command-line files/folders and recovered drafts take precedence.
  void restoreStartupFile();
  // Offer to restore unsaved drafts left by a previous (crashed/closed-unsaved)
  // session. Returns true if at least one draft was restored. Called from main()
  // before restoreStartupFile() so a restored draft takes precedence.
  bool offerDraftRecovery();
  bool saveCurrentDocument();
  bool isDocumentModified() const;
  // Quit the application (File → Quit / macOS Cmd+Q). Closes every top-level
  // window so each checks all its tabs for unsaved changes; the event loop
  // ends when the last window closes.
  void quitApplication();
  // Update shutdown is prepared across every window before any window closes.
  bool prepareUpdateClose();
  void finishUpdateClose(bool approved);
  QVariantMap sessionState() const;
  void restoreSessionState(const QVariantMap& snapshot);

  // Composite editor-state queries backing the command declaration predicates
  // (CommandDeclarations.cpp). Exposed so the predicate table — which lives
  // outside the class — can evaluate enable/checked state without private access
  // or a scatter of friend helpers.
  bool commandHasCursor() const;
  bool commandHasSelection() const;
  bool commandOnEditableParagraph() const;
  int commandHeadingLevel() const;
  bool commandInlineFormatEnabled() const;
  bool commandSingleInlineSelection() const;
  bool commandInTableCell() const;
  bool commandOnImage() const;
  bool commandOnLocalImage() const;
  CursorFormatState commandInlineFormats() const;
  QString commandEditingDisabledReason() const;

  // 锁定编辑 (locked editing). The rendered view drops its caret and inline popups,
  // the source view goes read-only, and the session rejects incremental edits, while
  // mouse selection and context menus keep working. Preferences → Editor decides
  // whether each tab keeps its own lock (独立标签页, default) or one lock covers the
  // whole window (全局窗口).
  void setEditingLocked(bool locked);
  void toggleEditingLocked();
  bool editingLocked() const;
  bool lockEditingEnabled() const { return lockEditingEnabled_; }
  bool lockEditingPerTab() const { return lockEditingPerTab_; }
  // Re-read the editor/lockEditing* preferences and re-assert the state on every tab.
  void applyLockEditingSettings();

protected:
  bool eventFilter(QObject* watched, QEvent* event) override;
  void closeEvent(QCloseEvent* event) override;
  void changeEvent(QEvent* event) override;
  void showEvent(QShowEvent* event) override;
  void resizeEvent(QResizeEvent* event) override;
#if defined(Q_OS_WIN)
  bool nativeEvent(const QByteArray& eventType, void* message, qintptr* result) override;
#endif

private:
  bool confirmWindowClose();
  bool updateClosePrepared_ = false;
  bool updateCloseApproved_ = false;
  bool startNewDocument();
  bool loadFileIntoTab(DocumentTab* document, const QString& path);
  void confirmPendingFileOpen(DocumentTab* document);
  void cancelPendingFileOpen(DocumentTab* document);
  DocumentTab* createDocumentTab();
  void activateTab(int index);
  bool closeTab(int index);
  void reopenClosedFile();
  void buildTabContextMenu(int index, QPoint globalPos);
  void closeTabs(const QList<DocumentTab*>& documents);
  void setTabPinned(DocumentTab* document, bool pinned);
  void normalizePinnedTabs();
  void moveTabToNewWindow(DocumentTab* document);
  void copyTabToNewWindow(DocumentTab* document);
  void cycleTab(bool forward);
  void updateTabLabel(DocumentTab* tab);
  void setupTabButton(DocumentTab* tab);
  void updateTabBarVisibility();
  void saveSessionState();
  void scheduleSessionSave();
  QVariantMap tabViewState(DocumentTab* document) const;
  void restoreTabViewState(DocumentTab* document);
  void closeFolder();
  void retranslateTabs();
  void configureTab(DocumentTab* tab);
  QList<DocumentTab*> documentTabs() const;
  bool isPathOpen(const QString& path, const DocumentSession* except = nullptr) const;
  // F6 / Shift+F6 pane cycling: editor → sidebar → find bar (when visible), wrapping. Gives
  // keyboard-only users a way between the main regions that does not depend on Tab (which the
  // editor canvas consumes for content).
  void cycleFocus(bool forward);
  // Create and register one QAction for a declared command, pulling its label,
  // shortcut, checkable state and action-group from the declaration table. The
  // menu walker (buildMenus) calls this for every Action item in mainMenuSpec().
  QAction* registerAction(QMenu* menu, const QString& id);

  void setupUi();
  void setupMenuBar();
  void ensureIntegratedTitleBarFrame();
  // Update menu action labels and menu/submenu titles in place for a locale
  // change — unlike setupMenuBar(), this deletes/recreates nothing (which is what
  // made the language switch crash: deleting menu actions while Qt still has
  // LanguageChange events pending for them corrupted the heap).
  void retranslateMenuTexts();
  void setupStatusBar();
  void setupConnections();
  void retranslateUi();

  // Command binding and per-domain action enable/checked refresh. These were
  // once free functions in a friend MainWindowActionBinder; they are members now
  // so MainWindow carries no friend coupling and the binding lives with the
  // window like the other MainWindow*.cpp partials.
  void bindCommands();
  bool commandEnabled(const CommandDeclaration& declaration) const;
  void restorePersistentActionStates();
  void updateFileActions();
  void updateEditActions();
  void updateTableActions();
  void updateParagraphActions();
  void updateCodeActions();
  void updateHtmlActions();
  void updateMathActions();
  void updateImageActions();
  void updateFormatActions();
  void updateContextActions();
  void updateThemeActions();
  // Sync the radio-style checkmarks in the Theme menu to the active theme.
  // Called from applyTheme — the single choke point every theme change flows
  // through (incl. the startup restore) — so the checks can never desync from
  // the visuals. Lighter than rebuildThemesMenu: no QActions are created/removed.
  void updateThemeChecks();
  // Apply every command's enabled/checked predicate within one category (the
  // per-domain update*Actions above are thin wrappers around this so call sites
  // stay unchanged). updateAllActions() refreshes every category.
  void updateActionsForCategory(CommandCategory category);
  void updateAllActions();
  void scheduleEditorStateRefresh();

  // Qt signal wiring, split out for readability (formerly MainWindowSignalBinder).
  void connectEditorSignals(DocumentTab* tab);
  void connectRenderSignals(DocumentTab* tab);
  void connectSessionSignals(DocumentTab* tab);
  void queueExternalFileChange(DocumentTab* tab);
  void showNextExternalFileChange();
  void connectApplicationSignals();
  void connectFindBarSignals(DocumentTab* tab);
  void connectChromeSignals();
  void connectSidebarSignals();

  // Menu bar built from mainMenuSpec() (CommandDeclarations.cpp). setupMenuBar()
  // clears and calls buildMenus(); retranslateUi() calls setupMenuBar() to
  // rebuild with retranslated labels.
  void buildMenus();
  void buildMenuItems(QMenu* parent, const std::vector<MenuItem>& items);

  void updateTitle();
  // Keep the 锁定编辑 menu action's check mark and flipping label in sync with the
  // effective state of the active tab.
  void syncLockEditingAction();
  bool editingLocked(const DocumentTab* document) const;
  void setEditingLocked(DocumentTab* document, bool locked);
  // Re-assert the effective 锁定编辑 state on one tab's views and session.
  void applyEditingLockedTo(DocumentTab* document);
  void updateStatus();
  void updateCursorStatus(int line, int column);
  void updateRenderCursorStatus(const HitTestResult& hit);
  // Assemble and exec the rendered-mode right-click menu for `hit`. Reuses the
  // registered command actions (labels/shortcuts/handlers/enabled-state for
  // free), keyed off the click's zone/link/image/table context. The caret has
  // already been moved to the click by EditorView, so caret-based commands land
  // on the right target. Mirrors the tableMoreActionsRequested pattern.
  void buildEditorContextMenu(const HitTestResult& hit, QPoint globalPos);
  void buildBlockContextMenu(DocumentTab* document, BlockTarget target, QPoint globalPos);
  void exportMermaidDiagram(NodeId blockId);
  // PNG twin of exportMermaidDiagram: same fence lookup, file dialog, and
  // status-bar confirmation; rasterizes at 2x for crispness (the same DPR the
  // HTML export embeds).
  void exportMermaidDiagramPng(NodeId blockId);
  // editor/showBlockSource: render-mode status-bar preview of the raw markdown of the block under
  // the caret. No-op (clears the label) when the setting is off, in source mode, or without a hit.
  void updateBlockSourceLabel(const HitTestResult& hit);
  void updateSidebarMode();
  void updateViewMode();
  // Sidebar width transition + mode-switch crossfade. Skipped when reducedMotion() is set or the
  // window isn't shown yet (animating before showEvent leaves chrome mid-transition at startup).
  bool reducedMotion() const;
  void animateSidebarWidth(int from, int to);
  void showViewSwitchOverlay(const QPixmap& snapshot);
  void showThemeSwitchOverlay(const QPixmap& snapshot);
  int zoomPercent() const;
  void setZoomPercent(int percent);
  int fontSizePx() const;
  void setFontSizePx(int px);
  int contentWidthPx() const;
  void setContentWidthPx(int px);
  void setStatusBarVisible(bool visible);
  void loadAppearanceSettings();
  void saveAppearanceTheme(const QString& name) const;
  void saveAppearanceStatusBarVisible(bool visible) const;
  void saveAppearanceZoomPercent(int percent) const;
  void saveAppearanceFontSizePx(int px) const;
  void saveAppearanceContentWidthPx(int px) const;
  void setFocusMode(bool enabled);
  void setTypewriterMode(bool enabled);
  void saveAppearanceFocusMode(bool enabled) const;
  void saveAppearanceTypewriterMode(bool enabled) const;
  void setSidebarPanel(SidebarWidget::Panel panel,
                       SidebarWidget::PanelChange change = SidebarWidget::PanelChange::Temporary);
  void refreshSidebarDocumentInfo();
  void refreshSidebarOutline();
  void openFolder();
  void openNewWindow();
  void activateOutlineNode(NodeId nodeId, SourceRange sourceRange);
  void syncSourceEditorIfNeeded();
  void scheduleWordCountUpdate();
  void updateWordCountNow();
  void undoEdit();
  void redoEdit();
  void applyTheme(QString name);
  // Toggle the OS-drawn title bar (Windows caption + system buttons) to match
  // the active theme's brightness and caption colors. Style sheets can't reach it;
  // on Windows this calls DwmSetWindowAttribute, elsewhere it's a no-op.
  void applyNativeTitleBarTheme(const ThemeColors& colors);
  // Theme menu is enumerated from ThemeManager::themes() (built-ins +
  // imported custom themes), so it is rebuilt rather than a fixed command list.
  void rebuildThemesMenu();
  // Apply a theme by id (menu + Preferences dropdown path): persists the choice
  // and refreshes the menu checks. The visual apply happens via themeChanged.
  void setThemeByName(const QString& name);
  // File → pick a *.json, copy into the user themes dir, reload the registry.
  void importTheme();
  // Reveal the user themes directory in the OS file manager.
  void openThemesFolder();
  void rebuildRecentFilesMenu();
  void addRecentFile(QString path);
  void addRecentFolder(QString path);
  QStringList recentFiles() const;
  void setRecentFiles(const QStringList& paths) const;
  QStringList recentFolders() const;
  void setRecentFolders(const QStringList& paths) const;
  // Directory offered by Save As for an untitled document: the sidebar's open
  // folder if one is set, else empty (falls back to the working directory).
  QString defaultSaveDirectory() const;
  // Suggested name for the sidebar New File prompt, honoring files/defaultExtension.
  QString defaultUntitledSuggestion() const;
  void showDocumentProperties();
  void showPreferences();
  void printDocument();
  // Search the opened directory recursively, or open/recent files without one.
  void quickOpen();
  struct NavigationEntry {
    QPointer<DocumentTab> document;
    QString path;
    QVariantMap view;
  };
  struct PendingNavigation {
    QPointer<DocumentTab> destination;
    NavigationEntry origin;
    QString fragment;
    bool hasFragment = false;
    std::optional<NavigationEntry> restore;
    int direction = 0; // 0: new link, -1: back, 1: forward
  };
  NavigationEntry navigationEntry() const;
  void navigateToLink(const QString& href);
  void navigateHistory(bool forward);
  void applyLinkNavigation(DocumentTab* document);
  void remapNavigationPaths(const QString& oldPath, const QString& newPath);
  bool renameOrMoveWithLinks(const QString& oldPath, const QString& newPath);
  QStringList quickOpenCandidates() const;
  // File → Import: convert a foreign format to markdown via Pandoc and load it
  // into a new untitled document.
  void importFile(QString sourcePath = {});
  bool openFileImpl(QString path, bool importCopy);
  // File → Export: write the document to a file in the given format (native PDF
  // / HTML, or Pandoc-driven for the rest).
  void exportAs(ExportFormat format);
  void exportPreset(const QString& id);
  void repeatExport(bool overwrite);
  void runExport(ExportRecord record, bool chooseTarget);
  void rebuildExportPresetsMenu();
  // Paints the laid-out document onto a printer (shared by Print and PDF
  // export). Extracted from printDocument so PDF export can reuse it.
  // Returns false when painting could not start (null printer or inactive
  // QPainter) — callers must not report a successful export then.
  bool paintDocumentToPrinter(QPrinter* printer);
  void revealCurrentFile();
  bool maybeSaveChanges();
  void reopenWithEncoding(const QString& encodingName);
  void buildReopenEncodingMenu();
  void moveToFile();
  void saveAllOpenFiles();
  void showInSidebar();
  void deleteFile();
  // ---- Sidebar file-tree context menu operations ----
  // Build and exec the right-click menu for the file tree; the variant (file /
  // directory / empty space) is decided from the click target.
  void buildSidebarContextMenu(QString path, bool isDir, bool onItem, QPoint globalPos);
  void newFileInDirectory(QString dir);
  void newFolderInDirectory(QString dir);
  void renamePath(QString path);
  void movePath(QString path);
  void duplicateFile(QString path);
  void deletePath(QString path);
  void showPathProperties(QString path);
  // Inline file-tree edit handlers (validate / commit / cancel), connected to SidebarWidget
  // signals. The FS op + preserved post-steps (open doc sync, open-on-create) live here.
  void onInlineValidate(muffin::InlineEditContext ctx, const QString& name, muffin::InlineValidation* out);
  void onInlineCommit(muffin::InlineEditContext ctx, const QString& name);
  void onInlineCancel(muffin::InlineEditContext ctx);
  void copyPathToClipboard(QString path) const;
  // Reveal in the OS file manager, selecting the item where the platform allows.
  // revealCurrentFile() delegates here so the menu command shares the behavior.
  void revealPathInManager(QString path);
  void openFileInNewWindow(QString path);
  void openFolderInNewWindow(QString path);
  void insertTableWithDialog();
  void insertImageWithDialog();
  void insertLocalImageWithDialog();

  struct CommandContextSnapshot {
    bool hasCursor = false;
    bool hasSelection = false;
    bool onEditableParagraph = false;
    int headingLevel = -1;
    bool inlineFormatEnabled = false;
    bool singleInlineSelection = false;
    bool inTableCell = false;
    bool onImage = false;
    bool onLocalImage = false;
    CursorFormatState inlineFormats;
  };
  CommandContextSnapshot captureCommandContext() const;

  void showFindBar();
  void showWorkspaceSearch(bool replace = false, const QString& directory = {});
  OpenSearchBuffers openSearchBuffers() const;
  void navigateSearchResult(const QString& path, const QByteArray& fingerprint, qsizetype offset, qsizetype length);
  void applySearchNavigation(DocumentTab* document);
  void previewWorkspaceReplace();
  void undoWorkspaceReplace();
  WorkspaceReplaceReport runWorkspaceWrite(
      const std::function<WorkspaceReplaceReport(const OpenSearchBuffers&, const SearchCancellation&)>& operation);
  void showReplaceBar();
  void hideFindBar();
  void performFind(const QString& text, bool forward, bool regularExpression, bool caseSensitive);
  void performFindNext();
  void performFindPrevious();
  void performReplace(const QString& findText, const QString& replaceText, bool regularExpression, bool caseSensitive);
  void performReplaceAll(const QString& findText, const QString& replaceText, bool regularExpression,
                         bool caseSensitive);
  void performAutoSave(DocumentTab* tab);
  void snapshotDraft(DocumentTab* tab);
  void clearDraftSnapshot(const QString& path, const QString& key);
  // Crash-recovery heartbeat interval, scaled by document length: floor 3s, then +1s per ~2k
  // characters. The length is QString::size() — UTF-16 CODE UNITS, not on-disk bytes — so a
  // CJK-heavy doc (1 code unit per char but 3 UTF-8 bytes) scales by its character count, not byte
  // size (a "50MB on disk" CJK doc is ~25M code units → ~12s, not ~25s). Bounds typing-at-risk on a
  // crash while keeping the O(doc) encode + sync write off the typing path on large documents.
  int draftSnapshotIntervalMs(const DocumentTab* tab) const;
  bool restoreDraft(const DraftRecovery::PendingDraft& draft);
  void applyRecoveredDraft(DocumentTab* document, const DraftRecovery::PendingDraft& draft, QString content);

  DraftRecovery drafts_;
  DraftSnapshotWriter draftWriter_;
  QTabWidget* tabs_ = nullptr;
  DocumentTab* tab_ = nullptr;
  bool externalFileChangePromptActive_ = false;
  bool suppressSaveOnTabSwitch_ = false;
  bool normalizingPinnedTabs_ = false;
  struct ClosedFile {
    QString path;
    QVariantMap view;
    bool editingLocked = false;
  };
  QList<ClosedFile> closedFiles_;
  CommandRegistry commands_;
  ThemeManager themeManager_;
  BundledEmojiProvider emojiProvider_;
  QSplitter* centralSplitter_ = nullptr;
  SidebarWidget* sidebar_ = nullptr;
  QToolButton* sidebarButton_ = nullptr;
  QToolButton* sourceModeButton_ = nullptr;
  QToolButton* splitViewButton_ = nullptr;
  StatusBarWidget* statusBar_ = nullptr;
  IntegratedMenuBar* integratedMenuBar_ = nullptr;
  bool integratedFrameEnabled_ = false;
  bool integratedFrameInitialized_ = false;
  // Sidebar width transition; per-document view transitions live with their tab.
  QVariantAnimation* sidebarAnimation_ = nullptr;
  int sidebarTargetWidth_ = 260;
  QLabel* themeSwitchOverlay_ = nullptr;
  QPropertyAnimation* themeOverlayAnimation_ = nullptr;
  QString lastAppliedThemeName_;
  QTimer* wordCountTimer_ = nullptr;
  QTimer* outlineTimer_ = nullptr;
  QTimer* sessionSaveTimer_ = nullptr;
  bool sessionUpdatesPaused_ = true;
  bool workspaceWriteInProgress_ = false;
  QVector<NavigationEntry> backHistory_, forwardHistory_;
  std::optional<PendingNavigation> pendingNavigation_;
  bool restoringViewState_ = false;
  QMenu* recentFilesMenu_ = nullptr;
  QMenu* reopenEncodingMenu_ = nullptr;
  QMenu* exportPresetsMenu_ = nullptr;
  bool exporting_ = false;
  QMenu* themesMenu_ = nullptr;
  // Exclusive radio groups (image resize, image insert action), keyed by the
  // declaration's actionGroup id. Rebuilt on every menu rebuild.
  QHash<QString, QActionGroup*> actionGroups_;
  QString sidebarFolderRoot_;
  int zoomPercent_ = 100;
  int fontSizePx_ = 16;
  int contentWidthPx_ = 0;
  bool showBlockSourceEnabled_ = false;
  bool editorStateRefreshScheduled_ = false;
  mutable bool commandContextSnapshotActive_ = false;
  mutable CommandContextSnapshot commandContextSnapshot_;
  bool focusMode_ = false;
  bool typewriterMode_ = false;
  // 锁定编辑: 功能开关与作用范围（Preferences → Editor），以及「全局窗口」模式下的状态。
  // 「独立标签页」模式下每个 DocumentTab 自己持有状态，这里只缓存偏好项。
  bool lockEditingEnabled_ = true;
  bool lockEditingPerTab_ = true;
  bool editingLocked_ = false;
};

} // namespace muffin
