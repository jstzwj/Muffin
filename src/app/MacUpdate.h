#pragma once

#include "app/UpdatePackage.h"
#include <QTemporaryDir>
#include <memory>

namespace muffin {

// Stage only the .app from the signed archive, on the installation volume.
class MacUpdate {
public:
  static bool verifySignature(const QByteArray& payload, const QByteArray& signature, const QByteArray& publicKey);
  static QString installedBundle();
  static bool anotherProcessRunning(const QString& bundle);
  static std::shared_ptr<MacUpdate> prepare(const QString& bundle, const QString& archive,
                                            const UpdatePackage& package);
  bool installAndRelaunch();

private:
  explicit MacUpdate(const QString& bundle);
  QString bundle_;
  QTemporaryDir staging_;
};
} // namespace muffin
