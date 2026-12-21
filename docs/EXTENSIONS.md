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
| Host / runtime delegates | `browser/velocity_extension_host_delegate.*`, `browser/velocity_runtime_api_delegate.*` | What extension pages may ask of the browser: camera/mic refused, tabs opened by extensions go to the last focused window (web pages and the extension's own pages only), no uninstall-page opening |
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
  `storage` (`local`), content scripts, MV3 background service worker,
  `scripting.executeScript` (with `activeTab`; the `scripting` permission
  itself is defined only in `//chrome`, so VELOCITY registers it since
  stage 3; before that `chrome.scripting` was undefined).
- **Present, untested:** `alarms`, `declarativeNetRequest`, `webRequest`,
  `i18n`, `permissions`, `offscreen`, `idle`, `dns`,
  `cookies`, `management`, `power`, `userScripts`, `clipboard`, `proxy`,
  `storage.sync`/`session`/`managed`, plus device APIs Chrome limits to apps
  (`usb`, `hid`, `serial`, `bluetooth*`, `socket`).

APIs that live only in `//chrome` (not available; calling them finds
`chrome.tabs` etc. undefined):

- Browser UI: `tabGroups`, `browserAction` / `pageAction` (MV2),
  `commands` (keyboard shortcuts), `sidePanel`, `omnibox`. (`tabs`,
  `windows`, `action` and `contextMenus` are provided by VELOCITY since
  stage 3, see below.)
- Browser data: `bookmarks`, `history`, `downloads`, `sessions`,
  `topSites`, `browsingData`, `readingList`, `contentSettings`, `privacy`,
  `fontSettings`.
- Other: `webNavigation`, `identity`, `debugger`,
  `pageCapture`, `tabCapture`, `desktopCapture`, `tts`, `gcm`,
  `declarativeContent`, `extension` (legacy).
- Install: the Chrome Web Store's install flow (`webstorePrivate` is
  defined in `//extensions`, but the store only offers installs to Chrome
  and its implementation of the install dialog and `.crx` download lives in
  `//chrome`; stage 4 investigates).

## Browser APIs and the toolbar button (stage 3)

`//extensions` lets an embedder add APIs through three provider interfaces,
the same way Chrome adds its own. VELOCITY uses all three; nothing in
Chromium is changed:

1. **Schemas and features** (`engine/extensions/api/`,
   `extensions/common/velocity_extensions_api_provider.*`): copies of
   Chrome's `tabs`, `windows`, `action`, `contextMenus` (JSON, pruned to
   what VELOCITY implements, so a missing function is `undefined` rather
   than a function that fails) and `notifications` (IDL) schemas, compiled
   with `//tools/json_schema_compiler`; VELOCITY's own `_api_features.json`
   / `_permission_features.json`. The provider also registers the
   `tabs`, `contextMenus` and `notifications` permissions.
2. **Functions** (`extensions/browser/api/`, registered by
   `velocity_extensions_browser_api_provider.*`): one `ExtensionFunction`
   per method, written against `VelocityWindow` and its tab strip.
   `tabs_bridge.*` gives every tab and window an id, translates between
   them and `WebContents` / `VelocityWindow`, and raises `tabs.*` /
   `windows.*` events.
3. **Renderer** (`extensions/renderer/velocity_extensions_renderer_api_provider.*`):
   `tabs.sendMessage` / `tabs.connect` (they run in the extension's process,
   over `//extensions`' messaging) and the `action.setIcon` bindings (turn
   `ImageData`/paths into bitmaps), shipped in `velocity.pak` from
   `extensions/renderer/resources/`.

