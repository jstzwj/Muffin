#include "app/SidebarWidget.h"
#include "app/ChromeIconButton.h"
#include "editor/ShortcutSettings.h"
#include "app/OutlineModel.h"
#include "app/FileTreeModel.h"
#include "app/SearchPanelWidget.h"
#include "app/WorkspaceFiles.h"

#include "theme/ChromeStyleSheet.h"
#include "theme/ThemeDefinition.h"

#include <QAbstractItemView>
#include <QActionGroup>
#include <QCoreApplication>
#include <QDir>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSettings>
#include <QEvent>
#include <QFileInfo>
#include <QFocusEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPropertyAnimation>
#include <QResizeEvent>
#include <QSvgRenderer>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPersistentModelIndex>
#include <QPointer>
#include <QPushButton>
#include <QSize>
#include <QStackedWidget>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QToolButton>
#include <QToolTip>
#include <QTreeView>
#include <QVBoxLayout>

#include <functional>
#include <utility>

namespace {

constexpr auto kSidebarPanel = "view/sidebarPanel";

void addSidebarGlyph(QIcon& icon, const QByteArray& content, QIcon::Mode mode, QIcon::State state = QIcon::Off) {
  const QByteArray svg =
      "<svg xmlns='http://www.w3.org/2000/svg' width='16' height='16' viewBox='0 0 16 16'>" + content + "</svg>";
  QSvgRenderer renderer(svg);
  for (int scale : {1, 2, 3}) {
    QPixmap pixmap(16 * scale, 16 * scale);
    pixmap.setDevicePixelRatio(scale);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    // The painter already applies the pixmap's DPR. Default SVG bounds use
    // physical pixels, which scales the icon twice and clips it on Retina.
    renderer.render(&painter, QRectF(0, 0, 16, 16));
    painter.end();
    icon.addPixmap(pixmap, mode, state);
  }
}

QIcon folderToolbarIcon(const QByteArray& path, const QColor& color) {
  QIcon icon;
  addSidebarGlyph(icon,
                  "<g fill='none' stroke='" + color.name().toUtf8() +
                      "' stroke-width='1.15' stroke-linecap='round' stroke-linejoin='round'>" + path + "</g>",
                  QIcon::Normal);
  return icon;
}

QToolButton* createFlatButton(const QString& text, QWidget* parent) {
  auto* button = new QToolButton(parent);
  button->setText(text);
  button->setAutoRaise(true);
  button->setCursor(Qt::PointingHandCursor);
  return button;
}

// QTreeView subclass that renders crisp HiDPI antialiased theme-tinted chevrons
// in the branch column instead of platform-dependent native triangles/dotted lines.
class StyledTreeView final : public QTreeView {
public:
  explicit StyledTreeView(QWidget* parent = nullptr) : QTreeView(parent) {}

  void setChevronColor(const QColor& color) {
    if (chevronColor_ != color) {
      chevronColor_ = color;
      viewport()->update();
    }
  }

  void setShowChevrons(bool show) {
    if (showChevrons_ != show) {
      showChevrons_ = show;
      viewport()->update();
    }
  }

protected:
  void drawBranches(QPainter* painter, const QRect& rect, const QModelIndex& index) const override {
    if (!showChevrons_ || !rootIsDecorated() || !itemsExpandable() || !model() || !model()->hasChildren(index)) {
      return;
    }
    const int ind = qMax(12, indentation());
    if (rect.width() < 8) {
      return;
    }
    const QRect cell(rect.right() - ind + 1, rect.top(), ind, rect.height());
    const qreal cx = cell.center().x() + 0.5;
    const qreal cy = cell.center().y() + 0.5;
    const qreal r = 3.1;

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    QPen pen(chevronColor_.isValid() ? chevronColor_ : palette().color(QPalette::PlaceholderText), 1.35, Qt::SolidLine,
             Qt::RoundCap, Qt::RoundJoin);
    painter->setPen(pen);
    painter->setBrush(Qt::NoBrush);
    QPainterPath path;
    if (isExpanded(index)) {
      path.moveTo(cx - r, cy - r * 0.42);
      path.lineTo(cx, cy + r * 0.58);
      path.lineTo(cx + r, cy - r * 0.42);
    } else {
      path.moveTo(cx - r * 0.42, cy - r);
      path.lineTo(cx + r * 0.58, cy);
      path.lineTo(cx - r * 0.42, cy + r);
    }
    painter->drawPath(path);
    painter->restore();
  }

private:
  QColor chevronColor_;
  bool showChevrons_ = true;
};

// Layered empty-state illustration shown above the "Open Folder" action when no folder is open.
class EmptyFolderGlyph final : public QWidget {
public:
  explicit EmptyFolderGlyph(QWidget* parent = nullptr) : QWidget(parent) { setFixedSize(88, 62); }

