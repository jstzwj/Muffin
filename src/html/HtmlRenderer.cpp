#include "html/HtmlRenderer.h"
#include "html/HtmlBoxBuilder.h"
#include "html/HtmlParser.h"
#include "html/HtmlStyleResolver.h"
#include "html/HtmlLayoutEngine.h"
#include "html/HtmlLayoutResult.h"
#include "render/ImageLoader.h"

#include "render/TextLayout.h"
#include <QDir>
#include <QFileInfo>
#include <QUrl>

#include <utility>

namespace muffin::html {
namespace {

QString resolvedImageSource(const QString& src, const QString& baseDirectory) {
  const QFileInfo info(src);
  if (info.isAbsolute()) {
    return info.absoluteFilePath();
  }

  const QUrl url(src);
  if (url.isLocalFile()) {
    return QFileInfo(url.toLocalFile()).absoluteFilePath();
  }
  if (url.isValid() && !url.scheme().isEmpty()) {
    return src;
  }

  if (!baseDirectory.isEmpty()) {
    return QFileInfo(QDir(baseDirectory).absoluteFilePath(src)).absoluteFilePath();
  }
  return src;
}

void resolveResourcePaths(HtmlBox& box, const QString& baseDirectory, QHash<QString, std::shared_ptr<void>>& images) {
  if (box.tag() == HtmlTag::Image && !box.src().isEmpty()) {
    const QString resolved = resolvedImageSource(box.src(), baseDirectory);
    if (resolved != box.src()) {
      box.setSrc(resolved);
    }
    images.insert(resolved, ImageLoader::instance().retain(resolved));
  }

  for (auto& child : box.children()) {
    resolveResourcePaths(*child, baseDirectory, images);
  }
}

} // namespace

HtmlRenderer::HtmlRenderer() = default;
HtmlRenderer::~HtmlRenderer() = default;

HtmlLayoutResult HtmlRenderer::render(const QString& html, qreal baseFontSize, qreal availableWidth,
                                      QString baseDirectory, const HtmlColorPalette& palette,
                                      QHash<QString, std::shared_ptr<void>>* documentImages) {
  HtmlLayoutResult result;
  result.setBaseDirectory(std::move(baseDirectory));

  if (html.trimmed().isEmpty()) {
    result.setError(QStringLiteral("Empty HTML content"));
    return result;
  }

  // 1. Parse HTML
  HtmlDocument document;
  if (!document.parse(html)) {
    result.setError(document.errorString());
    return result;
  }

  // 2. Build box tree from DOM
  HtmlBoxBuilder boxBuilder;
  auto root = boxBuilder.build(document);
  if (!root) {
    result.setError(QStringLiteral("Failed to build box tree"));
    return result;
  }
  QHash<QString, std::shared_ptr<void>> images;
  resolveResourcePaths(*root, result.baseDirectory(), images);
  if (documentImages) {
    // Keep downloads across reflow, but let local pixels go with the last HTML layout.
    for (auto it = images.cbegin(); it != images.cend(); ++it) {
      const auto scheme = QUrl(it.key()).scheme();
      if (scheme == QLatin1String("http") || scheme == QLatin1String("https"))
        documentImages->insert(it.key(), it.value());
    }
  }
  result.setImageResources(std::move(images));

  // 3. Resolve styles
  HtmlStyleResolver styleResolver;
  styleResolver.resolve(*root, baseFontSize, palette);
  int textOffset = 0;
  const auto indexText = [&](const auto& self, HtmlBox& box) -> void {
    box.plainTextStart = textOffset;
    if (!box.style().visible || box.style().display == HtmlDisplay::None)
      return;
    if (box.isTextRun())
      textOffset += box.text().size();
    else if (box.tag() == HtmlTag::Break)
      ++textOffset;
    else
      for (auto& child : box.children())
        self(self, *child);
  };
  indexText(indexText, *root);

  // 4. Run layout
  HtmlLayoutEngine layoutEngine;
  std::vector<std::unique_ptr<HtmlTextLayout>> textLayouts;
  layoutEngine.layout(*root, availableWidth, baseFontSize, textLayouts, palette);

  // 5. Compute total size
  const auto& geo = root->geometry();
  QSizeF totalSize(geo.width, geo.height);

  result.setRoot(std::move(root));
  result.setTextLayouts(std::move(textLayouts));
  result.setSize(totalSize);
  result.setPalette(palette);
  return result;
}

} // namespace muffin::html
