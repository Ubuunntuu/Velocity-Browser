#include <QDir>
#include <memory>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include "buildmonitor.h"
#include "fetchmonitor.h"

int main(int argc, char** argv) {
  QGuiApplication app(argc, argv);
  app.setApplicationName("VELOCITY Fetch Monitor");
  app.setDesktopFileName("velocity-fetch-monitor");

  QString root = qEnvironmentVariable("VELOCITY_CHROMIUM_ROOT", QDir::homePath() + "/chromium");
  QString repo = QStringLiteral(VELOCITY_REPO_DIR);
  const bool buildMode = app.arguments().contains("--build");

  QQmlApplicationEngine engine;
  std::unique_ptr<QObject> mon;
  if (buildMode) {
    auto* b = new BuildMonitor(root + "/src", "out/Velocity", repo + "/logs/build.log");
    engine.rootContext()->setContextProperty("build", b);
    mon.reset(b);
    engine.loadFromModule("FetchMonitor", "BuildMain");
  } else {
    auto* f = new FetchMonitor(root, repo + "/logs/bootstrap.log", 42.0);
    engine.rootContext()->setContextProperty("monitor", f);
    mon.reset(f);
    engine.loadFromModule("FetchMonitor", "Main");
  }
  if (engine.rootObjects().isEmpty()) return 1;
  return app.exec();
}
