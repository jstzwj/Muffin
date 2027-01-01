#include "document/DocumentSession.h"
#include "io/FileController.h"
#include "../UnansweredDialogGuard.h"

#include <QApplication>
#include <QAbstractButton>
#include <QMessageBox>
#include <QTimer>
#include <QCoreApplication>
#include <QDebug>
#include <QElapsedTimer>
#include <QFile>
#include <QSettings>
#include <QTemporaryDir>
#include <QThread>

#include <cstdlib>

using namespace muffin;

namespace {

void require(bool condition, const QString& message) {
  if (!condition) {
    qCritical().noquote() << message;
    std::exit(1);
  }
}

void writeBytes(const QString& path, const QByteArray& bytes) {
  QFile file(path);
  require(file.open(QIODevice::WriteOnly), QStringLiteral("Could not create fixture"));
  require(file.write(bytes) == bytes.size(), QStringLiteral("Could not write fixture"));
}

QByteArray readBytes(const QString& path) {
  QFile file(path);
  require(file.open(QIODevice::ReadOnly), QStringLiteral("Could not read fixture"));
  return file.readAll();
}

void waitForParse(DocumentSession& session) {
  QElapsedTimer timer;
  timer.start();
  while (session.isAsyncParseInProgress() && timer.elapsed() < 5000) {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    QThread::msleep(5);
  }
  require(!session.isAsyncParseInProgress(), QStringLiteral("Async parse timed out"));
}

void answerSavePrompt(QMessageBox::StandardButton choice) {
  QTimer::singleShot(0, [choice] {
    auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
    require(box && box->button(choice), QStringLiteral("Expected save/discard prompt"));
    box->button(choice)->click();
  });
}

void testReopenDirtyFile(const QString& path, QMessageBox::StandardButton choice, bool autoSave) {
  writeBytes(path, QByteArrayLiteral("original"));
  DocumentSession session;
  FileController controller;
  require(controller.open(session, nullptr, path), QStringLiteral("Initial open failed"));
  waitForParse(session);
  session.setMarkdownText(QStringLiteral("edited"), true);
  QSettings().setValue(QStringLiteral("files/autoSaveOnSwitch"), autoSave);
  if (!autoSave) {
    answerSavePrompt(choice);
  }
  const bool opened = controller.open(session, nullptr, path);
  if (choice == QMessageBox::Cancel && !autoSave) {
    require(!opened, QStringLiteral("Cancel must abort reopen"));
    require(session.document().isModified(), QStringLiteral("Cancel must retain dirty state"));
    require(session.markdownText().toString() == QStringLiteral("edited"), QStringLiteral("Cancel lost edits"));
  } else {
    require(opened, QStringLiteral("Reopen failed"));
    waitForParse(session);
    const QString expected =
        autoSave || choice == QMessageBox::Save ? QStringLiteral("edited") : QStringLiteral("original");
    require(session.markdownText().toString() == expected, QStringLiteral("Reopen installed stale pre-save text"));
    require(!session.document().isModified(), QStringLiteral("Reopened content should be clean"));
    require(readBytes(path) == expected.toUtf8(), QStringLiteral("Disk and clean buffer must agree"));
  }
  QSettings().setValue(QStringLiteral("files/autoSaveOnSwitch"), false);
}

void testExistingLfFileIgnoresNewFileDefault(const QString& path) {
  writeBytes(path, QByteArrayLiteral("alpha\nbeta"));
  DocumentSession session;
  FileController controller;
  require(controller.open(session, nullptr, path), QStringLiteral("Could not open LF file"));
  waitForParse(session);
  require(session.fileFormat().lineEnding == TextLineEnding::Lf, QStringLiteral("LF was not detected"));
  session.setMarkdownText(QStringLiteral("alpha\nchanged"), true);
  require(controller.save(session, nullptr) == SaveOutcome::Saved, QStringLiteral("Could not save LF file"));
  const QByteArray saved = readBytes(path);
  require(!saved.contains("\r\n"), QStringLiteral("Existing LF file was converted to CRLF"));
  require(!saved.endsWith('\n'), QStringLiteral("Existing no-newline file gained a trailing newline"));
}

void testDoubleDollarMathSaveRoundTrip(const QString& path) {
  const QString original = QStringLiteral("\u516c\u5f0f $$\\frac{a}{b}$$ and $x$.\r\n\r\n$$x+y$$");
  writeBytes(path, original.toUtf8());
  DocumentSession session;
  FileController controller;
  require(controller.open(session, nullptr, path), QStringLiteral("Could not open double-dollar formulas"));
  waitForParse(session);
  const qsizetype offset = session.markdownText().toString().indexOf(QStringLiteral("{a}")) + 2;
  require(session.applyTextEdit(offset, 0, QStringLiteral("+1")) != muffin::TextEditResult::Rejected,
          QStringLiteral("Could not edit double-dollar math"));
  require(controller.save(session, nullptr) == SaveOutcome::Saved,
          QStringLiteral("Could not save double-dollar formulas"));
  QString expected = original;
  expected.replace(QStringLiteral("{a}"), QStringLiteral("{a+1}"));
  require(readBytes(path) == expected.toUtf8(),
          QStringLiteral("Saving must preserve double dollars, CRLF and final line format"));
  require(controller.open(session, nullptr, path), QStringLiteral("Could not reopen double-dollar formulas"));
  waitForParse(session);
  expected.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
  require(session.markdownText().toString() == expected,
          QStringLiteral("Reopening must preserve edited formula source"));
}

void testLegacyEncodingRoundTrips(const QString& path) {
  writeBytes(path, QByteArray("caf\xe9\r\nfin", 9));
  DocumentSession session;
  FileController controller;
  require(controller.open(session, nullptr, path), QStringLiteral("Could not open legacy file"));
  waitForParse(session);
  const QString decoded = session.markdownText().toString();
  const QString encoding = session.fileFormat().encodingName;
  require(decoded.startsWith(QStringLiteral("caf\u00e9")),
          QStringLiteral("Legacy text was not decoded: encoding=%1, utf8=%2")
              .arg(encoding, QString::fromLatin1(decoded.toUtf8().toHex())));
  require(encoding.compare(QStringLiteral("windows-1252"), Qt::CaseInsensitive) == 0,
          QStringLiteral("Legacy file was classified as %1 instead of windows-1252").arg(encoding));
  session.setMarkdownText(QStringLiteral("caf\u00e9\nfin"), true);
  require(controller.save(session, nullptr) == SaveOutcome::Saved, QStringLiteral("Could not save legacy file"));
  const QByteArray saved = readBytes(path);
  require(saved.contains(QByteArray("\xe9", 1)), QStringLiteral("Legacy encoding was not preserved"));
  require(!saved.contains(QByteArray::fromHex("c3a9")), QStringLiteral("Legacy file was silently converted to UTF-8"));
  require(saved.contains("\r\n"), QStringLiteral("CRLF was not preserved"));
}

void testFinalLegacyByteSurvivesEdit(const QString& path) {
  const QByteArray legacy = QByteArray::fromHex("636166e9"); // Windows-1252 café without a trailing newline
  writeBytes(path, legacy);
  DocumentSession session;
  FileController controller;
  require(controller.open(session, nullptr, path), QStringLiteral("Could not open legacy file without newline"));
  waitForParse(session);
  require(session.markdownText().toString() == QStringLiteral("caf\u00e9") &&
              session.fileFormat().encodingName == QStringLiteral("windows-1252"),
          QStringLiteral("A trailing legacy byte must not disappear into UTF-8 decoder state"));
  require(session.applyTextEdit(0, 0, QStringLiteral("x")) != TextEditResult::Rejected,
          QStringLiteral("Could not edit legacy file"));
  require(controller.save(session, nullptr) == SaveOutcome::Saved && readBytes(path) == "x" + legacy,
          QStringLiteral("Saving an unrelated edit must preserve the final byte"));
}

void testWholeFileUnicodeDecoding() {
  QString text;
  TextFileFormat format;
  require(FileController::decodeTextBytes(QByteArray::fromHex("636166c3a9"), &text, &format) &&
              format.encodingName == QStringLiteral("UTF-8") && text == QStringLiteral("caf\u00e9"),
          QStringLiteral("A complete UTF-8 sequence at EOF must decode normally"));

  for (const char* hex : {"efbbbf41e4b8", "fffe410042", "feff0041d800", "fffe00004100000042", "0000feff0000004100"}) {
    require(!FileController::decodeTextBytes(QByteArray::fromHex(hex), &text, &format),
            QStringLiteral("BOM-marked files with truncated Unicode must be rejected: %1").arg(QLatin1String(hex)));
  }
  for (const char* hex : {"efbbbf", "fffe", "feff", "fffe0000", "0000feff"}) {
    const auto bom = QByteArray::fromHex(hex);
    QByteArray encoded;
    require(FileController::decodeTextBytes(bom + bom, &text, &format) && format.writeBom &&
                text == QStringLiteral("\ufeff") && FileController::encodeTextBytes(text, format, &encoded) &&
                encoded == bom + bom,
            QStringLiteral("Only the initial signature may be consumed: %1").arg(QLatin1String(hex)));
  }
}

void testWindows1252PunctuationRoundTrips(const QString& path) {
  QByteArray raw("say ", 4);
  raw.append(QByteArray::fromHex("93"));
  raw.append("hello");
  raw.append(QByteArray::fromHex("94"));
  writeBytes(path, raw);

  DocumentSession session;
  FileController controller;
  require(controller.open(session, nullptr, path), QStringLiteral("Could not open Windows-1252 file"));
  waitForParse(session);
  require(session.markdownText().toString() == QStringLiteral("say \u201chello\u201d"),
          QStringLiteral("Windows-1252 punctuation was not decoded deterministically"));
  require(controller.reopenWithEncoding(session, nullptr, QStringLiteral("windows-1252")),
          QStringLiteral("Could not reopen Windows-1252 file explicitly"));
  waitForParse(session);
  require(session.markdownText().toString() == QStringLiteral("say \u201chello\u201d"),
          QStringLiteral("Explicit Windows-1252 decoding was not deterministic"));
  session.setMarkdownText(session.markdownText().toString(), true);
  require(controller.save(session, nullptr) == SaveOutcome::Saved, QStringLiteral("Could not save Windows-1252 file"));
  require(readBytes(path) == raw, QStringLiteral("Windows-1252 punctuation did not round-trip"));
}

// The five bytes undefined in Windows-1252 (0x81/0x8D/0x8F/0x90/0x9D) must not break the
// open/save cycle: explicit reopen decodes them to their C1 best-fit characters (ICU),
// and saving writes the original bytes back. Regression: encodeWindows1252 lacked the C1
// entries, so such a file could be opened but never saved ("cannot be encoded" deadlock).
void testWindows1252UndefinedBytesRoundTrip(const QString& path) {
  QByteArray raw("x", 1);
  raw.append(QByteArray::fromHex("818d8f909d"));
  raw.append("y", 1);
  writeBytes(path, raw);

  DocumentSession session;
  FileController controller;
  require(controller.open(session, nullptr, path),
          QStringLiteral("Could not open file with undefined Windows-1252 bytes"));
  waitForParse(session);
  require(controller.reopenWithEncoding(session, nullptr, QStringLiteral("windows-1252")),
          QStringLiteral("Explicit Windows-1252 reopen must accept the undefined bytes"));
  waitForParse(session);
  require(session.markdownText().toString() == QStringLiteral("x\u0081\u008d\u008f\u0090\u009dy"),
          QStringLiteral("Undefined Windows-1252 bytes must decode to their C1 best-fit characters"));
  session.setMarkdownText(session.markdownText().toString(), true);
  require(controller.save(session, nullptr) == SaveOutcome::Saved,
          QStringLiteral("Undefined Windows-1252 bytes must save back instead of deadlocking"));
  require(readBytes(path) == raw, QStringLiteral("Undefined Windows-1252 bytes did not round-trip"));
}

} // namespace

