#include "velocity/browser/webui/performance_ui.h"

#include <algorithm>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "base/functional/bind.h"
#include "base/memory/ref_counted_memory.h"
#include "base/memory/weak_ptr.h"
#include "base/process/process.h"
#include "base/process/process_handle.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/thread_pool.h"
#include "base/time/time.h"
#include "base/values.h"
#include "content/public/browser/browser_child_process_host_iterator.h"
#include "content/public/browser/child_process_data.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/render_process_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/browser/web_ui.h"
#include "content/public/browser/web_ui_data_source.h"
#include "content/public/browser/web_ui_message_handler.h"
#include "content/public/common/process_type.h"
#include "content/public/common/url_constants.h"
#include "services/network/public/mojom/content_security_policy.mojom.h"
#include "velocity/browser/performance_controller.h"
#include "velocity/browser/performance_stats.h"
#include "velocity/browser/tab_suspension.h"
#include "velocity/browser/velocity_window.h"
#include "velocity/browser/webui/performance_resources.h"
#include "velocity/common/velocity_urls.h"

namespace velocity {

namespace {

struct ProcRow {
  base::ProcessId pid;
  std::string kind;      // "Browser", "GPU", "Renderer", or a service name
  std::u16string label;  // what runs in it
};

struct TabRow {
  int id;
  std::u16string title;
  std::string url;
  std::string state;
  bool can_suspend;
  base::ProcessId pid;  // 0 = no running page
};

base::ProcessId PidOf(content::RenderProcessHost* host) {
  if (!host || !host->IsInitializedAndNotDead()) return 0;
  const base::Process& p = host->GetProcess();
  return p.IsValid() ? p.Pid() : 0;
}

std::vector<ProcessUsage> SampleAll(std::vector<base::ProcessId> pids) {
  std::vector<ProcessUsage> out;
  out.reserve(pids.size());
  for (base::ProcessId pid : pids) out.push_back(SampleProcess(pid));
  return out;
}

class PerformanceHandler : public content::WebUIMessageHandler {
 public:
  void RegisterMessages() override {
    web_ui()->RegisterMessageCallback(
        "snapshot", base::BindRepeating(&PerformanceHandler::HandleSnapshot,
                                        base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "suspend", base::BindRepeating(&PerformanceHandler::HandleSuspend,
                                       base::Unretained(this)));
    web_ui()->RegisterMessageCallback(
        "suspendAll",
        base::BindRepeating(&PerformanceHandler::HandleSuspendAll,
                            base::Unretained(this)));
  }

  void OnJavascriptDisallowed() override {
    weak_factory_.InvalidateWeakPtrs();
  }

 private:
  content::BrowserContext* context() {
    return web_ui()->GetWebContents()->GetBrowserContext();
  }

  // args: [callbackId]. Lists are built here (UI thread); /proc is read on a
  // background thread, then the reply is assembled back here.
  void HandleSnapshot(const base::ListValue& args) {
    if (args.size() != 1 || !args[0].is_string()) return;
    AllowJavascript();
    content::BrowserContext* ctx = context();

    std::vector<TabRow> tabs;
    std::map<base::ProcessId, std::vector<std::u16string>> titles_by_pid;
    for (const VelocityWindow::TabStatus& t : VelocityWindow::TabsOf(ctx)) {
      content::WebContents* wc = t.contents;
      TabRow row;
      row.id = TabSerial(wc);
      row.title = wc->GetTitle();
      GURL url = wc->GetVisibleURL();
      InternalToVelocityURL(&url);
      row.url = url.possibly_invalid_spec();
      const bool suspended = wc->GetController().NeedsReload();
      row.pid = suspended ? 0 : PidOf(wc->GetPrimaryMainFrame()->GetProcess());
      const bool internal = url.SchemeIs(kVelocityScheme) ||
                            url.SchemeIs(content::kChromeUIScheme);
      if (t.shown) row.state = "On screen";
      else if (suspended) row.state = "Suspended";
      else if (IsFrozen(wc)) row.state = "Frozen";
      else if (wc->IsCurrentlyAudible()) row.state = "Playing audio";
      else row.state = "Running";
      row.can_suspend = !t.shown && !suspended && !internal;
      if (row.pid) titles_by_pid[row.pid].push_back(row.title);
      tabs.push_back(std::move(row));
    }

    std::vector<ProcRow> procs;
    procs.push_back({base::GetCurrentProcId(), "Browser", u"VELOCITY"});
    for (content::BrowserChildProcessHostIterator it; !it.Done(); ++it) {
      const base::Process& p = it.GetProcess();
      if (!p.IsValid()) continue;
      const content::ChildProcessData& data = it.GetData();
      std::string kind = data.process_type == content::PROCESS_TYPE_GPU
                             ? "GPU"
                             : base::UTF16ToUTF8(data.name);
      if (kind.empty()) kind = data.metrics_name;
      procs.push_back({p.Pid(), kind.empty() ? "Helper" : kind, u""});
    }
    for (auto it = content::RenderProcessHost::AllHostsIterator();
         !it.IsAtEnd(); it.Advance()) {
      content::RenderProcessHost* host = it.GetCurrentValue();
      const base::ProcessId pid = PidOf(host);
      if (!pid) continue;
      std::u16string label;
      if (host->GetBrowserContext() != ctx) {
        // Never name another profile's or a private window's pages here.
        label = u"Other profile or private window";
      } else if (auto found = titles_by_pid.find(pid);
                 found != titles_by_pid.end()) {
        label = found->second.front();
        if (found->second.size() > 1) {
          label += u" +" + base::NumberToString16(found->second.size() - 1);
        }
      } else {
        label = u"Embedded frames, workers or spare";
      }
      procs.push_back({pid, "Renderer", std::move(label)});
    }

    std::vector<base::ProcessId> pids;
    for (const ProcRow& p : procs) pids.push_back(p.pid);
    base::ThreadPool::PostTaskAndReplyWithResult(
        FROM_HERE,
        {base::MayBlock(), base::TaskPriority::USER_VISIBLE,
         base::TaskShutdownBehavior::SKIP_ON_SHUTDOWN},
        base::BindOnce(&SampleAll, std::move(pids)),
        base::BindOnce(&PerformanceHandler::OnSampled,
                       weak_factory_.GetWeakPtr(), args[0].GetString(),
                       std::move(tabs), std::move(procs),
                       base::TimeTicks::Now()));
  }

  void OnSampled(std::string callback_id,
                 std::vector<TabRow> tabs,
                 std::vector<ProcRow> procs,
                 base::TimeTicks at,
                 std::vector<ProcessUsage> usage) {
    struct Measured {
      double bytes = -1;  // -1 = unknown
      double cpu = -1;    // -1 = no earlier sample yet
    };
    std::map<base::ProcessId, Measured> by_pid;
    std::map<base::ProcessId, Previous> next;
    double total_bytes = 0, total_cpu = 0;
    base::ListValue proc_list;
    for (size_t i = 0; i < procs.size(); ++i) {
      if (!usage[i].ok) continue;  // exited meanwhile
      Measured m;
      m.bytes = static_cast<double>(usage[i].private_bytes);
      if (auto prev = last_.find(procs[i].pid); prev != last_.end()) {
        m.cpu = CpuPercent(usage[i].cpu - prev->second.cpu,
                           at - prev->second.at);
        total_cpu += m.cpu;
      }
      next[procs[i].pid] = {usage[i].cpu, at};
      by_pid[procs[i].pid] = m;
      total_bytes += m.bytes;
      base::DictValue d;
      d.Set("kind", procs[i].kind);
      d.Set("label", procs[i].label);
      d.Set("mem", m.bytes);
      d.Set("cpu", m.cpu);
      proc_list.Append(std::move(d));
    }
    last_ = std::move(next);

    std::map<base::ProcessId, int> tabs_per_pid;
    for (const TabRow& t : tabs) {
      if (t.pid) ++tabs_per_pid[t.pid];
    }
    base::ListValue tab_list;
    int frozen = 0, suspended = 0;
    for (const TabRow& t : tabs) {
      frozen += t.state == "Frozen";
      suspended += t.state == "Suspended";
      Measured m;
      if (auto found = by_pid.find(t.pid); found != by_pid.end())
        m = found->second;
      base::DictValue d;
      d.Set("id", t.id);
      d.Set("title", t.title);
      d.Set("url", t.url);
      d.Set("state", t.state);
      d.Set("canSuspend", t.can_suspend);
      d.Set("mem", m.bytes);
      d.Set("cpu", m.cpu);
      d.Set("shared", t.pid && tabs_per_pid[t.pid] > 1);
      tab_list.Append(std::move(d));
    }

    base::DictValue out;
    out.Set("tabs", std::move(tab_list));
    out.Set("processes", std::move(proc_list));
    out.Set("totalMem", total_bytes);
    out.Set("totalCpu", total_cpu);
    out.Set("frozen", frozen);
    out.Set("suspended", suspended);
    if (auto* perf = PerformanceController::Get()) {
      const Tuning t = perf->TuningFor(context());
      out.Set("profile", std::string(ProfileName(t.profile)));
      out.Set("profileDetail",
              t.automatic ? (perf->conditions().on_battery
                                 ? "Automatic · on battery"
                                 : "Automatic · plugged in")
                          : "Chosen in Settings");
      out.Set("lowMemory", perf->conditions().low_memory);
    }
    ResolveJavascriptCallback(base::Value(callback_id),
                              base::Value(std::move(out)));
  }

  content::WebContents* FindTab(int id) {
    for (const VelocityWindow::TabStatus& t :
         VelocityWindow::TabsOf(context())) {
      if (TabSerial(t.contents) == id) return t.contents;
    }
    return nullptr;
  }

  // args: [callbackId, tabId] -> whether it was suspended.
  void HandleSuspend(const base::ListValue& args) {
    if (args.size() != 2 || !args[0].is_string() || !args[1].is_int()) return;
    AllowJavascript();
    content::WebContents* tab = FindTab(args[1].GetInt());
    const bool done =
        tab && Suspendable(tab) && VelocityWindow::SuspendNow(context(), tab);
    ResolveJavascriptCallback(args[0], base::Value(done));
  }

  // args: [callbackId] -> how many tabs were suspended.
  void HandleSuspendAll(const base::ListValue& args) {
    if (args.size() != 1 || !args[0].is_string()) return;
    AllowJavascript();
    // Pick the tabs first: suspending destroys a tab's WebContents, and
    // TabsOf()'s list holds checked pointers that must not outlive it.
    std::vector<content::WebContents*> targets;
    for (const VelocityWindow::TabStatus& t :
         VelocityWindow::TabsOf(context())) {
      if (!t.shown && Suspendable(t.contents)) targets.push_back(t.contents);
    }
    // Suspending one tab replaces only that tab's WebContents; the other
    // targets stay valid.
    int count = 0;
    for (content::WebContents* tab : targets) {
      if (VelocityWindow::SuspendNow(context(), tab)) ++count;
    }
    ResolveJavascriptCallback(args[0], base::Value(count));
  }

  // Never this page itself (suspending it would destroy this handler in the
  // middle of the call) nor other internal pages (same rule as the
  // per-row button).
  bool Suspendable(content::WebContents* tab) {
    if (tab == web_ui()->GetWebContents()) return false;
    GURL url = tab->GetVisibleURL();
    InternalToVelocityURL(&url);
    return !url.SchemeIs(kVelocityScheme) &&
           !url.SchemeIs(content::kChromeUIScheme);
  }

  struct Previous {
    base::TimeDelta cpu;
    base::TimeTicks at;
  };
  std::map<base::ProcessId, Previous> last_;  // for CPU % between samples
  base::WeakPtrFactory<PerformanceHandler> weak_factory_{this};
};

std::string_view ResourceForPath(std::string_view path) {
  path = path.substr(0, path.find_first_of("?#"));
  if (path.empty() || path == "index.html") return kPerformanceHtml;
  if (path == "performance.js") return kPerformanceJs;
  if (path == "performance.css") return kPerformanceCss;
  return {};
}

}  // namespace

PerformanceUI::PerformanceUI(content::WebUI* web_ui)
    : content::WebUIController(web_ui) {
  auto* source = content::WebUIDataSource::CreateAndAdd(
      web_ui->GetWebContents()->GetBrowserContext(), kPerformanceHost);
  source->SetRequestFilter(
      base::BindRepeating(
          [](const std::string& path) { return !ResourceForPath(path).empty(); }),
      base::BindRepeating([](const std::string& path,
                             content::WebUIDataSource::GotDataCallback done) {
        std::move(done).Run(base::MakeRefCounted<base::RefCountedString>(
            std::string(ResourceForPath(path))));
      }));
  using network::mojom::CSPDirectiveName;
  source->OverrideContentSecurityPolicy(CSPDirectiveName::ScriptSrc,
                                        "script-src 'self';");
  source->OverrideContentSecurityPolicy(CSPDirectiveName::StyleSrc,
                                        "style-src 'self';");
  source->OverrideContentSecurityPolicy(CSPDirectiveName::ImgSrc,
                                        "img-src 'none';");
  source->OverrideContentSecurityPolicy(CSPDirectiveName::ConnectSrc,
                                        "connect-src 'none';");
  source->OverrideContentSecurityPolicy(CSPDirectiveName::FrameAncestors,
                                        "frame-ancestors 'none';");
  web_ui->AddMessageHandler(std::make_unique<PerformanceHandler>());
}

PerformanceUI::~PerformanceUI() = default;

WEB_UI_CONTROLLER_TYPE_IMPL(PerformanceUI)

PerformanceUIConfig::PerformanceUIConfig()
    : DefaultWebUIConfig(content::kChromeUIScheme, kPerformanceHost) {}

}  // namespace velocity
