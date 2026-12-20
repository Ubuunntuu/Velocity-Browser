# Extensions in VELOCITY

How VELOCITY runs browser extensions without patching Chromium, what works
today, and how the missing pieces will be added. Status per item lives in
`ROADMAP.md`; this file explains the design.

**VELOCITY does not claim Chrome extension compatibility.** Only what is
listed as tested below has been shown to work.

## How it's built (stage 1)

Chromium splits extension support in two layers:

- `//extensions`: the extension platform itself. Loading and validating
  extensions, the registry, permissions, `chrome-extension://` loading,
  content scripts, MV3 service workers, events, and the APIs that don't
  need a browser UI. Designed to be embedded; it talks to the embedder
  through a few interfaces.
- `//chrome`: Chrome's browser on top of that. Tabs, windows, the toolbar
  button, context menus, the Web Store, Chrome's install UI, sync,
  enterprise policy. Can't be used without pulling in the whole of Chrome.

VELOCITY embeds `//extensions` only. Chrome's old reference embedder
(`extensions/shell`, "app_shell") no longer exists in Chromium 159, so
Chrome's own implementations are the reference. VELOCITY's side lives in
`engine/extensions/`:

| Piece | File | Role |
| --- | --- | --- |
| ExtensionsClient | `common/velocity_extensions_client.*` | Which APIs exist (only `//extensions`' own), which pages are off limits (all `velocity://` pages), no command-line Web Store override |
| Permission check | `common/velocity_permission_message_provider.*` | Whether an update asks for more than was granted; one message per permission so run-time requests always reach the (declining) prompt |
| Plain-language access + approval rule | `common/permission_summary.*` | What an extension can do in sentences; what the user approved and whether it still covers what the extension asks for |
| Extensions page | `../browser/webui/extensions_ui.*` | velocity://extensions (stage 2) |
| Utility services | `../utility/velocity_content_utility_client.*` | Runs the unzip service that unpacks `.crx` files in a sandboxed process |
| ExtensionsBrowserClient | `browser/velocity_extensions_browser_client.*` | How profiles relate; private profiles never run extensions |
| ExtensionSystem | `browser/velocity_extension_system.*` | Per-profile owner of the registry, stores, script manager; loads installed extensions off the UI thread at startup; uninstall deletes the extension's stored data; the approval rule, `.crx` installs, approve/turn off/remove |
| API client | `browser/velocity_extensions_api_client.*` | Messaging delegate (native messaging refused, private windows can't connect); a Web Store delegate that refuses everything, and the store's `webstorePrivate.*` functions replaced with "not supported" (they'd reach Chrome-only install code) |
| Host / runtime delegates | `browser/velocity_extension_host_delegate.*`, `browser/velocity_runtime_api_delegate.*` | What extension pages may ask of the browser: camera/mic refused, tab opening dropped (until stage 3), no uninstall-page opening |
| Content hooks | `browser/extension_content_hooks.*` | The `ContentBrowserClient` hooks (`chrome-extension://` loaders, process map, browser↔page interfaces, webRequest/DNR proxy) |
| Renderer client | `renderer/velocity_extensions_renderer_client.*` | Sets up `//extensions`' renderer Dispatcher (bindings for content scripts, extension pages, extension workers) |

Rules it keeps:

- Sandbox, Site Isolation and certificate checks are unchanged. Each
  extension runs in its own renderer process, like Chrome.
- No extension can script `velocity://` pages or other extensions'
  pages. The switches that would allow it (`--extensions-on-chrome-urls`,
  `--extensions-on-extension-urls`, `--allowlisted-extension-id`,
  `--disable-extensions-file-access-check`) are refused at startup.
- Private windows never run extensions: no content scripts, no events,
  no shared storage. There is no "allow in private" switch yet.
- Camera and microphone requests from extension pages are refused
  (deny-by-default until extension pages get a real prompt).
- VELOCITY's own ad and tracker blocking runs as before. Extensions'
  `webRequest` / `declarativeNetRequest` proxy sits in front of it only
  while an extension actually uses those APIs.
- There is no `--load-extension` switch: extensions are added on
  velocity://extensions. Developer builds have
  `--velocity-test-load-extension=<dir>` and `--velocity-test-pick-file=<file>`
  (the e2e suite's stand-in for the file dialog), honoured only for
  throwaway test profiles (like the test-automation port); release builds
  don't contain them. Extensions added either way still start turned off.

Things `//extensions` needs that Chrome sets up outside it (found the hard
way, each was a startup or runtime crash): the `chrome-extension` scheme in
content's standard/secure/service-worker/CORS/CSP-bypass scheme lists; the
`ExtensionPrefs`, `PermissionsManager` and `RuntimeAPI` profile prefs
(registered next to the keyed-service prefs); a `MessagingDelegate`; a
`WebstorePrivateAPIDelegate`. The `ExtensionsClient` must be installed
before anything asks for it (`ExtensionsClient::Get()` DCHECKs when unset).

## Managing extensions (stage 2)

`velocity://extensions` (`browser/webui/extensions_ui.*`,
`extensions_resources.h`) lists every installed extension with:

- its state: **On**, **Waiting for your approval** (never approved),
  **Asks for more access** (an update wants more than was approved), **Off**
  (approved, turned off by the user);
- what it can do, in plain language (`common/permission_summary.*`): the
  websites it can read and change ("every website" for `<all_urls>` and
  `*://*/*`; content-script sites count), one sentence per API permission
  ("Run on a schedule", "Store its own data on this computer"), and the
  permissions VELOCITY doesn't support (Chrome-only APIs such as `tabs`),
  so the user knows parts won't work;
- buttons: Approve and turn on / Turn on, Turn off, Reload (folders),
  Remove (two clicks; deletes its data);
- "Load from folder…" (a folder picker; no developer mode switch) and
  "Install .crx file…".

**Deny-by-default.** Nothing an extension ships runs until the user
approves it on that page. `VelocityExtensionSystem` keeps the approval
(API permission names and site patterns) in the extension's prefs
(`velocity_approved`) and applies one rule everywhere an extension is
added (new install, update, reload, startup): no approval → disabled
(`DISABLE_USER_ACTION`); approval doesn't cover what the extension now
asks for → disabled (`DISABLE_PERMISSIONS_INCREASE`) and the page shows
the new access. Broader approved patterns cover narrower requests
(`https://*.example.com/*` covers `https://news.example.com/*`).
`chrome.permissions.request()` (optional permissions at run time) is
answered "no" until there's an in-page prompt: the message provider
reports every permission, so `//extensions` never skips the prompt, and
the prompt VELOCITY returns always declines.

**Signed `.crx` files.** `InstallCrx` first verifies the file with
`//components/crx_file` (`crx_file::Verify`, CRX3, off the UI thread) and
refuses anything malformed or whose signature doesn't match, with the
reason in plain language. Then `//extensions`' `CrxInstaller` verifies it
again, unpacks it in a sandboxed utility process (the unzip service,
registered by `utility/velocity_content_utility_client.*`) and installs it
turned off. The extension id comes from the signing key, so a later file
with the same id must be signed by the same key. VELOCITY doesn't check
installed files against Web Store hashes afterwards (content verification
needs the store's signatures; `NoContentVerification`).

**Security log.** velocity://security lists: extension added (from a
folder / signed package), install refused (why), turned on (with its
access), turned off, removed, and "asks for more access and was turned off"
(with what's new). The extension's name goes in the host column.

## Which APIs live where

APIs that exist with `//extensions` alone (available in VELOCITY as of
stage 1; only those marked "tested" have been shown to work):

- **Tested (e2e):** `runtime` (messaging, `onInstalled`, `getPlatformInfo`),
  `storage` (`local`), content scripts, MV3 background service worker.
- **Present, untested:** `alarms`, `declarativeNetRequest`, `webRequest`,
  `scripting`, `i18n`, `permissions`, `offscreen`, `idle`, `dns`,
  `cookies`, `management`, `power`, `userScripts`, `clipboard`, `proxy`,
  `storage.sync`/`session`/`managed`, plus device APIs Chrome limits to apps
  (`usb`, `hid`, `serial`, `bluetooth*`, `socket`).

APIs that live only in `//chrome` (not available; calling them finds
`chrome.tabs` etc. undefined):

- Browser UI: `tabs`, `windows`, `tabGroups`, `action` / `browserAction` /
  `pageAction` (toolbar button + popup), `contextMenus`, `commands`
  (keyboard shortcuts), `sidePanel`, `omnibox`.
- Browser data: `bookmarks`, `history`, `downloads`, `sessions`,
  `topSites`, `browsingData`, `readingList`, `contentSettings`, `privacy`,
  `fontSettings`.
- Other: `notifications`, `webNavigation`, `identity`, `debugger`,
  `pageCapture`, `tabCapture`, `desktopCapture`, `tts`, `gcm`,
  `declarativeContent`, `extension` (legacy).
- Install: the Chrome Web Store's install flow (`webstorePrivate` is
  defined in `//extensions`, but the store only offers installs to Chrome
  and its implementation of the install dialog and `.crx` download lives in
  `//chrome`; stage 4 investigates).

## Providing the `//chrome` APIs without patching Chromium (stage 3)

`//extensions` lets an embedder add APIs through three provider
interfaces, the same way Chrome adds its own:

1. **Schema and features** (`ExtensionsAPIProvider`, common): the API's JSON/
   IDL schema, compiled with `//tools/json_schema_compiler` (GN templates in
   `json_schema_api.gni`), and its `_api_features.json` /
   `_permission_features.json` / `_manifest_features.json` entries compiled
   with `json_features.gni`. VELOCITY would keep its own copies of the
   schemas it implements under `engine/extensions/api/` (copying a schema
   file is not patching Chromium; Chrome's `chrome/common/extensions/api`
   targets can't be depended on without pulling in `//chrome`).
2. **Functions** (`ExtensionsBrowserAPIProvider`, browser): one
   `ExtensionFunction` subclass per method (`TabsQueryFunction`, ...),
   implemented against `VelocityWindow` and its tab strip, and events
   raised through `EventRouter` from window/tab observers.
3. **Renderer bindings** (`ExtensionsRendererAPIProvider`): only needed for
   APIs with custom JS bindings (e.g. `contextMenus`' click callbacks).

The toolbar button (`action`) also needs UI: a Views button per extension
in `VelocityWindow`'s toolbar and a popup bubble hosting the extension's
popup page in an `ExtensionHost`. `action`'s manifest handling and
`ExtensionAction` state are partly in `//extensions` already
(`extensions/browser/extension_action*`), which helps.

## Testing

- `scripts/e2e/run.sh extensions` (18 checks, 3 launches) loads
  `scripts/e2e/data/test_extension` and checks: it arrives off (no worker,
  no content script); velocity://extensions shows its access; approving it
  there starts it; `runtime.onInstalled` + `storage.local`; content script
  injected in an isolated world; content-script ↔ worker messaging; pages
  can't load the extension's files; no injection on `velocity://` pages,
  `file://` pages or in private windows; turn off / on; an edited manifest
  asking for more turns it off until approved; a signed `.crx` (built by
  `scripts/e2e/crx3.mjs`) installs off; a tampered one and a non-package
  are refused; removal deletes its data; the security log lists all of it;
  approvals and data survive a restart; the loosening switches are refused.
  The file dialogs are replaced by `--velocity-test-pick-file` (developer
  builds, throwaway profiles only).
- By hand: `scripts/manual/demo_extension` (a badge with a visit count) and
  `scripts/manual/pack_crx.mjs` (signed / tampered packages); steps in
  `ROADMAP.md`, Phase 5.
- `velocity_unittests`: `VelocityExtensionsClientTest.*` (permission-increase
  rules, `velocity://` pages unscriptable, no allowlist/`chrome://` access)
  and `PermissionSummaryTest.*` (plain-language descriptions, site lists,
  what an approval covers).
