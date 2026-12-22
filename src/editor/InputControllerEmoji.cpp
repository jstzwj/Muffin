#include "editor/InputController.h"

#include "blocks/table/TableController.h"
#include "document/DocumentSession.h"
#include "edit/EditTransaction.h"
#include "editor/BrushQueue.h"
#include "editor/EditorView.h"
#include "editor/EmojiCompleter.h"
#include "editor/EmojiProvider.h"
#include "editor/SelectionController.h"

#include <QGuiApplication>
#include <QRectF>
#include <QSettings>
#include <QString>

namespace muffin {

void InputController::setEmojiProvider(const EmojiProvider* provider) {
  hideEmojiPopup();
  if (emojiProvider_ != provider) {
    delete emojiCompleter_;
    emojiCompleter_ = nullptr;
  }
  emojiProvider_ = provider;
}

EmojiCompleter* InputController::ensureEmojiCompleter() {
  if (emojiCompleter_ || !emojiProvider_ || !ctx_.view) {
    return emojiCompleter_;
  }
  emojiCompleter_ = new EmojiCompleter(ctx_.view->viewport(), emojiProvider_, this);
  emojiCompleter_->setTheme(ctx_.view->theme());
  connect(ctx_.view, &EditorView::themeChanged, emojiCompleter_, &EmojiCompleter::setTheme);
  connect(emojiCompleter_, &EmojiCompleter::accepted, this, [this](const QString& glyph) { insertEmoji(glyph); });
  connect(qGuiApp, &QGuiApplication::applicationStateChanged, emojiCompleter_, [this](Qt::ApplicationState state) {
    if (state != Qt::ApplicationActive)
      hideEmojiPopup();
  });
  return emojiCompleter_;
}

QRect InputController::emojiCaretInViewport() const {
  const auto* view = ctx_.view;
  if (!view || !ctx_.selection || !view->hasFocus() || !view->isActiveWindow() || !view->isVisible() ||
      view->isLayoutPending() || view->editingLocked())
    return {};
  const auto cursor = ctx_.selection->cursorPosition();
  const auto& hit = view->cursorHit();
  if (hit.blockId != cursor.blockId || hit.sourceOffset != cursor.text.sourceOffset || hit.cursorRect.isEmpty())
    return {};

  // The selection records the source position. The view resolves the painted rectangle,
  // including layout changes and scrolling that happen after the selection was set.
  const QRectF caret = view->effectiveCursorRect();
  return QRectF(view->mapDocumentToViewport(caret.topLeft()), caret.size()).toAlignedRect();
}

void InputController::repositionEmojiPopup() {
  if (emojiCompleter_ && emojiCompleter_->isVisible())
    emojiCompleter_->reposition(emojiCaretInViewport());
}

void InputController::hideEmojiPopup() {
  emojiColonStart_ = -1;
  if (emojiCompleter_) {
    emojiCompleter_->hide();
  }
}

// Re-scan the line up to the caret for a ":shortcode" trigger and show/hide the popup accordingly.
// State is derived from the document source on every keystroke (no fragile accumulated buffer).
void InputController::maybeUpdateEmojiPopup() {
  if (!emojiProvider_ || !ctx_.hasSession() || !ctx_.selection || !ctx_.view) {
    return;
  }
  if (!QSettings().value(QStringLiteral("editor/emojiAutocomplete"), true).toBool() || hasActiveLiteralEditor() ||
      (tableController_ && tableController_->currentCell().isValid())) {
    hideEmojiPopup();
    return;
  }
  const CursorPosition cursor = ctx_.selection->cursorPosition();
  const qsizetype caret = cursor.text.sourceOffset;
  const PieceTable& markdown = ctx_.session->markdownText();
  if (!cursor.isValid() || caret < 0 || caret > markdown.size()) {
    hideEmojiPopup();
    return;
  }
  qsizetype lineStart = caret;
  while (lineStart > 0 && markdown.at(lineStart - 1) != QLatin1Char('\n')) {
    --lineStart;
  }
  qsizetype colon = -1;
  for (qsizetype i = caret - 1; i >= lineStart; --i) {
    if (markdown.at(i) == QLatin1Char(':')) {
      colon = i;
      break;
    }
  }
  if (colon < 0) {
    hideEmojiPopup();
    return;
  }
  const QString code = markdown.mid(colon + 1, caret - colon - 1);
  // A valid partial shortcode is non-empty and only [A-Za-z0-9_+-]; anything else (a space, the
  // closing ':', etc.) breaks the trigger.
  if (code.isEmpty()) {
    hideEmojiPopup();
    return;
  }
  for (const QChar c : code) {
    const ushort u = c.unicode();
    const bool ok =
        (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || (u >= '0' && u <= '9') || u == '_' || u == '+' || u == '-';
    if (!ok) {
      hideEmojiPopup();
      return;
    }
  }

  QRect anchor = emojiCaretInViewport();
  // An edit that changed the block structure may still have a queued layout refresh.
  if (anchor.isEmpty() && ctx_.brushQueue && ctx_.view->hasFocus() && !ctx_.view->isLayoutPending()) {
    ctx_.brushQueue->flush();
    anchor = emojiCaretInViewport();
  }
  if (anchor.isEmpty()) {
    hideEmojiPopup();
    return;
  }
  EmojiCompleter* completer = ensureEmojiCompleter();
  completer->setTheme(ctx_.view->theme());
  completer->present(code, anchor);
  emojiColonStart_ = completer->isVisible() ? colon : -1;
}

void InputController::insertEmoji(const QString& glyph) {
  if (emojiColonStart_ < 0 || !ctx_.hasSession()) {
    return;
  }
  const qsizetype caret = ctx_.selection ? ctx_.selection->cursorPosition().text.sourceOffset : -1;
  if (caret < emojiColonStart_) {
    return;
  }
  // Defensive re-validation (same trigger rules as maybeUpdateEmojiPopup): the popup can
  // outlive its trigger when the caret moves through a path that neither refreshes nor
  // hides it — replacing [colon, caret) then deleted arbitrary text in between. Bail
  // unless the span is still exactly ':' followed by shortcode characters.
  const PieceTable& markdown = ctx_.session->markdownText();
  if (emojiColonStart_ >= markdown.size() || caret > markdown.size() ||
      markdown.at(emojiColonStart_) != QLatin1Char(':')) {
    hideEmojiPopup();
    return;
  }
  for (qsizetype i = emojiColonStart_ + 1; i < caret; ++i) {
    const ushort u = markdown.at(i).unicode();
    const bool ok =
        (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || (u >= '0' && u <= '9') || u == '_' || u == '+' || u == '-';
    if (!ok) {
      hideEmojiPopup();
      return;
    }
  }
  const qsizetype removedLength = caret - emojiColonStart_;
  applyLocalEdit(EditTransaction::Kind::InsertText, QStringLiteral("Insert Emoji"), emojiColonStart_, removedLength,
                 glyph, CursorPosition(), emojiColonStart_ + glyph.size(), {}, false, false);
  emojiColonStart_ = -1;
}

} // namespace muffin
