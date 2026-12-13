#ifndef VELOCITY_BROWSER_STARTUP_METRICS_H_
#define VELOCITY_BROWSER_STARTUP_METRICS_H_

namespace content { class WebContents; }

namespace velocity {

// Logs one line when the first tab first paints real content:
//   "VELOCITY startup: first paint at unix_ms=<wall clock ms>"
// Used by scripts/bench.sh. Costs one observer on one tab, once.
void RecordFirstPaint(content::WebContents* first_tab);

}  // namespace velocity

#endif  // VELOCITY_BROWSER_STARTUP_METRICS_H_