| API | What works | Not (yet) |
|---|---|---|
| `tabs` | `get`, `getCurrent`, `query` (all filters), `create`, `update` (url, active, muted, pinned ignored), `remove`, `reload`, `goBack`, `goForward`, `sendMessage`, `connect`; `onCreated`, `onUpdated`, `onRemoved`, `onActivated` | `move`, `duplicate`, `discard`, `group`, `captureVisibleTab`, `detectLanguage`, zoom, `executeScript` (MV2; use `scripting`) |
| `windows` | `get`, `getCurrent`, `getLastFocused`, `getAll`, `create` (normal windows), `update` (focus, state, bounds), `remove`; `onCreated`, `onRemoved`, `onFocusChanged` | popup/panel window types, private windows |
| `action` | icon (manifest, `setIcon` with paths or `ImageData`), title, badge text and colours, popup, enable/disable, all per tab or global; `onClicked` | `openPopup`, `getUserSettings`, `onUserSettingsChanged` |
| `contextMenus` | `create`, `update`, `remove`, `removeAll`, `onClicked`; normal/checkbox/radio/separator items, sub-menus, `contexts`, `documentUrlPatterns`, `targetUrlPatterns`, `%s` for the selection; `action` (and MV2 `browser_action`/`page_action`) items on the icon's right-click menu | context `launcher`, `video`/`audio` controls; `action` items are limited to 6 at the top level (as in Chrome) |
| `notifications` | `create` (basic; `image`/`list`/`progress` shown as basic), `update`, `clear`, `getAll`, `getPermissionLevel`; `onClicked`, `onClosed` | buttons (`onButtonClicked`), `requireInteraction` only as the desktop allows |
| `activeTab` | granted to the active tab when you click the extension's icon or one of its menu items; works with `scripting` | |

What the user sees:

- **Toolbar button** (puzzle piece, right of the shield), works like
  Chrome's: a menu (a bubble) with a row per installed extension: its
  icon and name, an on/off switch and a pin button. Clicking the name does
  what clicking its toolbar icon does (popup or `action.onClicked`, and
  activeTab); for one that's waiting for approval (or asks for more) it
  opens velocity://extensions at its card instead. Turning one on that
  you turned off restores the access you already approved; turning on one
  that was never approved opens velocity://extensions, where its access is
  spelled out first. "Manage extensions" at the bottom. In a private
  window the menu only says extensions don't run there.
- **Pinned icons** next to it, one per pinned extension that's on and has
  an `action`: its icon with the badge drawn on it, tooltip = title.
  Extensions start unpinned. The pin is kept with the extension's prefs
  (`velocity_pinned` in its ExtensionPrefs entry), so it survives a
  restart and goes away when the extension is removed; turning it off
  keeps it. Clicking opens its popup in a bubble (an `ExtensionHost` of
  type `kExtensionPopup`, sized to its page, 25×25 to 800×600) under the
  icon, or under the puzzle button when it isn't pinned, or sends
  `action.onClicked`.
- **Right-click on an icon or a menu row**: the extension's name (a
  header), its `contextMenus` items for `action`, Pin to toolbar / Unpin
  from toolbar, Turn off (Turn on), Manage extension (velocity://extensions
  scrolled to its card, `?id=<id>`), Remove… (asks in a small dialog
  first; logged in velocity://security like removals on the page).
- **Right-click menu on pages** (VELOCITY had none before): open / copy
  link, open / copy image address, cut / copy / paste / select all, back /
  forward / reload, then extensions' items (a sub-menu per extension with
  more than one).
- **Notifications** go through VELOCITY's desktop notifications (title,
  message, the extension's name, its icon decoded in a sandboxed process);
  clicking them reaches the extension.

Rules (on top of stages 1–2):

- New permissions in plain language on the approval screen: "See the
  address and title of every open tab" (`tabs`), "Add items to the menu you
  get when you right-click a page" (`contextMenus`), "Show notifications on
  your desktop" (`notifications`), "Read and change the current page, but
  only after you click the extension or its menu item" (`activeTab`).
- Without `tabs` (or access to the site), `url`, `title`, `favIconUrl` and
  `pendingUrl` are left out of tab objects, and `tabs.query` can't filter
  on them, as in Chrome.
- Extensions only see regular windows of the profile they're installed in:
  never private windows, their tabs or their menus. Tabs parked in another
  workspace aren't listed either.
- `velocity://` pages are listed with their `velocity://` address (never
  `chrome://`), but extensions still can't script them, and no extension
  menu items appear there. `tabs.create` / `tabs.update` / `windows.create`
  only open web pages, `about:blank` and the extension's own pages;
  `action.setPopup` only accepts the extension's own pages.
