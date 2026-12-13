#include "buildmonitor.h"

#include <QFile>
#include <QProcessEnvironment>
#include <QRegularExpression>

BuildMonitor::BuildMonitor(QString src, QString out, QString log, QObject* parent)
    : QObject(parent), src_(std::move(src)), out_(std::move(out)), log_(std::move(log)) {
  clock_.start();
  auto env = QProcessEnvironment::systemEnvironment();
  env.insert("PATH", src_ + "/../depot_tools:" + env.value("PATH"));
  ps_.setProcessEnvironment(env);
  ps_.setWorkingDirectory(src_);
  ps_.setProcessChannelMode(QProcess::MergedChannels);
  connect(&ps_, &QProcess::finished, this, &BuildMonitor::onPs);
  connect(&timer_, &QTimer::timeout, this, &BuildMonitor::poll);
  timer_.start(5000);
  poll();
}

int BuildMonitor::etaSeconds() const {
  if (rate_ <= 0 || total_ <= done_) return -1;
  return int((total_ - done_) / rate_ * 60);
}

void BuildMonitor::poll() {
  if (ps_.state() == QProcess::NotRunning)
    ps_.start("siso", {"ps", "-C", out_});
}

void BuildMonitor::onPs() {
  const QString text = QString::fromUtf8(ps_.readAll());
  static const QRegularExpression prog(R"(Siso is running .*\[(\d+)/(\d+))");
  auto m = prog.match(text);
  if (!m.hasMatch()) {  // no build running
    checkLog();
    emit changed();
    return;
  }
  state_ = "running";
  done_ = m.captured(1).toInt();
  total_ = m.captured(2).toInt();

  // Overall rate since this window opened (more stable than instantaneous:
  // build steps vary from milliseconds to minutes).
  if (firstDone_ < 0) { firstDone_ = done_; sample_.start(); }
  double mins = sample_.elapsed() / 60000.0;
  if (mins > 0.25 && done_ > firstDone_) rate_ = (done_ - firstDone_) / mins;
  if (lastDone_ >= 0) {
    history_.append(qMax(0, done_ - lastDone_) * 12.0);  // steps/min over last 5 s
    while (history_.size() > 120) history_.removeFirst();
  }
  lastDone_ = done_;

  actions_.clear();
  bool header = false;
  for (const QString& l : text.split('\n')) {
    if (l.contains("DURATION")) { header = true; continue; }
    if (!header || l.trimmed().isEmpty()) continue;
    QString d = l.trimmed().section(QRegularExpression("\\s+"), 2);
    d.remove(QRegularExpression(R"(\(//build/toolchain/[^)]*\))"));
    actions_ << d.left(110);
    if (actions_.size() >= 4) break;
  }
  emit changed();
}

void BuildMonitor::checkLog() {
  QFile f(log_);
  if (!f.open(QIODevice::ReadOnly)) { state_ = "idle"; return; }
  if (f.size() > 16384) f.seek(f.size() - 16384);
  const QString tail = QString::fromUtf8(f.readAll());
  if (tail.contains("finished with an error") || tail.contains("FAILED")) {
    state_ = "failed";
    static const QRegularExpression err(R"(^.*error:.*$)", QRegularExpression::MultilineOption);
    auto it = err.globalMatch(tail);
    while (it.hasNext()) lastError_ = it.next().captured(0).trimmed().left(160);
  } else if (state_ == "running") {
    state_ = "finished";
    done_ = total_;
  } else if (state_ != "finished") {
    state_ = "idle";
  }
}
