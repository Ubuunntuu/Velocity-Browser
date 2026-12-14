#ifndef VELOCITY_BROWSER_PERFORMANCE_CONTROLLER_H_
#define VELOCITY_BROWSER_PERFORMANCE_CONTROLLER_H_

#include "base/memory/weak_ptr.h"
#include "base/scoped_multi_source_observation.h"
#include "base/timer/timer.h"
#include "content/public/browser/render_process_host.h"
#include "content/public/browser/render_process_host_creation_observer.h"
#include "content/public/browser/render_process_host_observer.h"
#include "velocity/browser/performance_profile.h"

namespace content {
class BrowserContext;
}

namespace velocity {

// Applies performance profiles: watches power and memory (sampled off the UI
// thread every 30 s), answers "what tab policy now?" for each profile, and
// sends the energy-efficiency signal to page processes. One per browser.
class PerformanceController : public content::RenderProcessHostCreationObserver,
                              public content::RenderProcessHostObserver {
 public:
  PerformanceController();
  ~PerformanceController() override;
  PerformanceController(const PerformanceController&) = delete;
  PerformanceController& operator=(const PerformanceController&) = delete;

  // Null before startup and after shutdown.
  static PerformanceController* Get();

  // The profile in effect for `ctx` (its setting + current conditions).
  Tuning TuningFor(content::BrowserContext* ctx) const;
  const Conditions& conditions() const { return conditions_; }

  // Call after a performance setting changes.
  void Refresh();

  // content::RenderProcessHostCreationObserver
  void OnRenderProcessHostCreated(content::RenderProcessHost* host) override;
  // content::RenderProcessHostObserver
  void RenderProcessReady(content::RenderProcessHost* host) override;
  void RenderProcessHostDestroyed(content::RenderProcessHost* host) override;

 private:
  void Sample();
  void OnSampled(Conditions now);
  bool EfficiencyFor(content::RenderProcessHost* host) const;

  Conditions conditions_;
  base::RepeatingTimer timer_;
  base::ScopedMultiSourceObservation<content::RenderProcessHost,
                                     content::RenderProcessHostObserver>
      hosts_{this};
  base::WeakPtrFactory<PerformanceController> weak_factory_{this};
};

}  // namespace velocity

#endif  // VELOCITY_BROWSER_PERFORMANCE_CONTROLLER_H_
