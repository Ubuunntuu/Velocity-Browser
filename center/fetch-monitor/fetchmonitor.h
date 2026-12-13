#pragma once
#include <QObject>
#include <QProcess>
#include <QTimer>
#include <QVariantList>
#include <QElapsedTimer>

// Watches the Chromium checkout directory and bootstrap log.
class FetchMonitor : public QObject {
  Q_OBJECT
  Q_PROPERTY(double usedGB READ usedGB NOTIFY changed)
  Q_PROPERTY(double targetGB READ targetGB CONSTANT)
  Q_PROPERTY(double rateMBs READ rateMBs NOTIFY changed)
  Q_PROPERTY(int etaSeconds READ etaSeconds NOTIFY changed)
  Q_PROPERTY(QString stage READ stage NOTIFY changed)
  Q_PROPERTY(QString state READ state NOTIFY changed)  // running|finished|stopped
  Q_PROPERTY(QVariantList history READ history NOTIFY changed)
  Q_PROPERTY(qint64 elapsedSeconds READ elapsedSeconds NOTIFY changed)
  Q_PROPERTY(double freeGB READ freeGB NOTIFY changed)

 public:
  FetchMonitor(QString root, QString log, double targetGB, QObject* parent = nullptr);
  double usedGB() const { return usedKB_ / 1048576.0; }
  double targetGB() const { return targetGB_; }
  double rateMBs() const { return rate_; }
  int etaSeconds() const;
  QString stage() const { return stage_; }
  QString state() const { return state_; }
  QVariantList history() const { return history_; }
  qint64 elapsedSeconds() const { return clock_.elapsed() / 1000; }
  double freeGB() const { return freeGB_; }

 signals:
  void changed();

 private:
  void poll();
  void onDuFinished();
  void readLog();

  QString root_, log_;
  double targetGB_;
  QTimer timer_;
  QProcess du_;
  QElapsedTimer clock_, sample_;
  qint64 usedKB_ = 0, lastKB_ = -1;
  double rate_ = 0, freeGB_ = 0;
  QString stage_ = "Waiting for data…", state_ = "running";
  QVariantList history_;
};
