#include "app/MacUpdate.h"
#include "../TestUtils.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>

namespace {
using namespace muffin;

void signedCatalog() {
  const QString stem = QStringLiteral("Muffin-v9.8.7-macos-arm64");
  const auto asset = [&](const QString& suffix) {
    return QJsonObject{
        {"name", stem + suffix},
        {"size", 1024},
        {"browser_download_url", "https://cnb.cool/jstzwj/Muffin/-/releases/download/v9.8.7/" + stem + suffix}};
  };
  QJsonObject json{{"tag_name", "v9.8.7"},
                   {"html_url", "https://cnb.cool/jstzwj/Muffin/-/releases/tag/v9.8.7"},
                   {"assets", QJsonArray{asset(".tar.gz"), asset(".update.json")}}};
  const auto release = UpdatePackage::release(json, "arm64", UpdateTarget::MacOS);
  require(release && release->target == UpdateTarget::MacOS && release->size == 1024 &&
              UpdatePackage::githubFallbackUrl(release->installer).toString() ==
                  "https://github.com/jstzwj/Muffin/releases/download/v9.8.7/Muffin-v9.8.7-macos-arm64.tar.gz",
          "the Mac archive and signature use the official version and mirror");
  require(!UpdatePackage::release(json, "arm64", UpdateTarget::Windows), "Windows never selects the Mac package");
  const auto intel = UpdatePackage::release(json, "x64", UpdateTarget::MacOS);
  require(intel && intel->target == UpdateTarget::ReleasePage && intel->installer.isEmpty(),
          "an incompatible archive cannot be offered for installation");
  json["assets"] = QJsonArray{asset(".tar.gz")};
  const auto legacy = UpdatePackage::release(json, "arm64", UpdateTarget::MacOS);
  require(legacy && legacy->target == UpdateTarget::ReleasePage && legacy->installer.isEmpty(),
          "legacy unsigned releases only offer a download page");
  json["assets"] = QJsonArray{asset(".tar.gz"), asset(".update.json"), asset(".update.json")};
  require(!UpdatePackage::release(json, "arm64", UpdateTarget::MacOS), "duplicate manifests are rejected");
  auto invalid = asset(".update.json");
  invalid["browser_download_url"] = "https://example.org/unsigned.update.json";
  json["assets"] = QJsonArray{asset(".tar.gz"), invalid};
  require(!UpdatePackage::release(json, "arm64", UpdateTarget::MacOS), "an invalid manifest URL rejects the catalog");

  // Ephemeral P-256 test key and X9.62 signature in the publisher's wire format.
  const QByteArray publicKey =
      QByteArray::fromHex("4543533120000000f3cdc3ec345246b67c6e19e2fa3f2cac94720a3e003c13742e400ee1a1070de1"
                          "97d8b52b3610a54ba53441d8fba13f8db051cd140e1399e06ac0eac810723e31");
  QByteArray payload =
      R"({"schema":1,"version":"9.8.7","architecture":"arm64","fileName":"Muffin-v9.8.7-macos-arm64.tar.gz","size":1024,"sha256":"49abd65bbf7f7e40c7055093ed2e3fd75f2f602f2c5fcf955c213e3135eb03f7"})";
  const auto envelope = [&] {
    return QJsonDocument(
               QJsonObject{
                   {"payload", QString::fromLatin1(payload.toBase64())},
                   {"signature",
                    "MEUCIBmMvCa1a/MhCp1bkuRKB8vrhtkPO4INaErgqlqGhGyvAiEAubVWvlzN1TJQ4mlwxLDI45A+nsjUSdOnGVil2e5emUw="}})
        .toJson();
  };
  require(UpdatePackage::verify(envelope(), *release, "arm64", publicKey).has_value(), "valid Mac signature accepted");
  require(!UpdatePackage::verify(envelope(), *release, "arm64"), "untrusted publisher rejected");
  require(!UpdatePackage::verify(envelope(), *release, "x64", publicKey), "mismatched architecture rejected");
  payload.append(' ');
  require(!UpdatePackage::verify(envelope(), *release, "arm64", publicKey), "modified payload rejected");
}

void makeBundle(const QString& bundle, const QString& version) {
  require(QDir().mkpath(bundle + "/Contents/MacOS"), "create temporary bundle");
  QFile info(bundle + "/Contents/Info.plist");
  require(info.open(QIODevice::WriteOnly), "open fixture metadata");
  info.write(QStringLiteral("<plist version=\"1.0\"><dict>"
                            "<key>CFBundleIdentifier</key><string>com.muffin-editor.Muffin</string>"
                            "<key>CFBundleExecutable</key><string>Muffin</string>"
                            "<key>CFBundlePackageType</key><string>APPL</string>"
                            "<key>CFBundleVersion</key><string>%1</string>"
                            "<key>CFBundleShortVersionString</key><string>%1</string></dict></plist>")
                 .arg(version)
                 .toUtf8());
  info.close();
  require(QFile::copy("/usr/bin/true", bundle + "/Contents/MacOS/Muffin"), "use a no-op fixture executable");
  require(QProcess::execute("/usr/bin/codesign", {"--force", "--sign", "-", "--timestamp=none", bundle}) == 0,
          "sign the isolated fixture bundle");
}

void bundleExchange() {
  QTemporaryDir root;
  require(root.isValid(), "create isolated update directory");
  const auto installed = root.filePath("Muffin.app");
  const auto source = root.filePath("release");
  const auto archive = root.filePath("update.tar.gz");
  makeBundle(installed, "1.0.0");
  makeBundle(source + "/Muffin.app", "2.0.0");
  require(QProcess::execute("/usr/bin/tar", {"-czf", archive, "-C", source, "."}) == 0, "create CI-style archive");
  QFile file(archive);
  require(file.open(QIODevice::ReadOnly), "open archive");
  UpdatePackage package{
      "2.0.0", "arm64", {}, file.size(), QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256)};
  auto mismatched = package;
  mismatched.version = "2.0.1";
  require(!MacUpdate::prepare(installed, archive, mismatched), "bundle version must match signed version");
  mismatched = package;
  mismatched.sha256[0] ^= 1;
  require(!MacUpdate::prepare(installed, archive, mismatched), "recheck archive hash before extraction");
  const auto installedVersion = [&] {
    QFile info(installed + "/Contents/Info.plist");
    require(info.open(QIODevice::ReadOnly), "installed bundle still present");
    return info.readAll();
  };
  {
    auto update = MacUpdate::prepare(installed, archive, package);
    require(update && installedVersion().contains("1.0.0"), "staging leaves the original in place");
    const auto dirs = QDir(root.path()).entryList({".Muffin-update-*"}, QDir::Dirs | QDir::Hidden);
    require(dirs.size() == 1, "only the active attempt remains staged");
    const auto binary = root.filePath(dirs.first() + "/Muffin.app/Contents/MacOS/Muffin");
    require(QFile::setPermissions(binary, QFileDevice::ReadOwner), "simulate failure to launch the staged executable");
    require(update->installAndRelaunch() && installedVersion().contains("1.0.0"),
            "failed launch rolls back the exchange");
  }
  auto update = MacUpdate::prepare(installed, archive, package);
  require(update && update->installAndRelaunch() && installedVersion().contains("2.0.0"),
          "a verified bundle replaces the previous version");
}
} // namespace

int main(int argc, char** argv) {
  QCoreApplication app(argc, argv);
  QCoreApplication::setApplicationVersion("1.0.0");
  runTest("signedCatalog", signedCatalog);
  runTest("bundleExchange", bundleExchange);
  return 0;
}
