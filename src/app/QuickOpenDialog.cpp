// NOTE: This file contains tr() calls and therefore MUST NOT contain any
// `namespace muffin { }` block — lupdate loses the namespace prefix otherwise
// and generates context `QuickOpenDialog` instead of `muffin::QuickOpenDialog`,
// so translations never match at runtime (see CLAUDE.md). All QuickOpenDialog
// methods use fully-qualified `muffin::` names; tr()-free helpers live in an
// anonymous namespace at file scope (which the rule permits).

#include "app/QuickOpenDialog.h"
#include "app/SearchSettings.h"
#include "theme/ChromeStyleSheet.h"
#include "theme/ThemeDefinition.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QEasingCurve>
#include <QEvent>
#include <QFileInfo>
#include <QFrame>
#include <QFutureWatcher>
#include <QGraphicsDropShadowEffect>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QListWidgetItem>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPropertyAnimation>
#include <QScreen>
#include <QSet>
#include <QShowEvent>
#include <QSizePolicy>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QTextLayout>
#include <QTimer>
#include <QVBoxLayout>
#include <QtConcurrentRun>
#include <algorithm>

namespace {

// Crisp antialiased magnifying-glass icon rendered inside the command-palette header.
class SearchGlyphWidget final : public QWidget {
public:
  explicit SearchGlyphWidget(QWidget* parent = nullptr) : QWidget(parent) { setFixedSize(18, 18); }

  void setInk(const QColor& ink) {
    if (ink_ != ink) {
      ink_ = ink;
      update();
    }
  }

protected:
  void paintEvent(QPaintEvent*) override {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    QPen pen(ink_, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(QRectF(2.5, 2.5, 9.5, 9.5));
    p.drawLine(QPointF(10.8, 10.8), QPointF(15.2, 15.2));
  }

private:
  QColor ink_{110, 118, 129};
};

// Returns character highlight ranges in `text` for the query tokens (case-insensitive).
// Tries contiguous token matches first, falling back to subsequence highlights so
// fuzzy matches remain visually scannable without cluttering unrelated text.
QVector<QTextLayout::FormatRange> matchHighlightRanges(const QString& text, const QString& query,
                                                       const QTextCharFormat& format) {
  QVector<QTextLayout::FormatRange> ranges;
  const QString trimmed = query.trimmed();
  if (trimmed.isEmpty() || text.isEmpty()) {
    return ranges;
  }
  const QString lowerText = text.toLower();
  QVector<bool> matched(text.size(), false);

  const QStringList parts = trimmed.split(QLatin1Char(' '), Qt::SkipEmptyParts);
  for (const QString& part : parts) {
    const QString normalized = QString(part).replace(QLatin1Char('\\'), QLatin1Char('/'));
    const QStringList segments = normalized.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    for (const QString& seg : segments) {
      const QString lowerSeg = seg.toLower();
      if (lowerSeg.isEmpty()) {
        continue;
      }
      const qsizetype pos = lowerText.indexOf(lowerSeg);
      if (pos >= 0) {
        for (qsizetype i = pos; i < pos + lowerSeg.size() && i < matched.size(); ++i) {
          matched[i] = true;
        }
      } else {
        qsizetype cursor = 0;
        QVector<qsizetype> indices;
        indices.reserve(lowerSeg.size());
        for (const QChar ch : lowerSeg) {
          const qsizetype found = lowerText.indexOf(ch, cursor);
          if (found < 0) {
            indices.clear();
            break;
          }
          indices.append(found);
          cursor = found + 1;
        }
        for (const qsizetype idx : indices) {
          if (idx >= 0 && idx < matched.size()) {
            matched[idx] = true;
          }
        }
      }
    }
  }

  int i = 0;
  while (i < matched.size()) {
    if (!matched[i]) {
      ++i;
      continue;
    }
    int start = i;
    while (i < matched.size() && matched[i]) {
      ++i;
    }
    ranges.append({start, i - start, format});
  }
  return ranges;
}

class FileDelegate final : public QStyledItemDelegate {
public:
  using QStyledItemDelegate::QStyledItemDelegate;

