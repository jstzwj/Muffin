#pragma once

#include "blocks/literal/LiteralBlockController.h"
#include "document/NodeId.h"
#include "edit/EditTransaction.h"
#include "editor/EditorContext.h"
#include "Export.h"

#include <QObject>

#include <functional>

namespace muffin {

class MUFFIN_UI_EXPORT CodeFenceController final : public QObject {
  Q_OBJECT

public:
  explicit CodeFenceController(QObject* parent = nullptr);

  void setContext(const EditorContext& ctx);

  NodeId currentCodeFenceId() const;
  bool isEditing() const;
  bool enterEditMode();
  bool exitEditMode();
  void rebindAfterSourceReplacement(NodeId blockId);

  bool insertText(QString text);
  // Plain Tab replaces a selected gap or inserts at the caret. Code and multiline selections indent by line.
  bool handleTab();
  // Shift+Tab removes up to one unit of leading spaces from the selected lines or the caret's line.
  bool dedentSelection();
  bool deleteBackward();
  bool deleteForward();
  bool deleteSelection();
  bool setLanguage(QString language);
  bool setLanguageFor(NodeId codeId, QString language);
  bool setContent(QString content);
  // Code Tools menu helpers: copy raw content and indent/dedent by line.
  QString currentContent() const;
  bool indentSelection();
  bool indentWholeBlock();
  bool dedentWholeBlock();
  bool hasPendingTrailingNewline() const;
  void clearPendingTrailingNewline();
  QString tabText() const;

signals:
  void codeCommandRejected(QString reason);

private:
  enum class IndentScope {
    Selection,       // the selected lines; requires a non-empty selection
    SelectionOrLine, // selected lines, or the caret's line when nothing is selected
    WholeBlock,      // every line in the block
  };
  bool setLanguageForCodeFence(NodeId requestedCodeId, QString language);
  // Apply one indentation unit at each in-scope line start.
  bool adjustIndent(bool indent, IndentScope scope);

  LiteralBlockController literal_;
  EditorContext ctx_;
};

} // namespace muffin
