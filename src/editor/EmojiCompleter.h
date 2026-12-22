#pragma once

#include "editor/EmojiProvider.h"
#include "Export.h"

#include <QColor>
#include <QObject>
#include <QPointer>
#include <QRect>
#include <QString>
#include <QVector>

class QListView;
class QStringListModel;
class QWidget;

namespace muffin {

class RenderTheme;

// GitHub-style ":shortcode:" emoji completion popup. A floating list positioned at the caret that
// filters the provider's dataset by the shortcode prefix typed so far. Keyboard navigation
// (Up/Down/Enter/Tab/Esc) is driven by InputController::handleKeyPress while the popup is visible.
//
// The controller (InputController) owns the trigger state — the source offset of the leading ':' —
// so this widget is purely presentational: it shows filtered candidates and emits `accepted` with
// the chosen glyph when the user picks one.
class MUFFIN_UI_EXPORT EmojiCompleter : public QObject {
  Q_OBJECT

public:
  EmojiCompleter(QWidget* viewport, const EmojiProvider* provider, QObject* parent = nullptr);
  ~EmojiCompleter() override;

  // The caret rectangle and popup both use viewport coordinates.
  void setTheme(const RenderTheme& theme);
  void present(const QString& prefix, const QRect& caret);
  void reposition(const QRect& caret);
  bool isVisible() const;
  void hide();
  void moveSelection(int delta);
  void acceptCurrent();

signals:
  void accepted(QString glyph);

private:
  void ensurePopup();
  void applyTheme();
  bool placeAtCaret(const QRect& caret);

  struct ThemePalette {
    QColor background{255, 255, 255};
    QColor text{51, 51, 51};
    QColor border{225, 228, 232};
    QColor hover{244, 246, 248};
    QColor selected{241, 246, 255};
    QColor shadow{15, 23, 42, 35};
  };

  QPointer<QWidget> viewport_;
  const EmojiProvider* provider_;
  QPointer<QListView> popup_;
  QStringListModel* model_ = nullptr;
  QVector<EmojiEntry> entries_; // parallel to model rows
  ThemePalette palette_;
};

} // namespace muffin
