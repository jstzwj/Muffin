#include "editor/EmojiCompleter.h"
#include "editor/OverlayAnimator.h"

#include "theme/ChromeStyleSheet.h"
#include "theme/RenderTheme.h"

#include <QFile>
#include <QGraphicsDropShadowEffect>
#include <QListView>
#include <QStringListModel>
#include <QTextStream>

namespace muffin {

namespace {

QColor blendEmojiColor(const QColor& from, const QColor& to, qreal amount) {
  if (!from.isValid())
    return to;
  if (!to.isValid())
    return from;
  const qreal t = qBound<qreal>(0.0, amount, 1.0);
  const qreal inv = 1.0 - t;
  return QColor::fromRgbF(from.redF() * inv + to.redF() * t, from.greenF() * inv + to.greenF() * t,
                          from.blueF() * inv + to.blueF() * t, 1.0);
}

} // namespace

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

void EmojiCompleter::setTheme(const RenderTheme& theme) {
  const QColor pageBg = theme.pageBackgroundColor().isValid() ? theme.pageBackgroundColor() : theme.backgroundColor();
  const QColor bg = pageBg.isValid() ? pageBg : QColor(Qt::white);
  const QColor text = theme.textColor().isValid() ? theme.textColor() : QColor(51, 51, 51);
  const bool isDark = bg.lightness() < 128;

  const QColor surface = isDark ? blendEmojiColor(bg, QColor(Qt::white), 0.07) : bg;
  QColor border = theme.codeBorderColor().isValid() ? theme.codeBorderColor() : blendEmojiColor(surface, text, 0.16);
  border.setAlpha(255);
  if (isDark)
    border = blendEmojiColor(surface, text, 0.22);

  const QColor accent = theme.linkColor().isValid() ? theme.linkColor() : QColor(47, 128, 237);
  palette_.background = surface;
  palette_.text = text;
  palette_.border = border;
  palette_.hover = blendEmojiColor(surface, text, isDark ? 0.08 : 0.05);
  palette_.selected = blendEmojiColor(surface, accent, isDark ? 0.28 : 0.14);
  palette_.shadow = isDark ? QColor(0, 0, 0, 115) : QColor(15, 23, 42, 35);
  applyTheme();
}

void EmojiCompleter::applyTheme() {
  if (!popup_) {
    return;
  }
  popup_->setStyleSheet(QStringLiteral("QListView#emojiPopup {"
                                       "  background:%1;"
                                       "  color:%2;"
                                       "  border:1px solid %3;"
                                       "  border-radius:6px;"
                                       "  padding:4px 0;"
                                       "  outline:0;"
                                       "  font-size:13px;"
                                       "}"
                                       "QListView#emojiPopup::item {"
                                       "  min-height:26px;"
                                       "  padding:3px 12px;"
                                       "}"
                                       "QListView#emojiPopup::item:hover {"
                                       "  background:%4;"
                                       "  color:%2;"
                                       "}"
                                       "QListView#emojiPopup::item:selected {"
                                       "  background:%5;"
                                       "  color:%2;"
                                       "}")
                            .arg(palette_.background.name(QColor::HexRgb), palette_.text.name(QColor::HexRgb),
                                 palette_.border.name(QColor::HexRgb), palette_.hover.name(QColor::HexRgb),
                                 palette_.selected.name(QColor::HexRgb)) +
                        scrollBarStyleSheet(palette_.background, palette_.text));
  if (auto* shadow = qobject_cast<QGraphicsDropShadowEffect*>(popup_->graphicsEffect())) {
    shadow->setColor(palette_.shadow);
  }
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
  auto* shadow = new QGraphicsDropShadowEffect(popup_);
  shadow->setBlurRadius(14.0);
  shadow->setOffset(0.0, 3.0);
  shadow->setColor(palette_.shadow);
  popup_->setGraphicsEffect(shadow);
  applyTheme();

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

  const bool wasVisible = popup_->isVisible();
  if (!placeAtCaret(caret)) {
    hide();
    return;
  }
  const QPoint targetPos = popup_->pos();
  if (!wasVisible) {
    popup_->show();
    popup_->raise();
    if (viewport_->property("muffinSmoothAnimations").toBool()) {
      animateOverlaySlideIn(popup_, targetPos, QPoint(0, 5), 110);
    }
  } else {
    popup_->raise();
  }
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
  stopOverlaySlide(popup_);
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
    stopOverlaySlide(popup_);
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
