#pragma once

#include <QColor>
#include <QPoint>
#include <QWidget>

#include "Export.h"

class QFrame;
class QLineEdit;
class QPushButton;
class QPropertyAnimation;
class QLabel;
class QCheckBox;

namespace muffin {

class RenderTheme;

class MUFFIN_UI_EXPORT FindBarWidget final : public QWidget {
  Q_OBJECT

public:
  explicit FindBarWidget(QWidget* parent = nullptr);

  void setTheme(const RenderTheme& theme);
  void setSmoothAnimationsEnabled(bool enabled);
  void showAt(const QPoint& targetPos);
  void setSearchText(const QString& text);
  QString searchText() const;
  bool regularExpressionEnabled() const;
  bool caseSensitiveEnabled() const;
  void setReplaceVisible(bool visible);
  void activateFind();
  void activateReplace();
  void setResultInfo(qsizetype current, qsizetype total);
  void setSearchBusy();
  void setErrorText(const QString& error);

signals:
  void searchParametersChanged();
  void findRequested(QString text, bool forward, bool regularExpression, bool caseSensitive);
  void findNextRequested();
  void findPreviousRequested();
  void replaceRequested(QString findText, QString replaceText, bool regularExpression, bool caseSensitive);
  void replaceAllRequested(QString findText, QString replaceText, bool regularExpression, bool caseSensitive);
  void closed();
  void layoutGeometryChanged();

protected:
  void keyPressEvent(QKeyEvent* event) override;
  void showEvent(QShowEvent* event) override;
  void hideEvent(QHideEvent* event) override;
  void changeEvent(QEvent* event) override;

private:
  void setupUi();
  void retranslateUi();
  void applyTheme();

  QFrame* card_ = nullptr;
  QLineEdit* findEdit_ = nullptr;
  QLineEdit* replaceEdit_ = nullptr;
  QPushButton* prevButton_ = nullptr;
  QPushButton* nextButton_ = nullptr;
  QPushButton* closeButton_ = nullptr;
  QPushButton* replaceButton_ = nullptr;
  QPushButton* replaceAllButton_ = nullptr;
  QLabel* resultLabel_ = nullptr;
  QCheckBox* regexCheck_ = nullptr;
  QCheckBox* caseCheck_ = nullptr;
  QWidget* replaceRow_ = nullptr;
  QPropertyAnimation* slideAnimation_ = nullptr;
  bool smoothAnimationsEnabled_ = false;
  bool hasError_ = false;

  struct ThemePalette {
    QColor cardBg{255, 255, 255};
    QColor inputBg{248, 250, 252};
    QColor text{31, 35, 40};
    QColor muted{101, 109, 118};
    QColor border{216, 222, 228};
    QColor accent{37, 99, 235};
    QColor accentText{255, 255, 255};
    QColor hover{31, 35, 40, 18};
    QColor pressed{31, 35, 40, 32};
    QColor error{220, 38, 38};
    QColor shadow{15, 23, 42, 42};
    bool isDark = false;
  };
  ThemePalette palette_;
};

} // namespace muffin