  void setQuery(const QString& query) { query_ = query; }
  void setColors(const QColor& accent, const QColor& hover) {
    accent_ = accent;
    hover_ = hover;
  }

  QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override {
    const bool hasParent = !index.data(Qt::UserRole + 1).toString().isEmpty();
    return {0, option.fontMetrics.height() * (hasParent ? 2 : 1) + (hasParent ? 18 : 16)};
  }

  void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override {
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setClipRect(option.rect);

    const bool selected = option.state & QStyle::State_Selected;
    const bool hovered = !selected && (option.state & QStyle::State_MouseOver);
    const QRectF pillRect = QRectF(option.rect).adjusted(6.0, 2.0, -6.0, -2.0);

    // Native Windows styles may paint a pale selected row while the palette
    // still offers white HighlightedText. Paint the paired theme colors together.
    if (selected) {
      painter->setPen(Qt::NoPen);
      painter->setBrush(option.palette.color(QPalette::Highlight));
      painter->drawRoundedRect(pillRect, 6.0, 6.0);
    } else if (hovered && hover_.isValid()) {
      painter->setPen(Qt::NoPen);
      painter->setBrush(hover_);
      painter->drawRoundedRect(pillRect, 6.0, 6.0);
    }

    const QColor primaryColor = option.palette.color(selected ? QPalette::HighlightedText : QPalette::Text);
    const QColor secondaryColor =
        option.palette.color(selected ? QPalette::HighlightedText : QPalette::PlaceholderText);

    const QRect area = option.rect.adjusted(14, 7, -14, -7);
    const int height = option.fontMetrics.height();
    const QString parent = index.data(Qt::UserRole + 1).toString();

    // Subtle vector document glyph on the left of each item.
    const qreal iconSize = 14.0;
    const qreal iconX = area.x();
    const qreal iconY = area.y() + (height - iconSize) / 2.0;
    {
      painter->save();
      QColor iconColor = selected ? primaryColor : secondaryColor;
      if (selected) {
        iconColor.setAlphaF(0.85);
      }
      QPen iconPen(iconColor, 1.15, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
      painter->setPen(iconPen);
      painter->setBrush(Qt::NoBrush);
      QPainterPath doc;
      doc.moveTo(iconX + 2.5, iconY + 1.0);
      doc.lineTo(iconX + 8.5, iconY + 1.0);
      doc.lineTo(iconX + 12.0, iconY + 4.5);
      doc.lineTo(iconX + 12.0, iconY + 13.0);
      doc.lineTo(iconX + 2.5, iconY + 13.0);
      doc.closeSubpath();
      painter->drawPath(doc);
      painter->drawLine(QPointF(iconX + 8.5, iconY + 1.0), QPointF(iconX + 8.5, iconY + 4.5));
      painter->drawLine(QPointF(iconX + 8.5, iconY + 4.5), QPointF(iconX + 12.0, iconY + 4.5));
      painter->restore();
    }

    const int textLeft = area.x() + 22;
    const int textWidth = qMax(1, area.right() - textLeft + 1);
    const QString fileName = option.fontMetrics.elidedText(index.data().toString(), Qt::ElideRight, textWidth);

    // Paint filename with query match highlights. Keep selected rows using exact
    // HighlightedText ink so contrast matches the paired highlight fill across all themes.
    QTextLayout nameLayout(fileName, option.font);
    QTextCharFormat matchFmt;
    matchFmt.setFontWeight(QFont::DemiBold);
    matchFmt.setForeground(selected ? primaryColor : (accent_.isValid() ? accent_ : primaryColor));
    const auto ranges = matchHighlightRanges(fileName, query_, matchFmt);
    if (!ranges.isEmpty()) {
      nameLayout.setFormats(ranges);
    }
    nameLayout.beginLayout();
    QTextLine nameLine = nameLayout.createLine();
    if (nameLine.isValid()) {
      nameLine.setLineWidth(textWidth);
    }
    nameLayout.endLayout();

    painter->setPen(primaryColor);
    const qreal nameY = area.y() + (height - nameLayout.boundingRect().height()) / 2.0;
    nameLayout.draw(painter, QPointF(textLeft, nameY));

    if (!parent.isEmpty()) {
      QFont subFont = option.font;
      if (subFont.pixelSize() > 11) {
        subFont.setPixelSize(subFont.pixelSize() - 1);
      } else if (subFont.pointSizeF() > 8.5) {
        subFont.setPointSizeF(subFont.pointSizeF() - 0.8);
      }
      const QFontMetrics subFm(subFont);
      painter->setFont(subFont);
      QColor subColor = secondaryColor;
      if (selected) {
        subColor.setAlphaF(0.82);
      }
      painter->setPen(subColor);
      painter->drawText(QRect(textLeft, area.y() + height + 2, textWidth, height), Qt::AlignVCenter,
                        subFm.elidedText(parent, Qt::ElideMiddle, textWidth));
    }
    painter->restore();
  }

private:
  QString query_;
  QColor accent_;
  QColor hover_;
};

} // namespace

muffin::QuickOpenDialog::QuickOpenDialog(QWidget* parent) : QDialog(parent) {
  setObjectName("QuickOpenDialog");
  setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint);
  setAttribute(Qt::WA_TranslucentBackground, true);
  setMinimumSize(580, 380);
  resize(650, 440);

