#include "velocity/extensions/browser/sync_storage.h"

#include <utility>

#include "base/check.h"
#include "components/value_store/value_store.h"
#include "components/value_store/value_store_factory.h"
#include "extensions/browser/api/storage/backend_task_runner.h"
#include "extensions/browser/api/storage/settings_namespace.h"
#include "extensions/browser/api/storage/value_store_util.h"
#include "extensions/common/api/storage.h"
#include "extensions/common/extension.h"

namespace velocity {

namespace sync_api = extensions::api::storage::sync;
namespace util = extensions::value_store_util;

LocalSyncValueStoreCache::LocalSyncValueStoreCache(
    scoped_refptr<value_store::ValueStoreFactory> factory)
    : factory_(std::move(factory)),
      quota_{static_cast<size_t>(sync_api::QUOTA_BYTES),
             static_cast<size_t>(sync_api::QUOTA_BYTES_PER_ITEM),
             static_cast<size_t>(sync_api::MAX_ITEMS)} {}

LocalSyncValueStoreCache::~LocalSyncValueStoreCache() {
  DCHECK(extensions::IsOnBackendSequence());
}

void LocalSyncValueStoreCache::RunWithValueStoreForExtension(
    StorageCallback callback,
    scoped_refptr<const extensions::Extension> extension) {
  DCHECK(extensions::IsOnBackendSequence());
  std::move(callback).Run(GetStorage(extension.get()));
}

void LocalSyncValueStoreCache::DeleteStorageSoon(
    const extensions::ExtensionId& extension_id) {
  DCHECK(extensions::IsOnBackendSequence());
  stores_.erase(extension_id);
  for (util::ModelType type :
       {util::ModelType::APP, util::ModelType::EXTENSION}) {
    util::DeleteValueStore(extensions::settings_namespace::SYNC, type,
                           extension_id, factory_);
  }
}

value_store::ValueStore* LocalSyncValueStoreCache::GetStorage(
    const extensions::Extension* extension) {
  auto it = stores_.find(extension->id());
  if (it != stores_.end()) return it->second.get();
  auto store = std::make_unique<extensions::SettingsStorageQuotaEnforcer>(
      quota_,
      util::CreateSettingsStore(extensions::settings_namespace::SYNC,
                                extension->is_app() ? util::ModelType::APP
                                                    : util::ModelType::EXTENSION,
                                extension->id(), factory_));
  value_store::ValueStore* raw = store.get();
  stores_[extension->id()] = std::move(store);
  return raw;
}

}  // namespace velocity
