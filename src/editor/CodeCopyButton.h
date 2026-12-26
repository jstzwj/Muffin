#pragma once

#include "document/NodeId.h"

#include <QElapsedTimer>
#include <QTimer>
#include <QToolButton>

namespace muffin {

class RenderTheme;

// One viewport overlay per editor. No block layout or document pointers survive a reflow.
class CodeCopyButton final : public QToolButton {
public:
  explicit CodeCopyButton(QWidget* viewport);
  void showFor(NodeId block, const QRect& bounds, const QRect& languageEditor, const RenderTheme& theme);
  NodeId blockId() const { return blockId_; }
  void showCopied();

protected:
  void paintEvent(QPaintEvent*) override;
  void hideEvent(QHideEvent* event) override;
  void enterEvent(QEnterEvent* event) override;
  void leaveEvent(QEvent* event) override;

private:
  void startAnim();
  void onAnimTick();

  NodeId blockId_;
  QTimer feedback_;
  QTimer animTimer_;
  QElapsedTimer animClock_;
  QElapsedTimer copyClock_;
  qreal hoverProgress_ = 0.0;
  qreal hoverTarget_ = 0.0;
  qreal checkProgress_ = 1.0;
  bool animatingCheck_ = false;
  QColor background_;
  QColor foreground_;
};

} // namespace muffin