  auto* outerLayout = new QVBoxLayout(this);
  // Reserve space around the floating card so the drop shadow renders cleanly without clipping.
  outerLayout->setContentsMargins(16, 12, 16, 22);
  outerLayout->setSpacing(0);

  card_ = new QFrame(this);
  card_->setObjectName(QStringLiteral("QuickOpenCard"));
  outerLayout->addWidget(card_, 1);

  shadow_ = new QGraphicsDropShadowEffect(card_);
  shadow_->setBlurRadius(28);
  shadow_->setOffset(0, 8);
  shadow_->setColor(QColor(0, 0, 0, 56));
  card_->setGraphicsEffect(shadow_);

  auto* cardLayout = new QVBoxLayout(card_);
  cardLayout->setContentsMargins(0, 0, 0, 0);
  cardLayout->setSpacing(0);

  // Command input header
  auto* header = new QWidget(card_);
  header->setObjectName(QStringLiteral("QuickOpenHeader"));
  auto* headerLayout = new QHBoxLayout(header);
  headerLayout->setContentsMargins(16, 11, 16, 11);
  headerLayout->setSpacing(10);

  auto* searchGlyph = new SearchGlyphWidget(header);
  searchIcon_ = searchGlyph;
  headerLayout->addWidget(searchGlyph, 0, Qt::AlignVCenter);

  filterEdit_ = new QLineEdit(header);
  filterEdit_->setObjectName("QuickOpenFilter");
  filterEdit_->setAccessibleName(tr("Quick Open"));
  filterEdit_->setFrame(false);
  filterEdit_->installEventFilter(this);
  headerLayout->addWidget(filterEdit_, 1);
  cardLayout->addWidget(header);

  auto* topDivider = new QFrame(card_);
  topDivider->setObjectName(QStringLiteral("QuickOpenDivider"));
  topDivider->setFrameShape(QFrame::NoFrame);
  topDivider->setFixedHeight(1);
  cardLayout->addWidget(topDivider);

  // Results list
  list_ = new QListWidget(card_);
  list_->setObjectName("QuickOpenResults");
  list_->setItemDelegate(new FileDelegate(list_));
  list_->setAccessibleName(tr("Matching files"));
  list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  list_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
  list_->setMouseTracking(true);
  list_->setSortingEnabled(false);
  cardLayout->addWidget(list_, 1);

  auto* bottomDivider = new QFrame(card_);
  bottomDivider->setObjectName(QStringLiteral("QuickOpenFooterDivider"));
  bottomDivider->setFrameShape(QFrame::NoFrame);
  bottomDivider->setFixedHeight(1);
  cardLayout->addWidget(bottomDivider);

  // Compact footer with status, workspace scope, and keyboard hints
  auto* footer = new QWidget(card_);
  footer->setObjectName(QStringLiteral("QuickOpenFooter"));
  auto* footerLayout = new QHBoxLayout(footer);
  footerLayout->setContentsMargins(16, 7, 16, 8);
  footerLayout->setSpacing(12);

