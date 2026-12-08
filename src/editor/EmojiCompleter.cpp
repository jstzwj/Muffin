#include "editor/EmojiCompleter.h"

#include <QFile>
#include <QGraphicsDropShadowEffect>
#include <QListView>
#include <QStringListModel>
#include <QTextStream>

namespace muffin {

QVector<EmojiEntry> BundledEmojiProvider::matches(const QString& prefix, int max) const {
  load();
  QVector<EmojiEntry> hits;
  for (const EmojiEntry& entry : entries_) {
    if (entry.shortcode.contains(prefix, Qt::CaseInsensitive)) {
      hits.append(entry);
    }
  }
  // Shorter shortcodes first (":smile:" before ":smiley_cat:"), then alphabetical, so the most
  // common emojis surface at the top of the popup.
  std::sort(hits.begin(), hits.end(), [](const EmojiEntry& a, const EmojiEntry& b) {
    if (a.shortcode.size() != b.shortcode.size()) {
      return a.shortcode.size() < b.shortcode.size();
    }
    return a.shortcode.compare(b.shortcode, Qt::CaseInsensitive) < 0;
  });
  if (hits.size() > max) {
    hits.resize(max);
  }
  return hits;
}

void BundledEmojiProvider::load() const {
  if (loaded_) {
    return;
  }
  loaded_ = true;
  QFile file(QStringLiteral(":/emoji/emoji.txt"));
  if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
    return;
  }
  QTextStream in(&file);
  in.setGenerateByteOrderMark(false);
  QString line;
  while (in.readLineInto(&line)) {
    const qsizetype tab = line.indexOf(QLatin1Char('\t'));
    if (tab <= 0 || tab + 1 >= line.size()) {
      continue;
    }
    EmojiEntry entry;
    entry.shortcode = line.left(tab).trimmed();
    entry.glyph = line.mid(tab + 1).trimmed();
    if (!entry.shortcode.isEmpty() && !entry.glyph.isEmpty()) {
      entries_.append(entry);
    }
  }
}

EmojiCompleter::EmojiCompleter(QWidget* viewport, const EmojiProvider* provider, QObject* parent)
    : QObject(parent), viewport_(viewport), provider_(provider) {
}

EmojiCompleter::~EmojiCompleter() {
  delete popup_.data();
}

void EmojiCompleter::ensurePopup() {
  if (popup_) {
    return;
  }
  popup_ = new QListView(viewport_);
  popup_->setObjectName(QStringLiteral("emojiPopup"));
  popup_->setUniformItemSizes(true);
  popup_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  popup_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  popup_->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
  popup_->setFocusPolicy(Qt::NoFocus);
  popup_->setStyleSheet(QStringLiteral("QListView#emojiPopup {"
                                       "  background:#ffffff;"
                                       "  color:#333333;"
                                       "  border:1px solid #e1e4e8;"
                                       "  border-radius:6px;"
                                       "  padding:4px 0;"
                                       "  outline:0;"
                                       "  font-size:13px;"
                                       "}"
                                       "QListView#emojiPopup::item {"
                                       "  min-height:26px;"
                                       "  padding:3px 12px;"
                                       "}"
                                       "QListView#emojiPopup::item:selected {"
                                       "  background:#f1f6ff;"
                                       "  color:#111111;"
                                       "}"));
  auto* shadow = new QGraphicsDropShadowEffect(popup_);
  shadow->setBlurRadius(14.0);
  shadow->setOffset(0.0, 3.0);
  shadow->setColor(QColor(15, 23, 42, 35));
  popup_->setGraphicsEffect(shadow);

  model_ = new QStringListModel(popup_);
  popup_->setModel(model_);
  popup_->hide();
}

void EmojiCompleter::present(const QString& prefix, const QRect& caret) {
  if (!provider_ || !viewport_) {
    hide();
    return;
  }
  ensurePopup();

  entries_ = provider_->matches(prefix, 50);
  if (entries_.isEmpty()) {
    hide();
    return;
  }

  QStringList labels;
  labels.reserve(entries_.size());
  for (const EmojiEntry& entry : entries_) {
    labels.push_back(QStringLiteral("%1    :%2:").arg(entry.glyph, entry.shortcode));
  }
  model_->setStringList(labels);
  popup_->setCurrentIndex(model_->index(0));

  if (!placeAtCaret(caret)) {
    hide();
    return;
  }
  popup_->show();
  popup_->raise();
}

bool EmojiCompleter::placeAtCaret(const QRect& caret) {
  const QRect bounds = viewport_->rect();
  if (!bounds.intersects(caret))
    return false;

  constexpr int gap = 4;
  constexpr int rowHeight = 26 + 6;
  constexpr int padding = 8;
  const int desiredHeight = qMin(entries_.size(), 8) * rowHeight + padding;
  const int belowY = caret.bottom() + 1 + gap;
  const int below = bounds.height() - belowY;
  const int above = caret.top() - gap;
  const bool placeBelow = below >= desiredHeight || below >= above;
  const int height = qMin(desiredHeight, placeBelow ? below : above);
  if (height < rowHeight + padding)
    return false;

  const int width = qMin(240, bounds.width());
  const int x = qBound(0, caret.left(), bounds.width() - width);
  const int y = placeBelow ? belowY : above - height;
  popup_->setGeometry(x, y, width, height);
  return true;
}

void EmojiCompleter::reposition(const QRect& caret) {
  if (isVisible() && !placeAtCaret(caret))
    hide();
}

bool EmojiCompleter::isVisible() const {
  return popup_ && popup_->isVisible();
}

void EmojiCompleter::hide() {
  if (popup_) {
    popup_->hide();
  }
}

void EmojiCompleter::moveSelection(int delta) {
  if (!popup_ || !popup_->isVisible() || !model_) {
    return;
  }
  int row = popup_->currentIndex().row();
  if (row < 0) {
    row = 0;
  }
  row = qBound(0, row + delta, model_->rowCount() - 1);
  popup_->setCurrentIndex(model_->index(row));
}

void EmojiCompleter::acceptCurrent() {
  if (!popup_ || !popup_->isVisible() || !model_) {
    return;
  }
  int row = popup_->currentIndex().row();
  if (row < 0) {
    row = 0;
  }
  if (row < entries_.size()) {
    emit accepted(entries_.at(row).glyph);
  }
  hide();
}

} // namespace muffin
