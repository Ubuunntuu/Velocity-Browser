#pragma once
#include <QElapsedTimer>
#include <QObject>
#include <QProcess>
#include <QStringList>
#include <QTimer>
#include <QVariantList>

// Watches a Chromium siso build via `siso ps` and the build log.
class BuildMonitor : public QObject {
  Q_OBJECT
  Q_PROPERTY(int done READ done NOTIFY changed)
  Q_PROPERTY(int total READ total NOTIFY changed)
  Q_PROPERTY(double stepsPerMin READ stepsPerMin NOTIFY changed)
  Q_PROPERTY(int etaSeconds READ etaSeconds NOTIFY changed)
  Q_PROPERTY(qint64 elapsedSeconds READ elapsedSeconds NOTIFY changed)
  Q_PROPERTY(QStringList actions READ actions NOTIFY changed)
  Q_PROPERTY(QString state READ state NOTIFY changed)  // running|finished|failed|idle|error
  Q_PROPERTY(QString lastError READ lastError NOTIFY changed)
  Q_PROPERTY(QVariantList history READ history NOTIFY changed)

 public:
  BuildMonitor(QString chromiumSrc, QString outDir, QString log, QObject* parent = nullptr);
  int done() const { return done_; }
  int total() const { return total_; }
  double stepsPerMin() const { return rate_; }
  int etaSeconds() const;
  qint64 elapsedSeconds() const { return clock_.elapsed() / 1000; }
  QStringList actions() const { return actions_; }
  QString state() const { return state_; }
  QString lastError() const { return lastError_; }
  QVariantList history() const { return history_; }

 signals:
  void changed();

 private:
  void poll();
  void onPs();
  void checkLog();

  QString src_, out_, log_, siso_;
  QTimer timer_;
  QProcess ps_;
  QElapsedTimer clock_, sample_;
  int done_ = 0, total_ = 0, lastDone_ = -1, firstDone_ = -1;
  double rate_ = 0;
  QStringList actions_;
  QString state_ = "idle", lastError_;
  QVariantList history_;
};
