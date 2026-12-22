#pragma once

#include "document/NodeId.h"
#include "Export.h"

#include <QColor>
#include <QObject>
#include <QStringList>

class QCompleter;
class QLineEdit;
class QWidget;

namespace muffin {

class BlockLayout;
struct CursorPosition;
class DocumentLayout;
struct HitTestResult;
class MarkdownDocument;
class RenderTheme;

class MUFFIN_UI_EXPORT CodeLanguageEditor : public QObject {
  Q_OBJECT

public:
  explicit CodeLanguageEditor(QWidget* viewport, QObject* parent = nullptr);

  void setSuggestions(QStringList languages);
  void setTheme(const RenderTheme& theme);
  void update(const CursorPosition& cursor, const HitTestResult& hit, const DocumentLayout* layout,
              const MarkdownDocument* doc, qreal scrollY, int viewportHeight);
  void forceHide();
  QRect visibleGeometry() const;

signals:
  void languageCommitted(NodeId codeId, QString language);

private:
  void ensureEditor();
  void applyTheme();
  void show(const BlockLayout& block, const MarkdownDocument& doc, qreal scrollY, int viewportHeight);

  struct ThemePalette {
    QColor editorBg{255, 255, 255, 238};
    QColor popupBg{255, 255, 255};
    QColor text{34, 34, 34};
    QColor border{215, 220, 226};
    QColor accent{47, 128, 237};
    QColor itemSelectedBg{241, 246, 255};
    QColor itemHoverBg{244, 246, 248};
    QColor editorSelectionText{255, 255, 255};
    QColor shadow{15, 23, 42, 35};
  };

  QWidget* viewport_;
  QLineEdit* editor_ = nullptr;
  QCompleter* completer_ = nullptr;
  QStringList suggestions_;
  ThemePalette palette_;
  NodeId nodeId_;
  bool updating_ = false;
};

} // namespace muffin
