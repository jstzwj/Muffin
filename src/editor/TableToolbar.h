#pragma once

#include "document/MarkdownTypes.h"
#include "document/NodeId.h"
#include "Export.h"

#include <QColor>
#include <QObject>
#include <QPair>

class QToolButton;
class QWidget;
class QBoxLayout;

namespace muffin {

class BlockLayout;
struct HitTestResult;
class DocumentLayout;
class RenderTheme;

class MUFFIN_UI_EXPORT TableToolbar : public QObject {
  Q_OBJECT

public:
  explicit TableToolbar(QWidget* viewport, QObject* parent = nullptr);

  void update(const HitTestResult& hit, const DocumentLayout* layout, qreal scrollY, const QRect& viewportRect);
  void setTheme(const RenderTheme& theme);
  void forceHide();
  void retranslateUi();

signals:
  void columnAlignmentRequested(TableAlignment alignment);
  void moreActionsRequested(QPoint globalPos);
  void deleteRequested();
  void resizeRequested(int rows, int columns);

private:
  void ensureToolbar();
  void applyTheme();
  void show(const BlockLayout& table, qreal scrollY, const QRect& viewportRect);
  void showResizePopup();
  // Flip the toolbar between horizontal (above the table) and vertical (in the left margin), only
  // relaying out when the direction actually changes.
  void applyDirection(bool vertical);

  const BlockLayout* activeTableLayout(const HitTestResult& hit, const DocumentLayout* layout) const;
  QPair<int, int> activeTableSize(const BlockLayout* table) const;

  QWidget* viewport_;
  QWidget* toolbar_ = nullptr;
  QBoxLayout* toolbarLayout_ = nullptr;
  bool verticalToolbar_ = false; // tracks the toolbar's current box-layout direction
  QToolButton* resizeButton_ = nullptr;
  QToolButton* alignLeftButton_ = nullptr;
  QToolButton* alignCenterButton_ = nullptr;
  QToolButton* alignRightButton_ = nullptr;
  QToolButton* moreButton_ = nullptr;
  QToolButton* deleteButton_ = nullptr;
  QWidget* resizePopup_ = nullptr;
  struct ThemePalette {
    QColor surface{244, 246, 248, 248};
    QColor popupBg{255, 255, 255};
    QColor border{201, 208, 216};
    QColor ink{17, 24, 39};
    QColor mutedInk{17, 24, 39, 150};
    QColor accent{59, 130, 246};
    QColor hover{59, 130, 246, 36};
    QColor pressed{59, 130, 246, 60};
    QColor deleteHover{239, 68, 68, 32};
    QColor shadow{15, 23, 42, 30};
    bool isDark = false;
  };
  ThemePalette palette_;
  int cachedRows_ = 1;
  int cachedColumns_ = 1;
  bool updating_ = false;
};

} // namespace muffin
