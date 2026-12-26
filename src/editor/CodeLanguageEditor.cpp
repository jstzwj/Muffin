#include "editor/CodeLanguageEditor.h"
#include "editor/OverlayAnimator.h"

#include "document/MarkdownDocument.h"
#include "document/MarkdownNode.h"
#include "editor/CursorPosition.h"
#include "render/BlockLayout.h"
#include "render/DocumentLayout.h"
#include "theme/ChromeStyleSheet.h"
#include "theme/RenderTheme.h"

#include <QCompleter>
#include <QGraphicsDropShadowEffect>
#include <QLineEdit>
#include <QListView>
#include <QStringListModel>

namespace muffin {

namespace {

QColor blendCodeColor(const QColor& from, const QColor& to, qreal amount) {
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

CodeLanguageEditor::CodeLanguageEditor(QWidget* viewport, QObject* parent) : QObject(parent), viewport_(viewport) {
}

void CodeLanguageEditor::setTheme(const RenderTheme& theme) {
  const QColor pageBg = theme.pageBackgroundColor().isValid() ? theme.pageBackgroundColor() : theme.backgroundColor();
  const QColor bg = pageBg.isValid() ? pageBg : QColor(Qt::white);
  const QColor text = theme.textColor().isValid() ? theme.textColor() : QColor(34, 34, 34);
  const bool isDark = bg.lightness() < 128;

  const QColor popupBg = isDark ? blendCodeColor(bg, QColor(Qt::white), 0.07) : bg;
  QColor editorBg = theme.codeBlockBackgroundColor().isValid()
                        ? blendCodeColor(theme.codeBlockBackgroundColor(), popupBg, 0.55)
                        : popupBg;
  editorBg.setAlpha(isDark ? 240 : 238);

  QColor border = theme.codeBorderColor().isValid() ? theme.codeBorderColor() : blendCodeColor(popupBg, text, 0.18);
  border.setAlpha(255);
  if (isDark)
    border = blendCodeColor(popupBg, text, 0.22);

  const QColor accent = theme.linkColor().isValid() ? theme.linkColor() : QColor(47, 128, 237);
  palette_.editorBg = editorBg;
  palette_.popupBg = popupBg;
  palette_.text = text;
  palette_.border = border;
  palette_.accent = accent;
  palette_.itemSelectedBg = blendCodeColor(popupBg, accent, isDark ? 0.28 : 0.14);
  palette_.itemHoverBg = blendCodeColor(popupBg, text, isDark ? 0.08 : 0.05);
  palette_.editorSelectionText = accent.lightness() < 140 ? QColor(Qt::white) : QColor(17, 24, 39);
  palette_.shadow = isDark ? QColor(0, 0, 0, 115) : QColor(15, 23, 42, 35);
  applyTheme();
}

void CodeLanguageEditor::applyTheme() {
  if (!editor_) {
    return;
  }
  editor_->setStyleSheet(QStringLiteral("QLineEdit#codeLanguageEditor {"
                                        "  background:%1;"
                                        "  color:%2;"
                                        "  border:1px solid %3;"
                                        "  border-radius:5px;"
                                        "  padding:2px 8px;"
                                        "  selection-background-color:%4;"
                                        "  selection-color:%5;"
                                        "  font-size:12px;"
                                        "}"
                                        "QLineEdit#codeLanguageEditor:focus {"
                                        "  border-color:%4;"
                                        "}")
                             .arg(palette_.editorBg.name(QColor::HexArgb), palette_.text.name(QColor::HexRgb),
                                  palette_.border.name(QColor::HexRgb), palette_.accent.name(QColor::HexRgb),
                                  palette_.editorSelectionText.name(QColor::HexRgb)));
  if (auto* shadow = qobject_cast<QGraphicsDropShadowEffect*>(editor_->graphicsEffect())) {
    shadow->setColor(palette_.shadow);
  }
  if (completer_ && completer_->popup()) {
    auto* popup = completer_->popup();
    popup->setStyleSheet(QStringLiteral("QListView#codeLanguagePopup {"
                                        "  background:%1;"
                                        "  color:%2;"
                                        "  border:1px solid %3;"
                                        "  border-radius:6px;"
                                        "  padding:4px 0;"
                                        "  outline:0;"
                                        "  font-size:13px;"
                                        "}"
                                        "QListView#codeLanguagePopup::item {"
                                        "  min-height:28px;"
                                        "  padding:4px 12px;"
                                        "}"
                                        "QListView#codeLanguagePopup::item:hover {"
                                        "  background:%4;"
                                        "  color:%2;"
                                        "}"
                                        "QListView#codeLanguagePopup::item:selected {"
                                        "  background:%5;"
                                        "  color:%2;"
                                        "}")
                             .arg(palette_.popupBg.name(QColor::HexRgb), palette_.text.name(QColor::HexRgb),
                                  palette_.border.name(QColor::HexRgb), palette_.itemHoverBg.name(QColor::HexRgb),
                                  palette_.itemSelectedBg.name(QColor::HexRgb)) +
                         scrollBarStyleSheet(palette_.popupBg, palette_.text));
  }
}

void CodeLanguageEditor::setSuggestions(QStringList languages) {
  languages.removeDuplicates();
  languages.sort(Qt::CaseInsensitive);
  suggestions_ = std::move(languages);
  if (completer_) {
    completer_->setModel(new QStringListModel(suggestions_, completer_));
  }
}

void CodeLanguageEditor::update(const CursorPosition& cursor, const HitTestResult& hit, const DocumentLayout* layout,
                                const MarkdownDocument* doc, qreal scrollY, int viewportHeight) {
  if (updating_) {
    return;
  }

  if (!layout || !doc || !cursor.isValid() || cursor.blockId != hit.blockId || hit.zone != HitTestResult::Zone::Code) {
    forceHide();
    return;
  }

  const BlockLayout* block = layout->blockIfPromoted(cursor.blockId);
  if (!block || block->type() != BlockType::CodeFence) {
    forceHide();
    return;
  }
  show(*block, *doc, scrollY, viewportHeight);
}

QRect CodeLanguageEditor::visibleGeometry() const {
  return editor_ && editor_->isVisible() ? editor_->geometry() : QRect{};
}

void CodeLanguageEditor::forceHide() {
  nodeId_ = {};
  if (editor_) {
    editor_->hide();
  }
}

void CodeLanguageEditor::ensureEditor() {
  if (editor_) {
    return;
  }

  editor_ = new QLineEdit(viewport_);
  editor_->setObjectName(QStringLiteral("codeLanguageEditor"));
  editor_->setPlaceholderText(QStringLiteral("text"));
  editor_->setClearButtonEnabled(false);
  editor_->setFrame(false);
  editor_->setFixedWidth(116);
  editor_->hide();
  auto* shadow = new QGraphicsDropShadowEffect(editor_);
  shadow->setBlurRadius(14.0);
  shadow->setOffset(0.0, 3.0);
  shadow->setColor(palette_.shadow);
  editor_->setGraphicsEffect(shadow);

  completer_ = new QCompleter(suggestions_, editor_);
  completer_->setCaseSensitivity(Qt::CaseInsensitive);
  completer_->setFilterMode(Qt::MatchContains);
  completer_->setCompletionMode(QCompleter::PopupCompletion);
  auto* popup = new QListView(editor_);
  popup->setObjectName(QStringLiteral("codeLanguagePopup"));
  popup->setUniformItemSizes(true);
  popup->setAlternatingRowColors(false);
  popup->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  popup->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
  completer_->setPopup(popup);
  editor_->setCompleter(completer_);
  applyTheme();

  connect(editor_, &QLineEdit::editingFinished, this, [this] {
    if (updating_ || !editor_ || !editor_->isVisible() || !nodeId_.isValid()) {
      return;
    }
    QString language = editor_->text().trimmed();
    if (language == QStringLiteral("text")) {
      language.clear();
    }
    emit languageCommitted(nodeId_, language);
  });
  connect(editor_, &QLineEdit::returnPressed, this, [this] {
    if (updating_ || !editor_ || !editor_->isVisible() || !nodeId_.isValid()) {
      return;
    }
    QString language = editor_->text().trimmed();
    if (language == QStringLiteral("text")) {
      language.clear();
    }
    emit languageCommitted(nodeId_, language);
  });
  connect(editor_, &QLineEdit::textEdited, this, [this] {
    if (completer_) {
      QRect rect = editor_->rect();
      rect.setWidth(140);
      completer_->complete(rect);
    }
  });
}

void CodeLanguageEditor::show(const BlockLayout& block, const MarkdownDocument& doc, qreal scrollY,
                              int viewportHeight) {
  ensureEditor();
  if (!editor_) {
    return;
  }

  const MarkdownNode* node = doc.node(block.nodeId());
  if (!node || node->type() != BlockType::CodeFence) {
    forceHide();
    return;
  }

  updating_ = true;
  nodeId_ = block.nodeId();
  if (!editor_->hasFocus()) {
    const QString language = node->codeLanguage().isEmpty() ? QStringLiteral("text") : node->codeLanguage();
    if (editor_->text() != language) {
      editor_->setText(language);
    }
    editor_->deselect();
    editor_->setCursorPosition(editor_->text().size());
  }

  const QRectF blockRect = block.rect().translated(0, -scrollY);
  editor_->resize(116, 26);
  const int margin = 10;
  const int x = qRound(blockRect.right()) - editor_->width() - margin;
  int y = qRound(blockRect.bottom()) - editor_->height() / 2;
  if (y + editor_->height() + margin > viewportHeight) {
    y = qRound(blockRect.bottom()) - editor_->height() - margin;
  }
  const QPoint targetPos(qMax(0, x), qMax(0, y));
  const bool wasVisible = editor_->isVisible();
  if (!wasVisible) {
    editor_->show();
    editor_->raise();
    if (viewport_ && viewport_->property("muffinSmoothAnimations").toBool()) {
      animateOverlaySlideIn(editor_, targetPos, QPoint(0, 4), 115);
    } else {
      editor_->move(targetPos);
    }
  } else {
    stopOverlaySlide(editor_);
    editor_->move(targetPos);
    editor_->raise();
  }
  updating_ = false;
}

} // namespace muffin