  auto* metaLayout = new QVBoxLayout();
  metaLayout->setContentsMargins(0, 0, 0, 0);
  metaLayout->setSpacing(1);

  statusLabel_ = new QLabel(footer);
  statusLabel_->setWordWrap(true);
  statusLabel_->setObjectName("QuickOpenStatus");
  metaLayout->addWidget(statusLabel_);

  scopeLabel_ = new QLabel(footer);
  scopeLabel_->setObjectName(QStringLiteral("QuickOpenScope"));
  scopeLabel_->setTextFormat(Qt::PlainText);
  scopeLabel_->setWordWrap(false);
  scopeLabel_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  metaLayout->addWidget(scopeLabel_);
  footerLayout->addLayout(metaLayout, 1);

  hintsLabel_ = new QLabel(QStringLiteral("↑↓  ·  ↵  ·  Esc"), footer);
  hintsLabel_->setObjectName(QStringLiteral("QuickOpenHints"));
  hintsLabel_->setTextFormat(Qt::PlainText);
  hintsLabel_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
  footerLayout->addWidget(hintsLabel_, 0, Qt::AlignVCenter);

  cardLayout->addWidget(footer);

  filterTimer_ = new QTimer(this);
  filterTimer_->setSingleShot(true);
  filterTimer_->setInterval(70);
  connect(filterTimer_, &QTimer::timeout, this, [this] { applyFilter(filterEdit_->text()); });
  QObject::connect(filterEdit_, &QLineEdit::textChanged, filterTimer_, qOverload<>(&QTimer::start));
  QObject::connect(list_, &QListWidget::itemDoubleClicked, this, [this]() { accept(); });

