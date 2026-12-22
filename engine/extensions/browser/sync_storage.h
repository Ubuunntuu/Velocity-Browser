#ifndef VELOCITY_EXTENSIONS_BROWSER_SYNC_STORAGE_H_
#define VELOCITY_EXTENSIONS_BROWSER_SYNC_STORAGE_H_

#include <map>
#include <memory>

#include "base/memory/scoped_refptr.h"
#include "extensions/browser/api/storage/settings_storage_quota_enforcer.h"
#include "extensions/browser/api/storage/value_store_cache.h"
#include "extensions/common/extension_id.h"

namespace value_store {
class ValueStoreFactory;
}

// chrome.storage.sync without sync (stage 5): VELOCITY has no account sync,
// but many extensions keep their settings in storage.sync and break without
// it (Dark Reader: '"sync" is not available'). This stores it on this
// computer only, in the profile's "Sync Extension Settings" folder, with
// Chrome's sync quotas (100 KB, 8 KB per item, 512 items) so extensions
// see the limits they were written for. Nothing is uploaded anywhere.
// Removed with the extension like storage.local.
namespace velocity {

class LocalSyncValueStoreCache : public extensions::ValueStoreCache {
 public:
  explicit LocalSyncValueStoreCache(
      scoped_refptr<value_store::ValueStoreFactory> factory);
  LocalSyncValueStoreCache(const LocalSyncValueStoreCache&) = delete;
  LocalSyncValueStoreCache& operator=(const LocalSyncValueStoreCache&) =
      delete;
  ~LocalSyncValueStoreCache() override;

  // extensions::ValueStoreCache (backend sequence):
  void RunWithValueStoreForExtension(
      StorageCallback callback,
      scoped_refptr<const extensions::Extension> extension) override;
  void DeleteStorageSoon(const extensions::ExtensionId& extension_id) override;

 private:
  value_store::ValueStore* GetStorage(const extensions::Extension* extension);

  scoped_refptr<value_store::ValueStoreFactory> factory_;
  extensions::SettingsStorageQuotaEnforcer::Limits quota_;
  std::map<extensions::ExtensionId, std::unique_ptr<value_store::ValueStore>>
      stores_;
};

}  // namespace velocity

#endif  // VELOCITY_EXTENSIONS_BROWSER_SYNC_STORAGE_H_