- Context-menu items are kept per profile with the extension's settings
  (MV3 workers create them once, on install) and cleared on update; at most
  1000 per extension; at most 100 notifications at once per extension.

### How stages 4–5 fit

- **Store page (stage 4)**: velocity://store, opened from the toolbar
  button's menu (a "Get extensions…" row next to "Manage extensions" in
  `ExtensionsMenuView`). "Add to
  VELOCITY" on a Chrome Web Store page or a pasted CWS link downloads the
  CRX from Google's update server, checks it with the same CRX3 verifier,
  and hands it to `VelocityExtensionSystem::InstallCrx`, so it lands on
  the same approval screen. Auto-update reuses `//extensions`' updater;
  an update asking for more is already turned off until re-approved
  (stage 2).
- **Firefox add-ons (stage 5)**: AMO's public API, `.xpi` checked against
  its sha256, unpacked through the same sandboxed unpacker. Firefox-only
  APIs (`browser.*` with no Chrome counterpart) are listed under "not
  available in VELOCITY" on the approval screen, like Chrome-only
  permissions today.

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
- `scripts/e2e/run.sh extension_apis` (29 checks, 4 launches) loads
  `scripts/e2e/data/api_extension` (action with popup, `tabs`,
  `contextMenus`, `notifications`, `activeTab`, `scripting`) and checks:
  the new permissions are explained before approval and nothing runs;
  the puzzle menu lists it (waiting, can't be pinned), then on but
  unpinned (no icon) after approval; its icon menu (header, Pin, Turn
  off, Manage extension, Remove…) and pinning puts the icon on the
  toolbar; the popup opens under the icon when pinned and under the puzzle
  button when not; `contextMenus` items for `action` only on the icon menu
  (label `&` kept), clicking one reaches `onClicked` with the tab; "Manage
  extension" opens velocity://extensions with its card highlighted; the
  real puzzle-menu bubble opens, rebuilds on pin changes and closes; `tabs` create / query / update /
  remove with all four events, `velocity://` URLs never shown as
  `chrome://`; only web pages and the extension's own pages can be opened;
  `windows` getAll / create / remove with events, private windows refused;
  badge text / colour / title global and per tab; `setIcon` with
  `ImageData`; no page access before a click, access after it (activeTab +
  `scripting.executeScript`); the popup opens over the page and
  `window.close()` closes it; `tabs.sendMessage` and `tabs.connect` reach
  the page, `sender.tab` is set; `action.onClicked` without a popup;
  context-menu items per context (page, link, selection), clicks with
  checkbox state, update / remove; no extension items on `velocity://`
  pages; notifications on the (fake) desktop service with the extension
  named, click → `onClicked`, `clear()` closes; turning it off removes its
  icon and menu items (the pin stays); nothing of a private window is
  visible to it, and its toolbar shows nothing; after a restart the pinned
  icon is back; Remove… from the icon menu removes it and its pin and is
  logged; added again, it's unpinned and waiting for approval. The
  toolbar and right-click menu are driven through developer-build-only
  messages on velocity://extensions (`testToolbar`, `testToggleMenu`,
  `testClickAction`, `testIconMenu`, `testIconCommand`, `testMenuItems`,
  `testClickMenuItem`), registered only when test
  automation is running.
- By hand: `scripts/manual/demo_extension` (a badge with a visit count) and
  `scripts/manual/pack_crx.mjs` (signed / tampered packages); steps in
  `ROADMAP.md`, Phase 5.
- `velocity_unittests`: `VelocityExtensionsClientTest.*` (permission-increase
  rules, `velocity://` pages unscriptable, no allowlist/`chrome://` access),
  `PermissionSummaryTest.*` (plain-language descriptions, site lists,
  what an approval covers), `ContextMenusTest.*` (which items show for
  which right-click, URL patterns, saved items),
  `ExtensionNavigationTargetTest.*` (what extensions may open) and
  `NotificationText.ExtensionsAreNamedLikeSites`.
