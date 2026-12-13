#include "fetchmonitor.h"
#include <QDir>
#include <QFile>
#include <QStorageInfo>
#include <QRegularExpression>

FetchMonitor::FetchMonitor(QString root, QString log, double targetGB, QObject* parent)
    : QObject(parent), root_(std::move(root)), log_(std::move(log)), targetGB_(targetGB) {
  clock_.start();
  connect(&timer_, &QTimer::timeout, this, &FetchMonitor::poll);
  connect(&du_, &QProcess::finished, this, &FetchMonitor::onDuFinished);
  timer_.start(3000);
  poll();
}

int FetchMonitor::etaSeconds() const {
  double leftMB = (targetGB_ * 1048576.0 - usedKB_) / 1024.0;
  if (rate_ <= 0.05 || leftMB <= 0) return -1;
  return int(leftMB / rate_);
}

void FetchMonitor::poll() {
  readLog();
  freeGB_ = QStorageInfo(QFile::exists(root_) ? root_ : QDir::homePath()).bytesAvailable() / 1073741824.0;
  if (du_.state() == QProcess::NotRunning)
    du_.start("du", {"-sk", root_});  // async; skipped if previous run is still going

  // Is the bootstrap script still alive?
  if (state_ != "finished") {
    QProcess p; p.start("pgrep", {"-f", "bootstrap_chromium.sh"}); p.waitForFinished(1000);
    state_ = p.exitCode() == 0 ? "running" : "stopped";  // recovers when restarted
  }
  emit changed();
}

void FetchMonitor::onDuFinished() {
  qint64 kb = QString::fromUtf8(du_.readAllStandardOutput()).section('\t', 0, 0).toLongLong();
  if (kb <= 0) return;
  usedKB_ = kb;
  if (lastKB_ >= 0 && sample_.isValid()) {
    double dt = sample_.elapsed() / 1000.0;
    double inst = dt > 0 ? (kb - lastKB_) / 1024.0 / dt : 0;
    if (inst < 0) inst = 0;
    rate_ = rate_ <= 0 ? inst : 0.7 * rate_ + 0.3 * inst;  // smooth
    history_.append(inst);
    while (history_.size() > 120) history_.removeFirst();
  }
  lastKB_ = kb;
  sample_.restart();
  emit changed();
}

void FetchMonitor::readLog() {
  QFile f(log_);
  if (!f.open(QIODevice::ReadOnly)) { stage_ = "Log not found: " + log_; return; }
  if (f.size() > 8192) f.seek(f.size() - 8192);
  const QString tail = QString::fromUtf8(f.readAll());
  state_ = tail.contains(QRegularExpression("^done\\.", QRegularExpression::MultilineOption))
               ? "finished" : (state_ == "finished" ? "running" : state_);
  const QStringList lines = tail.split(QRegularExpression("[\r\n]"), Qt::SkipEmptyParts);
  for (int i = lines.size() - 1; i >= 0; --i) {
    QString l = lines[i].trimmed();
    if (!l.isEmpty()) { stage_ = l.left(140); break; }
  }
}