int main(int argc, char** argv) {
  QApplication app(argc, argv);
  // A save the system refuses for a moment ends in a box from FileController.
  muffin::test::failOnUnansweredDialog();
  QCoreApplication::setOrganizationName(QStringLiteral("MuffinTests"));
  QCoreApplication::setApplicationName(QStringLiteral("FileControllerFormatTest"));
  QSettings().clear();
  QSettings().setValue(QStringLiteral("editor/defaultLineBreak"), 1);
  QSettings().setValue(QStringLiteral("editor/trailingNewline"), true);

  QTemporaryDir dir;
  require(dir.isValid(), QStringLiteral("Temp dir invalid"));
  testReopenDirtyFile(dir.filePath(QStringLiteral("reopen.md")), QMessageBox::Save, false);
  testReopenDirtyFile(dir.filePath(QStringLiteral("reopen.md")), QMessageBox::Discard, false);
  testReopenDirtyFile(dir.filePath(QStringLiteral("reopen.md")), QMessageBox::Cancel, false);
  testReopenDirtyFile(dir.filePath(QStringLiteral("reopen.md")), QMessageBox::Save, true);
  testExistingLfFileIgnoresNewFileDefault(dir.filePath(QStringLiteral("lf.md")));
  testDoubleDollarMathSaveRoundTrip(dir.filePath(QStringLiteral("double-dollar.md")));
  testLegacyEncodingRoundTrips(dir.filePath(QStringLiteral("legacy.md")));
  testFinalLegacyByteSurvivesEdit(dir.filePath(QStringLiteral("legacy-no-newline.md")));
  testWholeFileUnicodeDecoding();
  testWindows1252PunctuationRoundTrips(dir.filePath(QStringLiteral("windows1252.md")));
  testWindows1252UndefinedBytesRoundTrip(dir.filePath(QStringLiteral("windows1252-c1.md")));
  return 0;
}
