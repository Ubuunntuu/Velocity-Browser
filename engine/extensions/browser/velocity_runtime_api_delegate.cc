#include "velocity/extensions/browser/velocity_runtime_api_delegate.h"

#include "base/functional/bind.h"
#include "base/task/single_thread_task_runner.h"
#include "build/build_config.h"
#include "extensions/browser/extension_registrar.h"
#include "extensions/common/api/runtime.h"
#include "url/gurl.h"

namespace velocity {

namespace rt = extensions::api::runtime;

VelocityRuntimeAPIDelegate::VelocityRuntimeAPIDelegate(
    content::BrowserContext* context)
    : context_(context) {}

VelocityRuntimeAPIDelegate::~VelocityRuntimeAPIDelegate() = default;

void VelocityRuntimeAPIDelegate::AddUpdateObserver(
    extensions::UpdateObserver*) {}
void VelocityRuntimeAPIDelegate::RemoveUpdateObserver(
    extensions::UpdateObserver*) {}

void VelocityRuntimeAPIDelegate::ReloadExtension(
    const extensions::ExtensionId& extension_id) {
  // Posted: reloading synchronously would free the extension while the
  // calling API function still holds it (Chrome does the same).
  auto* registrar = extensions::ExtensionRegistrar::Get(context_);
  if (!registrar) return;
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&extensions::ExtensionRegistrar::ReloadExtension,
                                registrar->GetWeakPtr(), extension_id));
}

bool VelocityRuntimeAPIDelegate::CheckForUpdates(
    const extensions::ExtensionId&,
    UpdateCheckCallback) {
  return false;  // "no_update"
}

void VelocityRuntimeAPIDelegate::OpenURL(const GURL&) {}

bool VelocityRuntimeAPIDelegate::GetPlatformInfo(rt::PlatformInfo* info) {
#if BUILDFLAG(IS_LINUX)
  info->os = rt::PlatformOs::kLinux;
#elif BUILDFLAG(IS_WIN)
  info->os = rt::PlatformOs::kWin;
#elif BUILDFLAG(IS_MAC)
  info->os = rt::PlatformOs::kMac;
#else
  return false;
#endif
#if defined(ARCH_CPU_X86_64)
  info->arch = rt::PlatformArch::kX86_64;
#elif defined(ARCH_CPU_ARM64)
  info->arch = rt::PlatformArch::kArm64;
#elif defined(ARCH_CPU_X86)
  info->arch = rt::PlatformArch::kX86_32;
#else
  return false;
#endif
  return true;
}

bool VelocityRuntimeAPIDelegate::RestartDevice(std::string* error_message) {
  *error_message = "Function available only for ChromeOS kiosk mode.";
  return false;
}

}  // namespace velocity