  retranslateUi();
  setThemeDefinition(ThemeDefinition::builtIn(QStringLiteral("github")).value());
}

muffin::QuickOpenDialog::~QuickOpenDialog() {
  if (cancel_)
    cancel_->store(true);
}

void muffin::QuickOpenDialog::setSmoothAnimationsEnabled(bool enabled) {
  smoothAnimationsEnabled_ = enabled;
}

void muffin::QuickOpenDialog::setWorkspace(const QString& root, const QStringList& extensions) {
  if (cancel_)
    cancel_->store(true);
  root_ = root;
  truncated_ = false;
  unreadable_ = 0;
  if (root.isEmpty()) {
    scanning_ = false;
    retranslateUi();
    return;
  }
  // History must not bypass the workspace's extension, hidden or ignore rules.
  // With a workspace, candidates come exclusively from the filtered scan.
  candidates_.clear();
  applyFilter(filterEdit_->text());
  cancel_ = std::make_shared<std::atomic_bool>(false);
  const auto cancellation = cancel_;
  scanning_ = true;
  auto* watcher = new QFutureWatcher<WorkspaceFiles>(this);
  connect(watcher, &QFutureWatcher<WorkspaceFiles>::finished, this, [this, watcher, cancellation] {
    const auto result = watcher->result();
    watcher->deleteLater();
    if (cancellation != cancel_)
      return;
    QSet<QString> seen;
    for (const auto& path : candidates_)
      seen.insert(WorkspaceFileIndex::pathKey(path));
    for (const auto& path : result.paths) {
      if (!seen.contains(WorkspaceFileIndex::pathKey(path)))
        candidates_.append(path);
    }
    scanning_ = false;
    truncated_ = result.truncated;
    unreadable_ = result.unreadableDirectories.size() + result.unreadableIgnoreFiles.size();
    applyFilter(filterEdit_->text());
  });
  const auto options = SearchSettings::load().scan;
  watcher->setFuture(QtConcurrent::run([root, extensions, cancellation, options] {
    return WorkspaceFileIndex::scan(root, extensions, cancellation, options);
  }));
  retranslateUi();
}

void muffin::QuickOpenDialog::setCandidates(QStringList paths) {
  candidates_.clear();
  QSet<QString> seen;
  for (const auto& path : paths) {
    const QString key = WorkspaceFileIndex::pathKey(path);
    if (!QFileInfo(path).isFile() || seen.contains(key))
      continue;
    candidates_.append(QFileInfo(path).absoluteFilePath());
    seen.insert(key);
  }
  applyFilter(filterEdit_->text());
  if (list_->count() > 0) {
    list_->setCurrentRow(0);
  }
  filterEdit_->setFocus();
  filterEdit_->selectAll();
}

QString muffin::QuickOpenDialog::selectedPath() const {
  if (const QListWidgetItem* item = list_->currentItem()) {
    return item->data(Qt::UserRole).toString();
  }
  return {};
}

bool muffin::QuickOpenDialog::eventFilter(QObject* watched, QEvent* event) {
  if (watched == filterEdit_ && event->type() == QEvent::KeyPress) {
    auto* keyEvent = static_cast<QKeyEvent*>(event);
    const int key = keyEvent->key();
    const bool navigate = key == Qt::Key_Down || key == Qt::Key_Up || key == Qt::Key_PageDown || key == Qt::Key_PageUp;
    const bool acceptSelection = key == Qt::Key_Return || key == Qt::Key_Enter;
    if ((navigate || acceptSelection) && filterTimer_->isActive()) {
      filterTimer_->stop();
      applyFilter(filterEdit_->text());
    }
    if (navigate) {
      if (list_->count() > 0) {
        // Hand the navigation key to the list directly so the selection moves
        // even though the filter box keeps keyboard focus.
        QKeyEvent navigation(keyEvent->type(), key, keyEvent->modifiers(), keyEvent->text(), keyEvent->isAutoRepeat(),
                             keyEvent->count());
        QCoreApplication::sendEvent(list_, &navigation);
      }
      return true;
    }
    if (acceptSelection) {
      if (list_->currentItem() != nullptr) {
        accept();
      }
      return true;
    }
    if (key == Qt::Key_Escape) {
      reject();
      return true;
    }
  }
  return QDialog::eventFilter(watched, event);
}

void muffin::QuickOpenDialog::changeEvent(QEvent* event) {
  QDialog::changeEvent(event);
  if (event->type() == QEvent::LanguageChange) {
    retranslateUi();
  }
}

void muffin::QuickOpenDialog::showEvent(QShowEvent* event) {
  QDialog::showEvent(event);
  if (parentWidget()) {
    QWidget* hostWindow = parentWidget()->window();
    if (hostWindow && hostWindow->isVisible()) {
      const QRect hostRect = hostWindow->frameGeometry();
      int targetX = hostRect.left() + (hostRect.width() - width()) / 2;
      int targetY = hostRect.top() + qBound(44, hostRect.height() / 9, 96);
      if (QScreen* scr = hostWindow->screen() ? hostWindow->screen() : QGuiApplication::primaryScreen()) {
        const QRect avail = scr->availableGeometry();
        targetX = qBound(avail.left(), targetX, qMax(avail.left(), avail.right() - width() + 1));
        targetY = qBound(avail.top(), targetY, qMax(avail.top(), avail.bottom() - height() + 1));
      }
      const QPoint targetPos(targetX, targetY);
      if (smoothAnimationsEnabled_) {
        const QPoint startPos(targetX, qMax(0, targetY - 10));
        move(startPos);
        if (!entranceAnim_) {
          entranceAnim_ = new QPropertyAnimation(this, "pos", this);
          entranceAnim_->setDuration(130);
          entranceAnim_->setEasingCurve(QEasingCurve::OutCubic);
        }
        entranceAnim_->stop();
        entranceAnim_->setStartValue(startPos);
        entranceAnim_->setEndValue(targetPos);
        entranceAnim_->start();
      } else {
        move(targetPos);
      }
    }
  }
  filterEdit_->setFocus();
}

void muffin::QuickOpenDialog::mousePressEvent(QMouseEvent* event) {
  if (card_ && !card_->geometry().contains(event->pos())) {
    reject();
    return;
  }
  QDialog::mousePressEvent(event);
}

void muffin::QuickOpenDialog::applyFilter(const QString& text) {
  const QString selected = text == lastFilter_ ? selectedPath() : QString();
  lastFilter_ = text;
  if (auto* delegate = dynamic_cast<FileDelegate*>(list_->itemDelegate())) {
    delegate->setQuery(text);
  }
  list_->clear();
  const QString needle = text.trimmed();
  const QString absoluteQuery = QFileInfo(needle).isAbsolute() ? WorkspaceFileIndex::pathKey(needle) : QString();
  struct Ranked {
    QString path;
    int score;
  };
  QVector<Ranked> ranked;
  const QDir rootDirectory(root_);
  for (const auto& path : candidates_) {
    const QString relative = root_.isEmpty() ? path : rootDirectory.relativeFilePath(path);
    const int score = !absoluteQuery.isEmpty() && absoluteQuery == WorkspaceFileIndex::pathKey(path)
                          ? 100000
                          : PathMatcher::score(needle, relative);
    if (score >= 0)
      ranked.append({path, score});
  }
  std::stable_sort(ranked.begin(), ranked.end(), [](const Ranked& a, const Ranked& b) { return a.score > b.score; });
  const int shown = qMin<qsizetype>(ranked.size(), 200);
  int currentRow = 0;
  for (int i = 0; i < shown; ++i) {
    addPathItem(ranked[i].path);
    if (ranked[i].path == selected)
      currentRow = i;
  }
  if (shown)
    list_->setCurrentRow(currentRow);
  QString status = scanning_          ? tr("Scanning folder…")
                   : ranked.isEmpty() ? tr("No matching files")
                                      : tr("%1 matching files").arg(ranked.size());
  if (ranked.size() > shown)
    status += tr(" · Showing the first %1; type to narrow results").arg(shown);
  if (truncated_)
    status += tr(" · File limit reached; results are incomplete");
  if (unreadable_)
    status += tr(" · %1 unreadable folders skipped").arg(unreadable_);
  statusLabel_->setText(status);
}

void muffin::QuickOpenDialog::addPathItem(const QString& path) {
  auto* item = new QListWidgetItem(QFileInfo(path).fileName(), list_);
  item->setData(Qt::UserRole, path);
  QString parent =
      root_.isEmpty() ? QFileInfo(path).absolutePath() : QDir(root_).relativeFilePath(QFileInfo(path).absolutePath());
  if (parent == QLatin1String("."))
    parent.clear();
  item->setData(Qt::UserRole + 1, QDir::toNativeSeparators(parent));
  item->setData(Qt::AccessibleTextRole, item->text() + ' ' + item->data(Qt::UserRole + 1).toString());
  item->setToolTip(QDir::toNativeSeparators(path));
}

void muffin::QuickOpenDialog::setThemeDefinition(const ThemeDefinition& definition) {
  const auto& colors = definition.colors;
  auto palette = this->palette();
  palette.setColor(QPalette::Window, colors.canvas);
  palette.setColor(QPalette::WindowText, colors.chromeText);
  palette.setColor(QPalette::Base, colors.surface);
  palette.setColor(QPalette::Text, colors.chromeText);
  palette.setColor(QPalette::PlaceholderText, colors.chromeMuted);
  palette.setColor(QPalette::Highlight, colors.chromeSelection);
  palette.setColor(QPalette::HighlightedText, colors.chromeSelectionText);
  setPalette(palette);
  setStyleSheet(quickOpenStyleSheet(definition));
  // A stylesheet can resolve the view's palette independently of its parent.
  list_->setPalette(palette);
  if (auto* delegate = dynamic_cast<FileDelegate*>(list_->itemDelegate())) {
    delegate->setColors(colors.accent.isValid() ? colors.accent : colors.link, colors.hover);
  }
  if (auto* glyph = dynamic_cast<SearchGlyphWidget*>(searchIcon_)) {
    glyph->setInk(colors.chromeMuted);
  }
  if (shadow_) {
    shadow_->setColor(colors.isDark ? QColor(0, 0, 0, 145) : QColor(15, 23, 42, 48));
  }
}

void muffin::QuickOpenDialog::retranslateUi() {
  setWindowTitle(tr("Quick Open"));
  filterEdit_->setPlaceholderText(tr("Search file names or paths…"));
  scopeLabel_->setText(root_.isEmpty() ? tr("Open and recent files") : QDir::toNativeSeparators(root_));
  scopeLabel_->setToolTip(scopeLabel_->text());
  applyFilter(filterEdit_->text());
}
