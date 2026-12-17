#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <QUrl>
#include <optional>

namespace muffin {

enum class UpdateTarget { Windows, MacOS, ReleasePage };

struct UpdateRelease {
  QString version;
  QUrl page;
  QUrl installer;
  QUrl manifest;
  qint64 size = 0;
  UpdateTarget target = UpdateTarget::Windows;
};

struct UpdatePackage {
  QString version;
  QString architecture;
  QString fileName;
  qint64 size = 0;
  QByteArray sha256;

  static QString architectureName();
  static QUrl githubFallbackUrl(const QUrl& url);
  static std::optional<UpdateRelease> release(const QJsonObject& json, const QString& architecture,
                                              UpdateTarget target = UpdateTarget::Windows);
  // Verify the exact signed bytes before interpreting any installation metadata.
  static std::optional<UpdatePackage> verify(const QByteArray& envelope, const UpdateRelease& release,
                                             const QString& architecture, const QByteArray& publicKey = {});
  static QByteArray trustedPublicKey();
};

} // namespace muffin
