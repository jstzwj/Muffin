#pragma once

#include "app/UpdatePackage.h"
#include <QCryptographicHash>
#include <QFile>
#include <QList>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QTemporaryDir>
#include <memory>
#include <functional>

class QDialog;
class QLabel;
class QPushButton;
class QProgressBar;
class QNetworkReply;
class QWidget;

namespace muffin {

class MainWindow;
class MacUpdate;

// Signed downloads, save prompts and session restoration are shared by the
// Windows installer handoff and macOS bundle exchange.
class AppUpdater final : public QObject {
  Q_OBJECT
  friend struct AppUpdaterTestAccess;

public:
  enum class State { Available, Downloading, Ready, Preparing, Installing, Exiting, Failed };
  static AppUpdater& instance();
  static bool canInstall(const std::optional<UpdateRelease>& release);
  static bool installedCopy();
  static bool anotherProcessRunning();
  static MainWindow* restoreAfterUpdate();
  bool restartPending() const {
    return state_ == State::Preparing || state_ == State::Installing || state_ == State::Exiting;
  }
  void interruptRestart();
  void showUpdate(const UpdateRelease& release, QWidget* parent = nullptr);
  bool showExisting();
#ifdef Q_OS_MACOS
  bool finishMacUpdate();
#endif

signals:
  void preparingRestart();

private:
  AppUpdater();
  ~AppUpdater() override;
  void refresh();
  void download();
  void downloadInstaller();
  void cancel();
  void fail(const QString& message);
  void failRestart(const QString& message);
  void restart();
  bool prepareSession(QList<QPointer<MainWindow>>& windows);
  void exitForUpdate(const QList<QPointer<MainWindow>>& windows);
  void awaitInstaller(const QString& ready, const QList<QPointer<MainWindow>>& windows,
                      std::shared_ptr<void> packageLock);
  void get(const QUrl& url, qint64 limit, const std::function<void(const QByteArray&)>& completed,
           bool allowFallback = true);
  QNetworkAccessManager network_;
  QPointer<QNetworkReply> reply_;
  UpdateRelease release_;
  std::optional<UpdatePackage> package_;
  std::unique_ptr<QTemporaryDir> staging_;
#ifdef Q_OS_MACOS
  std::shared_ptr<MacUpdate> pendingMacUpdate_;
#endif
  std::unique_ptr<QFile> file_;
  QCryptographicHash hash_{QCryptographicHash::Sha256};
  qint64 written_ = 0;
  State state_ = State::Available;
  bool restartInterrupted_ = false;
  QString error_;
  QPointer<QDialog> dialog_;
  QLabel* label_ = nullptr;
  QProgressBar* progress_ = nullptr;
  QPushButton* primary_ = nullptr;
  QPushButton* cancel_ = nullptr;
};
} // namespace muffin