  void setColors(const QColor& ink, const QColor& accent) {
    if (ink_ != ink || accent_ != accent) {
      ink_ = ink;
      accent_ = accent;
      update();
    }
  }

protected:
  void paintEvent(QPaintEvent*) override {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const QColor acc = accent_.isValid() ? accent_ : ink_;
    QColor cardStroke = ink_;
    cardStroke.setAlphaF(0.28);
    QColor cardFill = ink_;
    cardFill.setAlphaF(0.05);

    // Subtle back note sheet peeking out of the folder.
    p.save();
    p.translate(44.0, 26.0);
    p.rotate(-6.0);
    p.setPen(QPen(cardStroke, 1.2));
    p.setBrush(cardFill);
    p.drawRoundedRect(QRectF(-22.0, -21.0, 32.0, 34.0), 4.0, 4.0);
    p.setPen(QPen(cardStroke, 1.1, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(QPointF(-15.0, -11.0), QPointF(2.0, -11.0));
    p.drawLine(QPointF(-15.0, -5.0), QPointF(-2.0, -5.0));
    p.restore();

    // Subtle accent spark dot.
    QColor spark = acc;
    spark.setAlphaF(0.45);
    p.setPen(Qt::NoPen);
    p.setBrush(spark);
    p.drawEllipse(QPointF(68.0, 12.0), 3.0, 3.0);
    spark.setAlphaF(0.22);
    p.drawEllipse(QPointF(16.0, 16.0), 2.2, 2.2);

    // Main folder silhouette.
    QColor stroke = ink_;
    stroke.setAlphaF(0.48);
    QColor fill = acc;
    fill.setAlphaF(0.10);
    p.setPen(QPen(stroke, 1.45, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(fill);
    QPainterPath folder;
    folder.moveTo(20.0, 21.0);
    folder.quadTo(20.0, 16.5, 24.5, 16.5);
    folder.lineTo(36.0, 16.5);
    folder.lineTo(40.5, 21.5);
    folder.lineTo(63.5, 21.5);
    folder.quadTo(68.0, 21.5, 68.0, 26.0);
    folder.lineTo(68.0, 48.0);
    folder.quadTo(68.0, 52.5, 63.5, 52.5);
    folder.lineTo(24.5, 52.5);
    folder.quadTo(20.0, 52.5, 20.0, 48.0);
    folder.closeSubpath();
    p.drawPath(folder);

    // Inner crease line for subtle elevation.
    QColor crease = stroke;
    crease.setAlphaF(0.28);
    p.setPen(QPen(crease, 1.1, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(QPointF(21.5, 29.0), QPointF(66.5, 29.0));
  }

private:
  QColor ink_{128, 128, 128};
  QColor accent_;
};

// Minimalist document-heading wireframe illustration for the empty Outline panel.
class EmptyOutlineGlyph final : public QWidget {
public:
  explicit EmptyOutlineGlyph(QWidget* parent = nullptr) : QWidget(parent) { setFixedSize(88, 60); }

  void setColors(const QColor& ink, const QColor& accent) {
    if (ink_ != ink || accent_ != accent) {
      ink_ = ink;
      accent_ = accent;
      update();
    }
  }

protected:
  void paintEvent(QPaintEvent*) override {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const QColor acc = accent_.isValid() ? accent_ : ink_;
    QColor stroke = ink_;
    stroke.setAlphaF(0.32);
    QColor fill = ink_;
    fill.setAlphaF(0.05);

    const QRectF card(22.0, 6.0, 44.0, 48.0);
    p.setPen(QPen(stroke, 1.3));
    p.setBrush(fill);
    p.drawRoundedRect(card, 6.0, 6.0);

    // Hierarchy bars representing H1, H2, H3 outline rows.
    QColor h1 = acc;
    h1.setAlphaF(0.60);
    p.setPen(Qt::NoPen);
    p.setBrush(h1);
    p.drawRoundedRect(QRectF(30.0, 17.0, 26.0, 3.6), 1.8, 1.8);

    QColor sub = ink_;
    sub.setAlphaF(0.34);
    p.setBrush(sub);
    p.drawRoundedRect(QRectF(35.0, 26.0, 21.0, 3.0), 1.5, 1.5);
    p.drawRoundedRect(QRectF(35.0, 34.0, 16.0, 3.0), 1.5, 1.5);
    sub.setAlphaF(0.24);
    p.setBrush(sub);
    p.drawRoundedRect(QRectF(40.0, 42.0, 14.0, 2.8), 1.4, 1.4);
  }

private:
  QColor ink_{128, 128, 128};
  QColor accent_;
};

// Inline filename editor: a QLineEdit shown as a child of the file-tree viewport, positioned
// over the row being renamed / created. It bypasses QAbstractItemView's edit machinery entirely
// (no dependence on ItemIsEditable / editTriggers / the commitData→closeEditor chain), so opening
// it from a context-menu action can't be silently no-op'd by the model's flags and can't be
// auto-closed by the menu's teardown focus events. focusOutEvent is the gate the QAbstractItemView
// chain lacks: it discriminates the focus reason — only a genuine mouse/tab navigation commits;
// popup (menu/tooltip) and window-activation focus losses re-grab focus so the editor stays open.
// Owns no FS logic; SidebarWidget wires validateFn / commitFn / cancelFn, forwarding to MainWindow
// (the file-ops owner). No Q_OBJECT: only virtual overrides + std::function members.
class FileNameEdit final : public QLineEdit {
public:
  explicit FileNameEdit(QWidget* parent) : QLineEdit(parent) {}

  std::function<muffin::InlineValidation(muffin::InlineEditContext, QString)> validateFn;
  std::function<void(muffin::InlineEditContext, QString)> commitFn;
  std::function<void(muffin::InlineEditContext)> cancelFn;

  void setContext(muffin::InlineEditContext ctx) { ctx_ = std::move(ctx); }

  // Windows-Explorer style: select the basename, leave the extension (if any) unselected so a
  // retype keeps it. Directories and leading-dot / extension-less names select all.
  void selectBasename() {
    const QString name = text();
    const int dot = name.lastIndexOf(QLatin1Char('.'));
    if (dot > 0) {
      setSelection(0, dot);
    } else {
      selectAll();
    }
  }

protected:
  void keyPressEvent(QKeyEvent* event) override {
    const int key = event->key();
    if (key == Qt::Key_Enter || key == Qt::Key_Return) {
      // tryCommit commits+closes on Valid/NoChange (or cancels+closes on Empty-of-a-pending-create);
      // on Duplicate / Empty-rename it shows the inline error and we keep the editor open.
      if (tryCommit()) {
        closeSelf();
      }
      return; // swallow Enter either way — never let it bubble to a parent handler
    }
    if (key == Qt::Key_Escape) {
      if (cancelFn) {
        cancelFn(ctx_);
      }
      closeSelf();
      return;
    }
    QLineEdit::keyPressEvent(event);
  }

  void focusOutEvent(QFocusEvent* event) override {
    QLineEdit::focusOutEvent(event);
    const Qt::FocusReason reason = event->reason();
    // Popup (context-menu teardown, tooltip) and window-activation focus changes are NOT user
    // commits — re-grab focus so the editor survives the menu closing. (This is the case the
    // QAbstractItemView edit chain cannot handle: its FocusOut unconditionally commits+ closes.)
    const bool transient = reason == Qt::PopupFocusReason || reason == Qt::ActiveWindowFocusReason;
    if (transient || !tryCommit()) {
      QTimer::singleShot(0, this, [this] {
        if (isVisible()) {
          setFocus(Qt::OtherFocusReason);
          selectBasename();
        }
      });
      return;
    }
    closeSelf();
  }

private:
  // Validate + decide. Returns true if the editor should close (a valid commit, a no-change, or
  // an empty name on a pending create which cancels). Returns false (after showing the inline
  // error) for Duplicate or Empty-on-rename, keeping the editor open.
  bool tryCommit() {
    const QString name = text().trimmed();
    const muffin::InlineValidation v = validateFn ? validateFn(ctx_, name) : muffin::InlineValidation{};
    if (v.kind == muffin::InlineValidation::Valid || v.kind == muffin::InlineValidation::NoChange) {
      if (commitFn) {
        commitFn(ctx_, name);
      }
      return true;
    }
    if (v.kind == muffin::InlineValidation::Empty && ctx_.pendingCreate) {
      if (cancelFn) {
        cancelFn(ctx_);
      }
      return true;
    }
    showInlineError(v);
    return false;
  }

  void showInlineError(const muffin::InlineValidation& v) const {
    if (v.errorText.isEmpty()) {
      return;
    }
    const QPoint pos = mapToGlobal(QPoint(width() / 2, height()));
    QToolTip::showText(pos, v.errorText, const_cast<FileNameEdit*>(this));
  }

  void closeSelf() {
    QToolTip::hideText();
    deleteLater(); // owner's QPointer<QWidget> auto-nulls on destruction
  }

  muffin::InlineEditContext ctx_;
};

} // namespace

// Keep Qt's row layout, selection and disclosure controls. Only the artwork
// changes with the theme, and all rows share the same two icons.
class muffin::SidebarWidget::FileTreeDelegate final : public QStyledItemDelegate {
public:
  FileTreeDelegate(QTreeView* tree, const FileTreeModel* model) : QStyledItemDelegate(tree), model_(model) {}

  void setColors(const ThemeColors& colors) {
    folder_ = {};
    file_ = {};
    for (const auto mode : {QIcon::Normal, QIcon::Selected}) {
      const auto ink = (mode == QIcon::Selected ? colors.chromeSelectionText : colors.chromeMuted).name().toUtf8();
      addSidebarGlyph(folder_,
                      "<path fill='" + ink +
                          "' d='M1 4.25Q1 3 2.25 3H6L8 5H13.75Q15 5 15 6.25V12.75Q15 14 13.75 14H2.25"
                          "Q1 14 1 12.75Z'/>",
                      mode);
      addSidebarGlyph(folder_,
                      "<path fill='" + ink +
                          "' d='M1 12V4.25Q1 3 2.25 3H6L8 5H13Q14 5 14 6H3Z"
                          "M1 13L3.75 7H15.5L13 13Q12.6 14 11.5 14H2Q1 14 1 13Z'/>",
                      mode, QIcon::On);
      addSidebarGlyph(file_,
                      "<path fill='none' stroke='" + ink +
                          "' stroke-linejoin='round' d='M2.5 1.5H9.5L13.5 5.5V14.5H2.5Z"
                          "M9.5 1.5V5.5H13.5M5 7.5H11M5 9.5H11M5 11.5H9'/>",
                      mode);
    }
  }

protected:
  void initStyleOption(QStyleOptionViewItem* option, const QModelIndex& index) const override {
    QStyledItemDelegate::initStyleOption(option, index);
    if (index.column() == 0) {
      option->features |= QStyleOptionViewItem::HasDecoration;
      option->icon = model_->isDir(index) ? folder_ : file_;
    }
  }

private:
  const FileTreeModel* model_;
  QIcon folder_, file_;
};

muffin::SidebarWidget::SidebarWidget(QWidget* parent) : QWidget(parent) {
  setObjectName(QStringLiteral("MuffinSidebar"));
  setAttribute(Qt::WA_StyledBackground, true);
  setMinimumWidth(kMinimumWidth);
  setMaximumWidth(kMaximumWidth);

  contentHost_ = new QWidget(this);
  contentHost_->setObjectName(QStringLiteral("SidebarContentHost"));
  contentHost_->setAutoFillBackground(false);

  auto* rootLayout = new QVBoxLayout(contentHost_);
  rootLayout->setContentsMargins(0, 0, 0, 0);
  rootLayout->setSpacing(0);

  auto* tabLayout = new QHBoxLayout();
  tabLayout->setContentsMargins(16, 10, 16, 0);
  tabLayout->setSpacing(0);
  filesTabButton_ = createFlatButton(QString(), contentHost_);
  filesTabButton_->setObjectName(QStringLiteral("FilesTabButton"));
  outlineTabButton_ = createFlatButton(QString(), contentHost_);
  outlineTabButton_->setObjectName(QStringLiteral("OutlineTabButton"));
  filesTabButton_->setCheckable(true);
  outlineTabButton_->setCheckable(true);
  tabLayout->addStretch(1);
  tabLayout->addWidget(filesTabButton_);
  tabLayout->addStretch(2);
  tabLayout->addWidget(outlineTabButton_);
  tabLayout->addStretch(1);
  rootLayout->addLayout(tabLayout);

  // Smooth sliding underline tracking the active Files / Outline tab.
  tabIndicator_ = new QWidget(contentHost_);
  tabIndicator_->setObjectName(QStringLiteral("SidebarTabIndicator"));
  tabIndicator_->setAttribute(Qt::WA_TransparentForMouseEvents, true);
  tabIndicator_->setFixedHeight(2);
  tabIndicator_->hide();

  stack_ = new QStackedWidget(contentHost_);
  rootLayout->addWidget(stack_, 1);

  setupFilesPanel();
  // Keep the search toggle available while the file tree is replaced by results.
  rootLayout->insertWidget(1, folderToolbar_);
  setupOutlinePanel();
  searchPanel_ = new SearchPanelWidget(contentHost_);
  stack_->addWidget(searchPanel_);
  retranslateUi();
  applyTheme(ThemeDefinition::builtIn(QStringLiteral("github")).value());
  if (QSettings().value(kSidebarPanel).toString() == QLatin1String("outline"))
    preferredPanel_ = Panel::Outline;
  setPanel(preferredPanel_);
  updateContentHostGeometry();
  connect(&ShortcutSettings::instance(), &ShortcutSettings::changed, this, &SidebarWidget::updateTabButtons);

  connect(filesTabButton_, &QToolButton::clicked, this, [this] {
    setPanel(Panel::Files, PanelChange::UserSelection);
    activeTreeWidget()->setFocus();
  });
  connect(outlineTabButton_, &QToolButton::clicked, this,
          [this] { setPanel(Panel::Outline, PanelChange::UserSelection); });
  connect(searchFilesButton_, &QToolButton::clicked, this, [this] {
    setPanel(panel_ == Panel::Search ? panelBeforeSearch_ : Panel::Search);
    activeTreeWidget()->setFocus();
  });
}

muffin::SidebarWidget::~SidebarWidget() {
  // Editors scheduled for deletion can outlive the latest active editor.
  // Disconnect them before QWidget destroys children and our fields are gone.
  for (auto* editor : fileTree_->viewport()->findChildren<QLineEdit*>())
    disconnect(editor, nullptr, this, nullptr);
}

void muffin::SidebarWidget::setupFilesPanel() {
  filesPanel_ = new QWidget(contentHost_);
  auto* layout = new QVBoxLayout(filesPanel_);
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(0);

  auto* toolbar = folderToolbar_ = new QWidget(contentHost_);
  toolbar->setObjectName(QStringLiteral("FolderToolbar"));
  auto* tools = new QHBoxLayout(toolbar);
  tools->setContentsMargins(10, 12, 8, 4);
  tools->setSpacing(2);
  const auto button = [&](const char* name) {
    auto* result = new ChromeIconButton(toolbar);
    result->setObjectName(QString::fromLatin1(name));
    result->setAutoRaise(true);
    result->setFixedSize(24, 24);
    result->setIconSize(QSize(16, 16));
    tools->addWidget(result);
    return result;
  };
  folderPinButton_ = button("FolderPinButton");
  folderPinButton_->setCheckable(true);
  connect(folderPinButton_, &QToolButton::clicked, this, &SidebarWidget::setFolderPinned);
  tools->addStretch();
  newFileButton_ = button("NewFileButton");
  newFolderButton_ = button("NewFolderButton");
  refreshFoldersButton_ = button("RefreshFoldersButton");
  sortFilesButton_ = button("SortFilesButton");
  collapseFoldersButton_ = button("CollapseFoldersButton");
  searchFilesButton_ = button("SearchFilesButton");
  searchFilesButton_->setCheckable(true);
  sortFilesMenu_ = new QMenu(sortFilesButton_);
  sortFilesMenu_->setObjectName(QStringLiteral("FileSortMenu"));
  sortFilesButton_->setMenu(sortFilesMenu_);
  sortFilesButton_->setPopupMode(QToolButton::InstantPopup);
  auto* fields = new QActionGroup(sortFilesMenu_);
  const auto savedField = qBound(0, QSettings().value("files/sortBy", 0).toInt(), 4);
  int field = 0;
  for (const auto* name : {"SortByName", "SortByModified", "SortByCreated", "SortByType", "SortBySize"}) {
    auto* action = sortFilesMenu_->addAction(QString());
    action->setObjectName(QString::fromLatin1(name));
    action->setCheckable(true);
    action->setData(field);
    fields->addAction(action);
    action->setChecked(field++ == savedField);
    connect(action, &QAction::triggered, this, [this, action] {
      QSettings().setValue("files/sortBy", action->data());
      updateFileSort();
    });
  }
  sortFilesMenu_->addSeparator();
  auto* direction = new QActionGroup(sortFilesMenu_);
  const bool descending = QSettings().value("files/sortDescending", false).toBool();
  for (const auto* name : {"SortAscending", "SortDescending"}) {
    auto* action = sortFilesMenu_->addAction(QString());
    action->setObjectName(QString::fromLatin1(name));
    action->setCheckable(true);
    direction->addAction(action);
    const bool isDescending = QByteArray(name) == "SortDescending";
    action->setChecked(descending == isDescending);
    connect(action, &QAction::triggered, this, [this, isDescending] {
      QSettings().setValue("files/sortDescending", isDescending);
      updateFileSort();
    });
  }
  connect(newFileButton_, &QToolButton::clicked, this, [this] { emit newFileRequested(selectedDirectory()); });
  connect(newFolderButton_, &QToolButton::clicked, this, [this] { emit newFolderRequested(selectedDirectory()); });
  connect(collapseFoldersButton_, &QToolButton::clicked, this, &SidebarWidget::collapseAllFolders);
  connect(refreshFoldersButton_, &QToolButton::clicked, this, &SidebarWidget::refreshFolders);
  filesEmptyState_ = new QWidget(filesPanel_);
  filesEmptyState_->setObjectName(QStringLiteral("FilesEmptyState"));
  auto* emptyLayout = new QVBoxLayout(filesEmptyState_);
  emptyLayout->setContentsMargins(16, 36, 16, 24);
  emptyLayout->setSpacing(12);
  auto* folderGlyph = new EmptyFolderGlyph(filesEmptyState_);
  emptyFolderIcon_ = folderGlyph;
  emptyLayout->addWidget(folderGlyph, 0, Qt::AlignHCenter);
  openFolderButton_ = new QPushButton(filesEmptyState_);
  openFolderButton_->setObjectName(QStringLiteral("OpenFolderButton"));
  openFolderButton_->setCursor(Qt::PointingHandCursor);
  connect(openFolderButton_, &QPushButton::clicked, this, &SidebarWidget::openFolderRequested);
  emptyLayout->addWidget(openFolderButton_, 0, Qt::AlignHCenter);
  emptyLayout->addStretch(1);
  layout->addWidget(filesEmptyState_, 1);

  fileModel_ = new FileTreeModel(this);
  updateFileSort();

  fileTree_ = new StyledTreeView(filesPanel_);
  fileTree_->setAccessibleName(tr("Files"));
  fileTree_->setObjectName(QStringLiteral("FileTree"));
  fileTree_->setModel(fileModel_);
  fileTree_->setIconSize(QSize(16, 16));
  fileTreeDelegate_ = new FileTreeDelegate(fileTree_, fileModel_);
  fileTree_->setItemDelegate(fileTreeDelegate_);
  fileTree_->setHeaderHidden(true);
  fileTree_->setAnimated(false);
  // Folder rows toggle on a single click. Disable Qt's additional double-click
  // expansion so a double-click cannot immediately reverse the first click.
  fileTree_->setExpandsOnDoubleClick(false);
  fileTree_->setRootIsDecorated(true);
  fileTree_->setIndentation(14);
  fileTree_->setMouseTracking(true);
  fileTree_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  fileTree_->setSelectionMode(QAbstractItemView::SingleSelection);
  fileTree_->setContextMenuPolicy(Qt::CustomContextMenu);
  // Allow dragging file/folder rows out of the tree onto the editor (DragOnly: the tree is a
  // drag source, never a drop target). FileTreeModel tags the drag with kMuffinFileTreeDragMime
  // so the editor inserts a markdown link instead of treating it as an external file:// drop.
  fileTree_->setDragEnabled(true);
  fileTree_->setDragDropMode(QAbstractItemView::DragOnly);
  fileTree_->setDefaultDropAction(Qt::CopyAction);
  // Inline rename / new-file / new-folder editing is done with a FileNameEdit overlay (a child
  // QLineEdit of this viewport), NOT via QAbstractItemView::edit — see showInlineEditor. The
  // tree itself stays non-editable; the overlay is opened manually on the target row.
  // Safety net: if the model resets mid-edit (e.g. the user opens another folder while an inline
  // editor is open), the editing row vanishes and a pending-create temp would be stranded on
  // disk — close the editor and cancel any pending create so MainWindow deletes it.
  connect(fileModel_, &QAbstractItemModel::modelReset, this, [this]() {
    if (inlineEditor_) {
      inlineEditor_->deleteLater();
    }
    editingIndex_ = QPersistentModelIndex();
    if (pendingCreatePaths_.isEmpty()) {
      return;
    }
    for (const QString& path : std::as_const(pendingCreatePaths_)) {
      muffin::InlineEditContext ctx;
      ctx.oldPath = path;
      ctx.pendingCreate = true;
      emit inlineCancelRequested(ctx);
    }
    pendingCreatePaths_.clear();
  });
  for (int column = 1; column < fileModel_->columnCount(); ++column) {
    fileTree_->hideColumn(column);
  }
  layout->addWidget(fileTree_, 1);
  fileTree_->setUniformRowHeights(true);
  fileTree_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
  folderExpansionTimer_ = new QTimer(this);
  folderExpansionTimer_->setSingleShot(true);
  connect(folderExpansionTimer_, &QTimer::timeout, this, &SidebarWidget::processFolderExpansions);
  folderViewTimer_ = new QTimer(this);
  folderViewTimer_->setSingleShot(true);
  connect(folderViewTimer_, &QTimer::timeout, this, &SidebarWidget::restoreFolderView);
  connect(fileModel_, &FileTreeModel::directoryLoaded, this, [this](const QString& directory) {
    if (expandAllRequested_)
      queueFolderExpansion(directory);
    else if (!expandedFolderPaths_.isEmpty())
      queueFolderExpansion(folderRoot_);
    if (!pendingFolderView_.isEmpty() || !pendingRevealPath_.isEmpty())
      folderViewTimer_->start(0);
    if (!refreshSelectionPath_.isEmpty()) {
      const auto selected = fileModel_->index(refreshSelectionPath_);
      if (selected.isValid()) {
        fileTree_->setCurrentIndex(selected);
        refreshSelectionPath_.clear();
      }
    }
    // Restore the top visible row after the loaded branches have been laid out.
    QTimer::singleShot(0, this, [this] {
      if (refreshAnchorPath_.isEmpty())
        return;
      const auto anchor = fileModel_->index(refreshAnchorPath_);
      if (!anchor.isValid() || fileTree_->visualRect(anchor).isEmpty())
        return;
      fileTree_->scrollTo(anchor, QAbstractItemView::PositionAtTop);
      auto* bar = fileTree_->verticalScrollBar();
      bar->setValue(bar->value() + fileTree_->visualRect(anchor).top() - refreshAnchorOffset_);
      refreshAnchorPath_.clear();
    });
  });
  connect(fileTree_, &QTreeView::expanded, this, [this](const QModelIndex& index) {
    expandedFolderPaths_.insert(fileModel_->filePath(index));
    emit folderStateChanged();
  });
  connect(fileTree_, &QTreeView::collapsed, this, [this](const QModelIndex& index) {
    expandAllRequested_ = false;
    expandedFolderPaths_.remove(fileModel_->filePath(index));
    emit folderStateChanged();
  });
  updateFolderControls();

  connect(fileTree_, &QTreeView::clicked, this, [this](const QModelIndex& index) {
    pendingFolderView_.clear();
    pendingRevealPath_.clear();
    refreshSelectionPath_.clear();
    refreshAnchorPath_.clear();
    if (fileModel_->isDir(index)) {
      fileTree_->setExpanded(index, !fileTree_->isExpanded(index));
    }
  });
  connect(fileTree_, &QTreeView::doubleClicked, this, [this](const QModelIndex& index) {
    const QString path = fileModel_->filePath(index);
    if (QFileInfo(path).isFile()) {
      emit fileOpenRequested(path);
    }
  });
  // Right-click: move the selection to the clicked row (standard file-manager
  // behavior) then hand the context off to MainWindow, which builds the menu.
  // A click on empty space targets the folder root instead.
  connect(fileTree_, &QTreeView::customContextMenuRequested, this, [this](const QPoint& pos) {
    const QModelIndex index = fileTree_->indexAt(pos);
    QString path;
    bool isDir = true;
    bool onItem = false;
    if (index.isValid()) {
      path = fileModel_->filePath(index);
      isDir = QFileInfo(path).isDir();
      onItem = true;
      fileTree_->setCurrentIndex(index);
    } else {
      path = folderRoot_;
      onItem = false;
    }
    if (path.isEmpty()) {
      return; // no folder open and no item: nothing to act on
    }
    emit fileTreeContextMenuRequested(path, isDir, onItem, fileTree_->viewport()->mapToGlobal(pos));
  });

  stack_->addWidget(filesPanel_);
}

void muffin::SidebarWidget::setupOutlinePanel() {
  // files/outlineFoldable: when on, the outline is a real collapsible tree
  // (indentation + expand arrows); when off it is a flat list with text-only
  // indentation (the original behavior). Read once at construction; toggling the
  // preference later routes through setOutlineFoldable().
  outlineFoldable_ = QSettings().value(QStringLiteral("files/outlineFoldable"), false).toBool();

  outlinePanel_ = new QWidget(contentHost_);
  auto* layout = new QVBoxLayout(outlinePanel_);
  layout->setContentsMargins(0, 12, 0, 0);
  layout->setSpacing(0);

  outlineEmptyLabel_ = new QLabel(outlinePanel_);
  outlineEmptyLabel_->setObjectName(QStringLiteral("OutlineEmptyLabel"));
  outlineEmptyLabel_->setAlignment(Qt::AlignTop | Qt::AlignHCenter);

  auto* outlineEmptyBox = new QWidget(outlinePanel_);
  auto* emptyBoxLayout = new QVBoxLayout(outlineEmptyBox);
  emptyBoxLayout->setContentsMargins(16, 28, 16, 16);
  emptyBoxLayout->setSpacing(10);
  auto* outlineGlyph = new EmptyOutlineGlyph(outlineEmptyBox);
  emptyOutlineIcon_ = outlineGlyph;
  emptyBoxLayout->addWidget(outlineGlyph, 0, Qt::AlignHCenter);
  emptyBoxLayout->addWidget(outlineEmptyLabel_, 0, Qt::AlignHCenter);
  emptyBoxLayout->addStretch(1);

  outlineModel_ = new muffin::OutlineModel(this);
  outlineModel_->setFoldable(outlineFoldable_);
  auto* outlineTree = new StyledTreeView(outlinePanel_);
  outlineTree->setShowChevrons(outlineFoldable_);
  outlineTree_ = outlineTree;
  outlineTree_->setAccessibleName(tr("Outline"));
  outlineTree_->setObjectName(QStringLiteral("OutlineTree"));
  outlineTree_->setModel(outlineModel_);
  outlineTree_->setHeaderHidden(true);
  outlineTree_->setUniformRowHeights(true);
  outlineTree_->setIndentation(outlineFoldable_ ? 14 : 0);
  outlineTree_->setRootIsDecorated(outlineFoldable_);
  outlineTree_->setItemsExpandable(outlineFoldable_);
  // Double-click navigates (emitOutlineItem); folding uses the expand arrow.
  outlineTree_->setExpandsOnDoubleClick(false);
  outlineTree_->setAnimated(false);
  outlineTree_->setMouseTracking(true);
  outlineTree_->viewport()->setCursor(Qt::PointingHandCursor);
  outlineTree_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  outlineTree_->setSelectionMode(QAbstractItemView::SingleSelection);

  layout->addWidget(outlineEmptyBox, 1);
  layout->addWidget(outlineTree_, 1);
  outlineTree_->hide();

  connect(outlineTree_, &QTreeView::clicked, this, &muffin::SidebarWidget::emitOutlineItem);

  stack_->addWidget(outlinePanel_);
}

void muffin::SidebarWidget::setPanel(Panel panel, PanelChange change) {
  const bool changed = panel_ != panel;
  // A temporary reveal may already show Files when the user selects it.
  // Save explicit choices even when there is no panelChanged signal.
  if (change == PanelChange::UserSelection && panel != Panel::Search) {
    preferredPanel_ = panel;
    QSettings().setValue(kSidebarPanel, panel == Panel::Outline ? QStringLiteral("outline") : QStringLiteral("files"));
  }
  if (changed && panel == Panel::Search)
    panelBeforeSearch_ = panel_;
  panel_ = panel;
  stack_->setCurrentWidget(panel == Panel::Files     ? filesPanel_
                           : panel == Panel::Outline ? outlinePanel_
                                                     : searchPanel_);
  folderToolbar_->setVisible(panel != Panel::Outline);
  for (auto* button :
       {newFileButton_, newFolderButton_, collapseFoldersButton_, refreshFoldersButton_, sortFilesButton_})
    button->setVisible(panel == Panel::Files);
  updateTabButtons();
  if (changed) {
    emit panelChanged(panel);
  }
}

muffin::SidebarWidget::Panel muffin::SidebarWidget::panel() const {
  return panel_;
}

QWidget* muffin::SidebarWidget::activeTreeWidget() const {
  if (panel_ == Panel::Search)
    return searchPanel_->focusWidget();
  if (panel_ == Panel::Files && folderRoot_.isEmpty() && openFolderButton_)
    return openFolderButton_;
  QWidget* active = panel_ == Panel::Files ? fileTree_ : outlineTree_;
  return active ? active : (fileTree_ ? fileTree_ : outlineTree_);
}

void muffin::SidebarWidget::setCurrentDocument(QString displayName, QString filePath, bool modified) {
  Q_UNUSED(displayName);
  Q_UNUSED(modified);
  const bool changed = currentFilePath_ != filePath;
  const QString previousRoot = folderRoot_;
  currentFilePath_ = std::move(filePath);
  followCurrentDocument();
  if (!currentFilePath_.isEmpty() && WorkspaceFileIndex::contains(folderRoot_, currentFilePath_)) {
    const QModelIndex index = fileModel_->index(currentFilePath_);
    if (index.isValid()) {
      fileTree_->setCurrentIndex(index);
      // Status and parse notifications for the same document must not undo
      // the user's collapsed folders (or the restored expansion state).
      // A file opened from a visible row stays where the user clicked it.
      // External navigation only scrolls far enough to reveal an offscreen row.
      if (changed && pendingFolderView_.isEmpty() && previousRoot == folderRoot_)
        fileTree_->scrollTo(index, QAbstractItemView::EnsureVisible);
    }
  } else {
    fileTree_->clearSelection();
    fileTree_->setCurrentIndex({});
  }
}

void muffin::SidebarWidget::setFolderRoot(QString path) {
  folderExplicitlyClosed_ = path.isEmpty();
  folderPinned_ = !path.isEmpty();
  changeFolderRoot(std::move(path));
  if (searchPanel_)
    searchPanel_->setRoot(folderRoot_);
  updateFolderPin();
  emit folderStateChanged();
}

void muffin::SidebarWidget::setFolderPinned(bool pinned) {
  if (folderRoot_.isEmpty())
    return;
  folderPinned_ = pinned;
  folderExplicitlyClosed_ = false;
  if (!pinned)
    followCurrentDocument();
  updateFolderPin();
  emit folderStateChanged();
}

void muffin::SidebarWidget::followCurrentDocument() {
  if (folderPinned_ || folderExplicitlyClosed_ || currentFilePath_.isEmpty())
    return;
  const QString parent = QFileInfo(currentFilePath_).absolutePath();
  if (QFileInfo(parent).isDir())
    changeFolderRoot(parent);
}

void muffin::SidebarWidget::changeFolderRoot(QString path) {
  path = path.isEmpty() ? QString() : QDir::cleanPath(QFileInfo(path).absoluteFilePath());
  if (WorkspaceFileIndex::pathKey(path) == WorkspaceFileIndex::pathKey(folderRoot_)) {
    updateFolderControls();
    return;
  }
  // Preserve each root before collapsing the shared view. Keep the cache bounded
  // even when the user opens files from many unrelated directories.
  const auto previous = captureFolderView();
  if (!previous.isEmpty()) {
    const QString key = WorkspaceFileIndex::pathKey(folderRoot_);
    for (qsizetype i = folderViews_.size(); i > 0; --i)
      if (WorkspaceFileIndex::pathKey(folderViews_.at(i - 1).toMap().value("root").toString()) == key)
        folderViews_.removeAt(i - 1);
    folderViews_.prepend(previous);
    while (folderViews_.size() > 15)
      folderViews_.removeLast();
  }
  const QSignalBlocker blockTree(fileTree_);
  expandAllRequested_ = false;
  folderViewTimer_->stop();
  pendingFolderView_.clear();
  pendingRevealPath_.clear();
  folderExpansionTimer_->stop();
  folderExpansionQueue_.clear();
  queuedFolderExpansions_.clear();
  refreshSelectionPath_.clear();
  refreshAnchorPath_.clear();
  fileTree_->collapseAll();
  expandedFolderPaths_.clear();
  folderRoot_ = std::move(path);
  if (searchPanel_)
    searchPanel_->setDefaultRoot(folderRoot_);
  fileTree_->clearSelection();
  fileTree_->setCurrentIndex({});
  fileTree_->setRootIndex(folderRoot_.isEmpty() ? QModelIndex() : fileModel_->setRootPath(folderRoot_));
  updateFolderControls();
  if (WorkspaceFileIndex::contains(folderRoot_, currentFilePath_)) {
    const QModelIndex currentIndex = fileModel_->index(currentFilePath_);
    if (currentIndex.isValid()) {
      fileTree_->setCurrentIndex(currentIndex);
    }
  }
  for (const auto& value : std::as_const(folderViews_)) {
    const auto state = value.toMap();
    if (WorkspaceFileIndex::pathKey(state.value("root").toString()) == WorkspaceFileIndex::pathKey(folderRoot_)) {
      restoreExpandedFolders(state.value("expanded").toStringList());
      pendingFolderView_ = state;
      folderViewTimer_->start(0);
      break;
    }
  }
  emit folderStateChanged();
}

QVariantMap muffin::SidebarWidget::captureFolderView() const {
  if (folderRoot_.isEmpty())
    return {};
  // A root switched away before asynchronous loading completed still owns its
  // saved position, not the temporary empty view shown during that loading.
  if (!pendingFolderView_.isEmpty()) {
    auto state = pendingFolderView_;
    state.insert("expanded", expandedFolders());
    return state;
  }
  const auto anchor = fileTree_->indexAt({fileTree_->viewport()->width() / 2, 0});
  return {{"root", folderRoot_},
          {"expanded", expandedFolders()},
          {"anchor", fileModel_->filePath(anchor)},
          {"offset", fileTree_->visualRect(anchor).top()},
          {"vertical", fileTree_->verticalScrollBar()->value()},
          {"horizontal", fileTree_->horizontalScrollBar()->value()}};
}

QVariantMap muffin::SidebarWidget::folderState() const {
  QVariantList views;
  const auto current = captureFolderView();
  if (!current.isEmpty())
    views.append(current);
  for (const auto& value : folderViews_)
    if (views.size() < 16 &&
        WorkspaceFileIndex::pathKey(value.toMap().value("root").toString()) != WorkspaceFileIndex::pathKey(folderRoot_))
      views.append(value);
  return {{"pinned", folderPinned_}, {"closed", folderExplicitlyClosed_}, {"views", views}};
}

void muffin::SidebarWidget::restoreFolderState(const QVariantMap& state) {
  folderViews_.clear();
  for (const auto& value : state.value("views").toList()) {
    auto view = value.toMap();
    const auto root = view.value("root").toString();
    if (folderViews_.size() < 16 && !root.isEmpty() && QFileInfo(root).isDir())
      folderViews_.append(view);
  }
  folderPinned_ = state.value("pinned", true).toBool();
  folderExplicitlyClosed_ = state.value("closed", folderRoot_.isEmpty()).toBool();
  followCurrentDocument();
  for (const auto& value : std::as_const(folderViews_)) {
    const auto view = value.toMap();
    if (WorkspaceFileIndex::pathKey(view.value("root").toString()) == WorkspaceFileIndex::pathKey(folderRoot_)) {
      restoreExpandedFolders(view.value("expanded").toStringList());
      pendingFolderView_ = view;
      folderViewTimer_->start(0);
      break;
    }
  }
  updateFolderPin();
  emit folderStateChanged();
}

void muffin::SidebarWidget::restoreFolderView() {
  if ((pendingFolderView_.isEmpty() && pendingRevealPath_.isEmpty()) || !folderExpansionQueue_.isEmpty())
    return;
  // Wait for the root listing / saved branches. directoryLoaded retries this
  // when the asynchronous filesystem model supplies their rows.
  const auto root = fileTree_->rootIndex();
  if (!fileModel_->isDirectoryLoaded(root))
    return;
  for (const auto& path : std::as_const(expandedFolderPaths_)) {
    const QFileInfo info(path);
    if (!info.isDir() || info.isSymLink() || info.isJunction())
      continue;
    const auto branch = fileModel_->index(path);
    if (!fileTree_->isExpanded(branch) || !fileModel_->isDirectoryLoaded(branch))
      return;
  }
  if (!pendingRevealPath_.isEmpty()) {
    const auto target = fileModel_->index(pendingRevealPath_);
    for (auto parent = target.parent(); parent.isValid() && parent != root; parent = parent.parent())
      if (!fileModel_->isDirectoryLoaded(parent))
        return;
    if (target.isValid()) {
      fileTree_->setCurrentIndex(target);
      fileTree_->scrollTo(target, QAbstractItemView::PositionAtCenter);
    }
    pendingRevealPath_.clear();
    return;
  }
  const QString anchorPath = pendingFolderView_.value("anchor").toString();
  const auto anchor = fileModel_->index(anchorPath);
  if (anchor.isValid() && WorkspaceFileIndex::contains(folderRoot_, anchorPath) &&
      !fileTree_->visualRect(anchor).isEmpty()) {
    fileTree_->scrollTo(anchor, QAbstractItemView::PositionAtTop);
    auto* bar = fileTree_->verticalScrollBar();
    bar->setValue(bar->value() + fileTree_->visualRect(anchor).top() - pendingFolderView_.value("offset").toInt());
  } else {
    fileTree_->verticalScrollBar()->setValue(pendingFolderView_.value("vertical").toInt());
  }
  fileTree_->horizontalScrollBar()->setValue(pendingFolderView_.value("horizontal").toInt());
  pendingFolderView_.clear();
}

void muffin::SidebarWidget::updateFolderPin() {
  const QSignalBlocker blocker(folderPinButton_);
  folderPinButton_->setChecked(folderPinned_);
  folderPinButton_->setEnabled(!folderRoot_.isEmpty());
  const QString text = folderPinned_ ? tr("Directory pinned — click to follow the active tab")
                                     : tr("Following active tab — click to pin this directory");
  folderPinButton_->setToolTip(
      text + (folderRoot_.isEmpty() ? QString() : QLatin1Char('\n') + QDir::toNativeSeparators(folderRoot_)));
  folderPinButton_->setAccessibleName(text);
}

QString muffin::SidebarWidget::selectedDirectory() const {
  if (folderRoot_.isEmpty())
    return {};
  const QString selected = fileModel_->filePath(fileTree_->currentIndex());
  const QString relative = QDir(folderRoot_).relativeFilePath(selected);
  if (relative == QStringLiteral("..") || relative.startsWith(QStringLiteral("../")) || QDir::isAbsolutePath(relative))
    return folderRoot_;
  return selected.isEmpty() ? folderRoot_ : QFileInfo(selected).isDir() ? selected : QFileInfo(selected).absolutePath();
}

void muffin::SidebarWidget::updateFolderControls() {
  updateFolderPin();
  const bool open = !folderRoot_.isEmpty();
  fileTree_->setVisible(open);
  filesEmptyState_->setVisible(!open);
  for (auto* button :
       {newFileButton_, newFolderButton_, collapseFoldersButton_, refreshFoldersButton_, sortFilesButton_})
    button->setEnabled(open);
  // A refresh or reorder must not invalidate the row under an inline editor.
  if (inlineEditor_) {
    refreshFoldersButton_->setEnabled(false);
    sortFilesButton_->setEnabled(false);
  }
}

void muffin::SidebarWidget::updateFileSort() {
  if (!fileModel_)
    return;
  for (auto* action : sortFilesMenu_->actions()) {
    if (action->data().isValid() && action->isChecked()) {
      const bool descending = sortFilesMenu_->findChild<QAction*>("SortDescending")->isChecked();
      fileModel_->setSortBy(static_cast<FileTreeModel::SortBy>(action->data().toInt()),
                            descending ? Qt::DescendingOrder : Qt::AscendingOrder);
      return;
    }
  }
}

void muffin::SidebarWidget::refreshFolders() {
  if (folderRoot_.isEmpty() || inlineEditor_)
    return;
  refreshSelectionPath_ = fileModel_->filePath(fileTree_->currentIndex());
  const auto anchor = fileTree_->indexAt({fileTree_->viewport()->width() / 2, 0});
  refreshAnchorPath_ = fileModel_->filePath(anchor);
  refreshAnchorOffset_ = fileTree_->visualRect(anchor).top();
  folderExpansionTimer_->stop();
  folderExpansionQueue_.clear();
  queuedFolderExpansions_.clear();
  fileTree_->setRootIndex(fileModel_->refresh(folderRoot_));
  queueFolderExpansion(folderRoot_);
}

QStringList muffin::SidebarWidget::expandedFolders() const {
  QStringList paths;
  if (folderRoot_.isEmpty())
    return paths;
  const QDir root(folderRoot_);
  for (const QString& path : expandedFolderPaths_) {
    const QString relative = root.relativeFilePath(path);
    if (relative != QStringLiteral(".") && relative != QStringLiteral("..") &&
        !relative.startsWith(QStringLiteral("../")) && !QDir::isAbsolutePath(relative))
      paths.append(relative);
  }
  paths.sort();
  return paths;
}

void muffin::SidebarWidget::restoreExpandedFolders(const QStringList& paths) {
  if (folderRoot_.isEmpty())
    return;
  collapseAllFolders();
  for (const QString& path : paths) {
    const QString relative = QDir::cleanPath(path);
    if (QDir::isAbsolutePath(relative) || relative == QStringLiteral("..") ||
        relative.startsWith(QStringLiteral("../")))
      continue;
    const QString absolute = QDir(folderRoot_).absoluteFilePath(relative);
    if (QFileInfo(absolute).isDir())
      expandedFolderPaths_.insert(absolute);
  }
  queueFolderExpansion(folderRoot_);
}

void muffin::SidebarWidget::queueFolderExpansion(const QString& path) {
  if (folderRoot_.isEmpty())
    return;
  const QString relative = QDir(folderRoot_).relativeFilePath(path);
  if (relative == QStringLiteral("..") || relative.startsWith(QStringLiteral("../")) || QDir::isAbsolutePath(relative))
    return;
  if (!queuedFolderExpansions_.contains(path)) {
    queuedFolderExpansions_.insert(path);
    folderExpansionQueue_.enqueue(path);
  }
  if (!folderExpansionTimer_->isActive())
    folderExpansionTimer_->start(0);
}

void muffin::SidebarWidget::processFolderExpansions() {
  // Restore only saved branches as QFileSystemModel loads them on demand.
  // Continue from directoryLoaded in bounded batches, without opening siblings.
  for (int count = 0; count < 32 && !folderExpansionQueue_.isEmpty(); ++count) {
    const QString path = folderExpansionQueue_.dequeue();
    queuedFolderExpansions_.remove(path);
    const QModelIndex parent = fileModel_->index(path);
    if (!parent.isValid())
      continue;
    if (fileModel_->canFetchMore(parent))
      fileModel_->fetchMore(parent);
    for (int row = 0; row < fileModel_->rowCount(parent); ++row) {
      const auto child = fileModel_->index(row, 0, parent);
      if (!fileModel_->isDir(child))
        continue;
      const QString childPath = fileModel_->filePath(child);
      // Never recursively traverse directory links (including Windows junctions).
      const QFileInfo info(childPath);
      if (info.isSymLink() || info.isJunction())
        continue;
      const bool expand = expandAllRequested_ || expandedFolderPaths_.contains(childPath);
      if (expand)
        fileTree_->setExpanded(child, true);
      bool descendant = false;
      const QString prefix = childPath + QLatin1Char('/');
      if (!expand)
        for (const auto& desired : expandedFolderPaths_)
          if (desired.startsWith(prefix)) {
            descendant = true;
            break;
          }
      if (expand || descendant) {
        if (fileModel_->canFetchMore(child))
          fileModel_->fetchMore(child);
        queueFolderExpansion(childPath);
      }
    }
  }
  if (!folderExpansionQueue_.isEmpty())
    folderExpansionTimer_->start(0);
  else if (!pendingFolderView_.isEmpty() || !pendingRevealPath_.isEmpty())
    folderViewTimer_->start(0);
}

void muffin::SidebarWidget::collapseAllFolders() {
  pendingFolderView_.clear();
  pendingRevealPath_.clear();
  expandAllRequested_ = false;
  refreshSelectionPath_.clear();
  refreshAnchorPath_.clear();
  folderExpansionTimer_->stop();
  folderExpansionQueue_.clear();
  queuedFolderExpansions_.clear();
  fileTree_->collapseAll();
  expandedFolderPaths_.clear();
  emit folderStateChanged();
}

void muffin::SidebarWidget::expandAllFolders() {
  if (folderRoot_.isEmpty())
    return;
  expandAllRequested_ = true;
  queueFolderExpansion(folderRoot_);
}

QString muffin::SidebarWidget::folderRoot() const {
  return folderRoot_;
}

void muffin::SidebarWidget::setCurrentPath(QString path) {
  if (path.isEmpty() || !WorkspaceFileIndex::contains(folderRoot_, path)) {
    return;
  }
  // Explicit navigation takes precedence over an asynchronous saved viewport.
  pendingFolderView_.clear();
  pendingRevealPath_ = path;
  // A freshly-created entry in a folder the model never listed won't have an
  // index until that parent's children are fetched, so expand/fetch every
  // ancestor first (the QFileSystemModel populates lazily per directory).
  QModelIndex ancestor = fileModel_->index(QFileInfo(path).absolutePath());
  while (ancestor.isValid() && ancestor != fileTree_->rootIndex()) {
    fileTree_->expand(ancestor);
    if (fileModel_->canFetchMore(ancestor))
      fileModel_->fetchMore(ancestor);
    ancestor = ancestor.parent();
  }
  const QModelIndex index = fileModel_->index(path);
  if (index.isValid()) {
    fileTree_->setCurrentIndex(index);
    fileTree_->scrollTo(index, QAbstractItemView::PositionAtCenter);
  }
  folderViewTimer_->start(0);
}

void muffin::SidebarWidget::beginInlineRename(QString path) {
  if (path.isEmpty() || !fileTree_ || !fileModel_) {
    return;
  }
  setCurrentPath(path); // expands ancestors + selects + scrolls to the row
  const QModelIndex idx = fileModel_->index(path);
  if (!idx.isValid() || !QFileInfo(path).isWritable()) {
    return; // unresolvable or read-only: no inline editor (silent no-op)
  }
  showInlineEditor(idx);
}

void muffin::SidebarWidget::beginInlineCreate(QString tempPath) {
  if (tempPath.isEmpty() || !fileTree_ || !fileModel_) {
    return;
  }
  pendingCreatePaths_.insert(tempPath);
  const QString parentDir = QFileInfo(tempPath).absolutePath();
  const QModelIndex parentIdx = fileModel_->index(parentDir);
  if (parentIdx.isValid()) {
    fileTree_->expand(parentIdx);
  }
  // The temp entry was just created on disk; QFileSystemModel refreshes async via its worker,
  // so index(tempPath) is usually invalid until directoryLoaded fires for the parent. Resolve
  // immediately if possible; otherwise wait for directoryLoaded (one-shot) with a short timer
  // fallback. Both paths route through the idempotent resolveAndEdit.
  if (fileModel_->index(tempPath).isValid()) {
    resolveAndEdit(tempPath);
    return;
  }
  if (directoryLoadedConn_) {
    QObject::disconnect(directoryLoadedConn_);
  }
  directoryLoadedConn_ = QObject::connect(fileModel_, &FileTreeModel::directoryLoaded, this,
                                          [this, tempPath, parentDir](const QString& loadedDir) {
                                            if (loadedDir != parentDir) {
                                              return;
                                            }
                                            if (directoryLoadedConn_) {
                                              QObject::disconnect(directoryLoadedConn_);
                                              directoryLoadedConn_ = QMetaObject::Connection{};
                                            }
                                            resolveAndEdit(tempPath);
                                          });
  QTimer::singleShot(150, this, [this, tempPath] { resolveAndEdit(tempPath); });
}

void muffin::SidebarWidget::resolveAndEdit(QString path) {
  if (!fileTree_ || !fileModel_) {
    return;
  }
  // Idempotent: directoryLoaded and the fallback timer can both fire.
  if (inlineEditor_) {
    return; // an editor is already open
  }
  const QModelIndex idx = fileModel_->index(path);
  if (!idx.isValid()) {
    return; // entry gone (cancelled / deleted) before it could be resolved
  }
  showInlineEditor(idx);
}

void muffin::SidebarWidget::showInlineEditor(QModelIndex idx) {
  if (!fileTree_ || !fileModel_ || !idx.isValid()) {
    return;
  }
  // One editor at a time: discard any still-open editor from a prior gesture.
  if (inlineEditor_) {
    inlineEditor_->deleteLater();
  }
  editingIndex_ = idx;
  fileTree_->setCurrentIndex(idx);
  fileTree_->scrollTo(idx, QAbstractItemView::PositionAtCenter);
  // Defer creation to the next event-loop iteration so it happens AFTER any active context-menu
  // exec() loop has fully torn down — the menu's focus events then land before the editor exists
  // (FileNameEdit::focusOutEvent also ignores PopupFocusReason as belt-and-braces). The
  // QPersistentModelIndex survives the model refresh the file watcher may emit in the meantime.
  const QPersistentModelIndex persistent(idx);
  QTimer::singleShot(0, fileTree_, [this, persistent]() {
    if (!fileTree_ || !fileModel_) {
      return;
    }
    const QModelIndex i = persistent;
    if (!i.isValid()) {
      return;
    }
    const QRect rowRect = fileTree_->visualRect(i);
    if (rowRect.isNull()) {
      return; // row not laid out / scrolled out of view
    }
    auto* editor = new FileNameEdit(fileTree_->viewport());
    inlineEditor_ = editor;
    updateFolderControls();
    editor->setContext(contextForIndex(i));
    editor->setText(fileModel_->fileName(i));
    editor->setGeometry(rowRect);
    editor->selectBasename();
    editor->validateFn = [this](muffin::InlineEditContext ctx, const QString& name) {
      muffin::InlineValidation out;
      emit inlineValidateRequested(ctx, name, &out);
      return out;
    };
    editor->commitFn = [this](muffin::InlineEditContext ctx, const QString& name) {
      forgetPendingCreate(ctx.oldPath);
      emit inlineCommitRequested(ctx, name);
    };
    editor->cancelFn = [this](muffin::InlineEditContext ctx) {
      forgetPendingCreate(ctx.oldPath);
      emit inlineCancelRequested(ctx);
    };
    connect(editor, &QObject::destroyed, this, [this, editor] {
      if (inlineEditor_ && inlineEditor_.data() != editor)
        return;
      editingIndex_ = QPersistentModelIndex();
      inlineEditor_.clear();
      updateFolderControls();
    });
    // Keep the editor glued to its row while the tree scrolls (otherwise the viewport scrolls
    // under the static child widget). Auto-disconnects when `editor` is destroyed.
    if (auto* bar = fileTree_->verticalScrollBar()) {
      connect(bar, &QAbstractSlider::valueChanged, editor, [this, editor](int) {
        if (!inlineEditor_ || !editingIndex_.isValid()) {
          return;
        }
        const QRect rect = fileTree_->visualRect(QModelIndex(editingIndex_));
        if (!rect.isNull()) {
          editor->setGeometry(rect);
        }
      });
    }
    editor->show();
    editor->setFocus(Qt::OtherFocusReason);
  });
}

muffin::InlineEditContext muffin::SidebarWidget::contextForIndex(const QModelIndex& index) const {
  muffin::InlineEditContext ctx;
  if (!fileModel_ || !index.isValid()) {
    return ctx;
  }
  ctx.oldPath = fileModel_->filePath(index);
  ctx.isFolder = fileModel_->isDir(index);
  ctx.pendingCreate = pendingCreatePaths_.contains(ctx.oldPath);
  return ctx;
}

void muffin::SidebarWidget::forgetPendingCreate(const QString& path) {
  pendingCreatePaths_.remove(path);
}

void muffin::SidebarWidget::setOutline(QVector<OutlineEntry> entries) {
  const bool empty = entries.isEmpty();
  outlineModel_->setEntries(std::move(entries));
  if (outlineFoldable_) {
    outlineTree_->expandAll();
  }
  outlineEmptyLabel_->setVisible(empty);
  if (emptyOutlineIcon_) {
    emptyOutlineIcon_->parentWidget()->setVisible(empty);
  }
  outlineTree_->setVisible(!empty);
}

void muffin::SidebarWidget::clearOutline() {
  outlineModel_->clear();
  outlineTree_->hide();
  outlineEmptyLabel_->show();
  if (emptyOutlineIcon_) {
    emptyOutlineIcon_->parentWidget()->show();
  }
}

void muffin::SidebarWidget::setOutlineFoldable(bool foldable) {
  if (outlineFoldable_ == foldable) {
    return;
  }
  outlineFoldable_ = foldable;
  outlineTree_->setIndentation(foldable ? 14 : 0);
  outlineTree_->setRootIsDecorated(foldable);
  outlineTree_->setItemsExpandable(foldable);
  if (auto* styledOutline = dynamic_cast<StyledTreeView*>(outlineTree_)) {
    styledOutline->setShowChevrons(foldable);
  }
  outlineModel_->setFoldable(foldable);
  applyStyle(); // toggle the expand-arrow rule
  if (foldable) {
    outlineTree_->expandAll();
  }
}

void muffin::SidebarWidget::applyTheme(const ThemeDefinition& theme) {
  currentTheme_ = theme;
  fileTreeDelegate_->setColors(theme.colors);
  applyStyle();
}

void muffin::SidebarWidget::retranslateUi() {
  updateFolderPin();
  if (openFolderButton_)
    openFolderButton_->setText(QCoreApplication::translate("muffin::MainWindow", "Open Folder"));
  if (newFileButton_) {
    const auto label = [](QToolButton* button, const QString& text) {
      button->setToolTip(text);
      button->setAccessibleName(text);
    };
    label(newFileButton_, tr("New File"));
    label(newFolderButton_, tr("New Folder"));
    label(collapseFoldersButton_, tr("Collapse All Folders"));
    label(refreshFoldersButton_, tr("Refresh Files"));
    label(sortFilesButton_, tr("Sort Files"));
    sortFilesMenu_->findChild<QAction*>("SortByName")->setText(tr("File Name"));
    sortFilesMenu_->findChild<QAction*>("SortByModified")->setText(tr("Date Modified"));
    sortFilesMenu_->findChild<QAction*>("SortByCreated")->setText(tr("Date Created"));
    sortFilesMenu_->findChild<QAction*>("SortByType")->setText(tr("File Type"));
    sortFilesMenu_->findChild<QAction*>("SortBySize")->setText(tr("File Size"));
    sortFilesMenu_->findChild<QAction*>("SortAscending")->setText(tr("Ascending"));
    sortFilesMenu_->findChild<QAction*>("SortDescending")->setText(tr("Descending"));
  }
  if (filesTabButton_) {
    filesTabButton_->setText(tr("Files"));
  }
  if (outlineTabButton_) {
    outlineTabButton_->setText(tr("Outline"));
  }
  if (searchFilesButton_) {
    searchFilesButton_->setAccessibleName(tr("Search"));
  }
  if (outlineEmptyLabel_) {
    outlineEmptyLabel_->setText(tr("No Headings"));
  }
  updateTabButtons();
}

void muffin::SidebarWidget::changeEvent(QEvent* event) {
  if (event->type() == QEvent::LanguageChange) {
    retranslateUi();
  }
  QWidget::changeEvent(event);
}

void muffin::SidebarWidget::setSlideTransitionWidth(int lockedWidth) {
  const int normalized = qMax(0, lockedWidth);
  if (slideTransitionWidth_ == normalized) {
    return;
  }
  slideTransitionWidth_ = normalized;
  updateContentHostGeometry();
}

QSize muffin::SidebarWidget::sizeHint() const {
  if (!contentHost_) {
    return QSize(kMinimumWidth, 400);
  }
  const QSize hint = contentHost_->sizeHint();
  return QSize(qMax(kMinimumWidth, hint.width() + 1), hint.height());
}

QSize muffin::SidebarWidget::minimumSizeHint() const {
  return QSize(0, contentHost_ ? contentHost_->minimumSizeHint().height() : 0);
}

void muffin::SidebarWidget::resizeEvent(QResizeEvent* event) {
  QWidget::resizeEvent(event);
  updateContentHostGeometry();
}

void muffin::SidebarWidget::updateContentHostGeometry() {
  if (!contentHost_) {
    return;
  }
  // Reserve 1px on the right for #MuffinSidebar's border-right hairline.
  const int visibleWidth = qMax(0, width() - 1);
  if (slideTransitionWidth_ > 0) {
    const int contentWidth = qMax(0, slideTransitionWidth_ - 1);
    contentHost_->setGeometry(visibleWidth - contentWidth, 0, contentWidth, height());
  } else {
    contentHost_->setGeometry(0, 0, visibleWidth, height());
  }
  syncTabIndicator(false);
}

void muffin::SidebarWidget::syncTabIndicator(bool animate) {
  if (!tabIndicator_ || !filesTabButton_ || !outlineTabButton_ || !contentHost_) {
    return;
  }
  QToolButton* active = (panel_ == Panel::Outline) ? outlineTabButton_ : filesTabButton_;
  const QPoint topLeft = active->mapTo(contentHost_, QPoint(0, active->height() - 2));
  const int inset = 12;
  const int targetW = qMax(24, active->width() - inset * 2);
  const QRect target(topLeft.x() + inset, topLeft.y(), targetW, 2);
  if (active->width() <= 0) {
    return;
  }
  constexpr auto kAnimProp = "muffinTabIndicatorAnim";
  if (auto* prev = tabIndicator_->property(kAnimProp).value<QPropertyAnimation*>()) {
    prev->stop();
    prev->deleteLater();
    tabIndicator_->setProperty(kAnimProp, QVariant());
  }
  const bool motion = animate && isVisible() && tabIndicator_->isVisible() &&
                      !QSettings().value(QStringLiteral("appearance/reducedMotion"), false).toBool();
  tabIndicator_->show();
  tabIndicator_->raise();
  if (!motion) {
    tabIndicator_->setGeometry(target);
    return;
  }
  auto* anim = new QPropertyAnimation(tabIndicator_, "geometry", tabIndicator_);
  anim->setDuration(180);
  anim->setEasingCurve(QEasingCurve::OutCubic);
  anim->setStartValue(tabIndicator_->geometry());
  anim->setEndValue(target);
  tabIndicator_->setProperty(kAnimProp, QVariant::fromValue(anim));
  connect(anim, &QPropertyAnimation::finished, tabIndicator_, [this, anim] {
    if (tabIndicator_ && tabIndicator_->property(kAnimProp).value<QPropertyAnimation*>() == anim) {
      tabIndicator_->setProperty(kAnimProp, QVariant());
    }
    anim->deleteLater();
  });
  anim->start();
}

void muffin::SidebarWidget::updateTabButtons() {
  filesTabButton_->setChecked(panel_ != Panel::Outline);
  outlineTabButton_->setChecked(panel_ == Panel::Outline);
  searchFilesButton_->setChecked(panel_ == Panel::Search);
  const auto key = ShortcutSettings::instance().sequence(QStringLiteral("edit.find_in_folder"),
                                                         QKeySequence(QStringLiteral("Ctrl+Shift+F")));
  searchFilesButton_->setToolTip(
      panel_ == Panel::Search
          ? (panelBeforeSearch_ == Panel::Outline ? outlineTabButton_->text() : filesTabButton_->text())
          : tr("Search") +
                (key.isEmpty() ? QString() : QStringLiteral(" (%1)").arg(key.toString(QKeySequence::NativeText))));
  QTimer::singleShot(0, this, [this] { syncTabIndicator(isVisible()); });
}

void muffin::SidebarWidget::applyStyle() {
  setStyleSheet(sidebarStyleSheet(currentTheme_, outlineFoldable_));
  searchPanel_->setThemeDefinition(currentTheme_);
  const QColor accent =
      currentTheme_.colors.accent.isValid() ? currentTheme_.colors.accent : currentTheme_.colors.chromeText;
  if (tabIndicator_) {
    tabIndicator_->setStyleSheet(QStringLiteral("background:%1; border-radius:1px;").arg(accent.name(QColor::HexRgb)));
  }
  if (auto* styledFiles = dynamic_cast<StyledTreeView*>(fileTree_)) {
    styledFiles->setChevronColor(currentTheme_.colors.chromeMuted);
  }
  if (auto* styledOutline = dynamic_cast<StyledTreeView*>(outlineTree_)) {
    styledOutline->setChevronColor(currentTheme_.colors.chromeMuted);
  }
  if (auto* folderGlyph = dynamic_cast<EmptyFolderGlyph*>(emptyFolderIcon_)) {
    folderGlyph->setColors(currentTheme_.colors.chromeMuted, accent);
  }
  if (auto* outlineGlyph = dynamic_cast<EmptyOutlineGlyph*>(emptyOutlineIcon_)) {
    outlineGlyph->setColors(currentTheme_.colors.chromeMuted, accent);
  }
  const auto color = currentTheme_.colors.chromeText;
  newFileButton_->setIcon(
      folderToolbarIcon("<path d='M9 1.5H3.5v13h5M9 1.5l3.5 3.5H9z'/><path d='M12 8v6m-3-3h6'/>", color));
  newFolderButton_->setIcon(
      folderToolbarIcon("<path d='M7 12.5H1.5v-10h4l2 2h7v3'/><path d='M12 8v6m-3-3h6'/>", color));
  collapseFoldersButton_->setIcon(folderToolbarIcon("<path d='M5 1.5h9.5V11M1.5 5h9.5v9.5H1.5zM4 9.75h4.5'/>", color));
  refreshFoldersButton_->setIcon(folderToolbarIcon("<path d='M13.5 6.5a5.5 5.5 0 1 0-.5 4M13.5 2.5v4h-4'/>", color));
  sortFilesButton_->setIcon(folderToolbarIcon("<path d='M2 3h7M2 7h5M2 11h3M12 3v10m-2.5-2.5L12 13l2.5-2.5'/>", color));
  searchFilesButton_->setIcon(
      folderToolbarIcon("<circle cx='6.75' cy='6.75' r='4.75'/><path d='M10.25 10.25l4.25 4.25'/>", color));
  folderPinButton_->setIcon(folderToolbarIcon("<path d='M5 1.5h6M6 1.5v5L3.5 9h9L10 6.5v-5M8 9v5.5'/>", color));
}

void muffin::SidebarWidget::emitOutlineItem(const QModelIndex& index) {
  const OutlineEntry* entry = outlineModel_->entry(index);
  if (!entry) {
    return;
  }
  emit outlineActivated(entry->nodeId, entry->sourceRange);
}
