#include "app/MacUpdate.h"

#import <AppKit/AppKit.h>
#import <Security/Security.h>

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QVersionNumber>
#include <stdio.h>
#include <unistd.h>

namespace {
bool runTool(const QString& program, const QStringList& arguments, int timeout, int input = -1) {
  QProcess tool;
  if (input >= 0) {
    tool.setChildProcessModifier([input, &tool] {
      if (dup2(input, STDIN_FILENO) < 0)
        tool.failChildProcessModifier("dup2", errno);
    });
  }
  tool.start(program, arguments);
  if (!tool.waitForFinished(timeout)) {
    tool.kill();
    tool.waitForFinished();
    return false;
  }
  return tool.exitStatus() == QProcess::NormalExit && tool.exitCode() == 0;
}

bool matchesBundle(const QString& path, const QString& version) {
  const auto file = path + QStringLiteral("/Contents/Info.plist");
  NSDictionary* info = [NSDictionary dictionaryWithContentsOfFile:file.toNSString()];
  return [info[@"CFBundleIdentifier"] isEqual:@"com.muffin-editor.Muffin"] &&
         [info[@"CFBundleExecutable"] isEqual:@"Muffin"] && [info[@"CFBundleVersion"] isEqual:version.toNSString()] &&
         [info[@"CFBundleShortVersionString"] isEqual:version.toNSString()];
}
} // namespace

bool muffin::MacUpdate::verifySignature(const QByteArray& payload, const QByteArray& signature,
                                        const QByteArray& publicKey) {
  // CNG's ECS1 blob and ANSI X9.63 encode the same two 32-byte big-endian coordinates.
  if (publicKey.size() != 72 || !publicKey.startsWith(QByteArray::fromHex("4543533120000000")))
    return false;
  const QByteArray point = QByteArray(1, '\x04') + publicKey.mid(8);
  NSDictionary* attributes = @{
    (__bridge id)kSecAttrKeyType : (__bridge id)kSecAttrKeyTypeECSECPrimeRandom,
    (__bridge id)kSecAttrKeyClass : (__bridge id)kSecAttrKeyClassPublic,
    (__bridge id)kSecAttrKeySizeInBits : @256
  };
  SecKeyRef key =
      SecKeyCreateWithData((__bridge CFDataRef)point.toNSData(), (__bridge CFDictionaryRef)attributes, nullptr);
  if (!key)
    return false;
  const bool valid =
      SecKeyVerifySignature(key, kSecKeyAlgorithmECDSASignatureMessageX962SHA256,
                            (__bridge CFDataRef)payload.toNSData(), (__bridge CFDataRef)signature.toNSData(), nullptr);
  CFRelease(key);
  return valid;
}

QString muffin::MacUpdate::installedBundle() {
  const QString executable = QFileInfo(QCoreApplication::applicationFilePath()).canonicalFilePath();
  const QString suffix = QStringLiteral("/Muffin.app/Contents/MacOS/Muffin");
  if (!executable.endsWith(suffix))
    return {};
  const auto directory = executable.chopped(suffix.size());
  if (directory != QStringLiteral("/Applications") &&
      directory != QDir::home().filePath(QStringLiteral("Applications")))
    return {};
  const auto bundle = directory + QStringLiteral("/Muffin.app");
  if (!QFileInfo(directory).isWritable() || !matchesBundle(bundle, QCoreApplication::applicationVersion()))
    return {};
  return bundle;
}

bool muffin::MacUpdate::anotherProcessRunning(const QString& bundle) {
  for (NSRunningApplication* app in
       [NSRunningApplication runningApplicationsWithBundleIdentifier:@"com.muffin-editor.Muffin"]) {
    if (app.processIdentifier != QCoreApplication::applicationPid() && !app.terminated &&
        [app.bundleURL.path isEqual:bundle.toNSString()])
      return true;
  }
  return false;
}

muffin::MacUpdate::MacUpdate(const QString& bundle)
    : bundle_(bundle), staging_(QFileInfo(bundle).dir().filePath(QStringLiteral(".Muffin-update-XXXXXX"))) {
}

std::shared_ptr<muffin::MacUpdate> muffin::MacUpdate::prepare(const QString& bundle, const QString& archive,
                                                              const UpdatePackage& package) {
  @autoreleasepool {
    const auto current = QCoreApplication::applicationVersion();
    if (bundle.isEmpty() || !matchesBundle(bundle, current) ||
        QVersionNumber::fromString(package.version) <= QVersionNumber::fromString(current))
      return {};
    auto update = std::shared_ptr<MacUpdate>(new MacUpdate(bundle));
    if (!update->staging_.isValid())
      return {};
    // Rehash on restart and pass the same open descriptor to tar, even if
    // the pathname is replaced while the user has a pending download.
    QFile input(archive);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!input.open(QIODevice::ReadOnly) || input.size() != package.size || !hash.addData(&input) ||
        hash.result() != package.sha256 || !input.seek(0))
      return {};
    const auto path = update->staging_.filePath(QStringLiteral("Muffin.app"));
    if (!runTool(QStringLiteral("/usr/bin/tar"),
                 {QStringLiteral("-xzf"), QStringLiteral("-"), QStringLiteral("-C"), update->staging_.path(),
                  QStringLiteral("./Muffin.app")},
                 120000, input.handle()) ||
        QFileInfo(path).isSymLink() || !matchesBundle(path, package.version) ||
        !runTool(QStringLiteral("/usr/bin/codesign"),
                 {QStringLiteral("--verify"), QStringLiteral("--deep"), QStringLiteral("--strict"), path}, 30000) ||
        !runTool(path + QStringLiteral("/Contents/MacOS/Muffin"), {QStringLiteral("--version")}, 15000))
      return {};
    return update;
  }
}

bool muffin::MacUpdate::installAndRelaunch() {
  const auto installed = QFile::encodeName(bundle_);
  const auto staged = QFile::encodeName(staging_.filePath(QStringLiteral("Muffin.app")));
  const auto exchange = [&] { return renamex_np(installed.constData(), staged.constData(), RENAME_SWAP) == 0; };
  const auto launch = [&](int result) {
    return QProcess::startDetached(bundle_ + QStringLiteral("/Contents/MacOS/Muffin"),
                                   {QStringLiteral("--update-result"), QString::number(result)});
  };
  if (!anotherProcessRunning(bundle_) && matchesBundle(bundle_, QCoreApplication::applicationVersion()) && exchange()) {
    if (launch(0))
      return true;
    // If rollback fails, keep the previous copy for recovery.
    if (!exchange()) {
      staging_.setAutoRemove(false);
      return false;
    }
  }
  return launch(1);
}
