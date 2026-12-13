#pragma once

#include "document/NodeId.h"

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

private:
  NodeId blockId_;
  QTimer feedback_;
  QColor background_;
  QColor foreground_;
};

} // namespace muffin
