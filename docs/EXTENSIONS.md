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
  `storage.session`/`managed`, plus device APIs Chrome limits to apps
  (`usb`, `hid`, `serial`, `bluetooth*`, `socket`).
- **Exercised by real extensions (stage 5, see the compatibility table):**
  `declarativeNetRequest` (uBlock Origin Lite), `webRequest` +
  `webRequestBlocking` in MV2 (uBlock Origin from Firefox Add-ons),
  `i18n.getAcceptLanguages` (Google Translate; it crashed before the
  `intl.accept_languages` pref was registered).
- **`storage.sync`** (stage 5): there's no account sync, so it's kept on
  this computer only (profile folder "Sync Extension Settings", Chrome's
  sync quotas: 100 KB, 8 KB per item, 512 items), never uploaded.
  `engine/extensions/browser/sync_storage.*`. Dark Reader's settings
  failed without it.

APIs that live only in `//chrome` (not available; calling them finds
`chrome.tabs` etc. undefined):

- Browser UI: `tabGroups`, `sidePanel`, `omnibox`. (`tabs`,
  `windows`, `action` and `contextMenus` are provided by VELOCITY since
  stage 3, see below; `browserAction` / `pageAction` in MV2 are served by
  `action` since stage 5; `commands` since stage 5: `getAll` and
  `onCommand`, but VELOCITY doesn't bind extension shortcuts yet, so every
  command reports no shortcut and `onCommand` never fires.)
- Browser data: `bookmarks`, `history`, `downloads`, `sessions`,
  `topSites`, `browsingData`, `readingList`, `contentSettings`, `privacy`,
  `fontSettings`.
- Other: `identity`, `debugger`,
  `pageCapture`, `tabCapture`, `desktopCapture`, `tts`, `gcm`,
  `declarativeContent`. (`webNavigation` and `extension` are provided
  since stage 5, below.)
- Permissions `//extensions` registers but only `//chrome` defines
  (`clipboardRead`, `clipboardWrite`, `crashReportPrivate`,
  `lockWindowFullscreenPrivate`, `newTabPageOverride`): asking for one
  hit a DCHECK and crashed the browser (Bitwarden asks for
  `clipboardRead`). Since stage 5 they're defined as unavailable: the
  extension loads without them and its card lists them under "Not
  available in VELOCITY". Pages and popups can still copy with
  `navigator.clipboard` on a click.
- Install: the Chrome Web Store's own install flow (`webstorePrivate`, the
  store page's "Add to Chrome"): the store only offers it to Chrome and
  its implementation lives in `//chrome`. Stage 4 installs from the store
  without it (VELOCITY's own "Add to VELOCITY" button, below), so the
  store page itself never gets an install API.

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

### How stage 5 fits

See "Firefox add-ons (stage 5)" below.

## Getting extensions from the Chrome Web Store (stage 4)

The store has no public search API and offers "Add to Chrome" only to
Chrome (through `webstorePrivate`, implemented in `//chrome`). So VELOCITY
doesn't copy the store's catalogue and never gives the store page an
install API. Instead:

- **velocity://store** (`browser/webui/store_*`), opened from the puzzle
  panel's **Get extensions**: a search box that opens the store's own
  search (`https://chromewebstore.google.com/search/<words>`), **Add from
  a store link** (a store link or a bare 32-letter id), the extensions
  added from the store with their versions, state and **Check for
  updates**, and what keeps it safe. Strict CSP like the other pages
  (`script-src 'self'`, no images or connections).
- **Add to VELOCITY**, a toolbar button left of the puzzle piece
  (`extensions_toolbar.*`), shown while the active tab is an extension's
  page on `chromewebstore.google.com/detail/…` (or the old
  `chrome.google.com/webstore/detail/…`). It's VELOCITY's own UI: the store
  page can't press it or see it. Clicking it starts the install and opens
  `velocity://store/?id=<id>`, which shows the progress and then moves on
  to `velocity://extensions/?id=<id>`, the approval screen. Afterwards the
  button reads "In VELOCITY" (disabled). Not in private windows.

Both go through `WebStore` (`extensions/browser/web_store.*`), owned by
`VelocityExtensionSystem` (so it's gone before the profile is):

1. Ask Google's update server
   (`https://clients2.google.com/service/update2/crx`) about the id with
   the gupdate XML protocol Chrome uses: `x=id=<id>&v=<installed or
   0.0.0.0>&uc`, `prodversion` = VELOCITY's Chromium version,
   `acceptformat=crx3`. No cookies (`CredentialsMode::kOmit`), answers
   capped at 64 KB.
2. Parse the answer with `//extensions`' `ParseUpdateManifest` (XML,
   parsed in the sandboxed data decoder). "Not in the store" / "no update"
   / a newer Chromium required are reported in plain words.
3. Download the package only from Google's hosts over https (`google.com`,
   `googleusercontent.com`, `gvt1.com`; the final URL after redirects is
   checked too), at most 256 MB, to a temporary file.
4. Verify on the extension file thread (`web_store::VerifyPackage`, using
   `//components/crx_file`): the sha256 the server announced; a CRX3 whose
   developer signature matches its contents **and** which carries the
   Chrome Web Store's publisher signature
   (`CRX3_WITH_PUBLISHER_PROOF`); and that its id is exactly the one asked
   for. Any failure is refused, deleted and logged.
5. `VelocityExtensionSystem::InstallFromStore` hands it to `CrxInstaller`
   with the same explicit format and expected id (it checks again while
   unpacking in the sandboxed utility process). New extensions arrive
   **turned off until approved** (stage 2); the extension's prefs get
   `velocity_store = "chrome-web-store"`.

**Updates.** Every 5 hours (the first check 3 minutes after start) and
on **Check for updates**, `WebStore` asks about every extension with
`velocity_store = "chrome-web-store"`, and installs newer versions through
the same steps. Stage 2's rule applies unchanged: an update asking for
more access gets `DISABLE_PERMISSIONS_INCREASE` and stays off until
re-approved ("asks for more access"); an extension you turned off stays
off. Only extensions VELOCITY itself added from the store are updated
from it: Chromium marks any extension whose manifest names Google's
update URL as "from the Web Store", so VELOCITY keeps its own record
instead (a sideloaded `.crx` can't claim store updates).

**Security log.** "Extension added (from the Chrome Web Store): off until
you approve it", "Extension updated (1.0 → 1.1)", "An extension asks for
more access and was turned off (…)", and "Refused to install an extension
(from the Chrome Web Store: <reason>)" for a wrong checksum, a missing
store signature, a different extension, or a download sent outside
Google's servers.

**Tests.** `--velocity-test-webstore=<http://127.0.0.1:port>` (developer
builds, throwaway test profiles only, loopback only) points the update
server, the package host and the store pages at a local stand-in; its
packages are checked as plain CRX3 because only Google can make the
store's publisher signature. That check is covered by unit tests with
Chromium's own store-signed test packages and by the live suite against
the real store.

## Firefox add-ons (stage 5)

**Where.** velocity://store has a **Find Firefox add-ons** search: it asks
addons.mozilla.org's public API (v5, `/api/v5/addons/search/`, no cookies,
only the search words) and shows the results in VELOCITY's page: name,
summary, users, rating, "Recommended by Mozilla", and a verdict before
anything is downloaded:

- "Should work in VELOCITY.";
- "Parts won't work in VELOCITY: it uses <permissions>…" (permissions the
  add-on declares that VELOCITY doesn't have on this build, checked
  against Chromium's own permission features, e.g. `dns`, `privacy`,
  `theme`, `sessions`) with an **Add anyway** button;
- "Can't work in VELOCITY: …" with no button (today: add-ons that require
  Firefox containers, `contextualIdentities`).

Pasting an addons.mozilla.org link in **Add from a store link**, or
clicking **Add to VELOCITY** in the toolbar on an add-on's page there,
opens velocity://store/?firefox=<slug> with that add-on's card: nothing is
added without a click on the card.

**Install path** (`web_store.*`, `firefox_addons.*`):

1. AMO's API for the add-on (by its Firefox id) → the current file's id,
   URL, size and sha256. No checksum → refused.
2. Download only from https addons.mozilla.org / *.addons.mozilla.net /
   addons.cdn.mozilla.net (the final URL after redirects too), max 256 MB,
   no cookies; sha256 must match AMO's.
3. Unzip in the sandboxed utility process (`//extensions`'
   `ZipFileInstaller`).
4. Convert on a background thread (manifest ≤ 1 MB, ≤ 20,000 files):
   - the manifest's own Firefox id must be the one asked for (else
     refused: "a different add-on");
   - Firefox-only keys dropped (`browser_specific_settings`,
     `sidebar_action`, `protocol_handlers`, `user_scripts`,
     `chrome_settings_overrides`, `chrome_url_overrides`, `omnibox`, …),
     each visible loss noted; `menus` → `contextMenus`; a version Chromium
     can't read (`1.2.3b4`) becomes `1.2.3` with `version_name` kept for
     display; SVG icons (Chromium can't decode them) dropped; keyboard
     shortcut suggestions dropped (Chromium refuses some Firefox ones,
     e.g. `F1` or more than 4, and VELOCITY doesn't bind them yet); with
     both `browser_action` and `page_action`, the toolbar one stays;
   - **`browser.*`**: `velocity_browser_shim.js` is added first to the
     background (MV2 scripts or page; an MV3 `scripts` background becomes
     a generated service worker that imports it, noted), every content
     script and every HTML page. It's Firefox's API over `chrome.*`:
     promises in MV2 too, `runtime.onMessage` listeners may reply by
     returning a promise, `menus` / `browserAction` / `pageAction` names,
     `runtime.getBrowserInfo`, and MV2 `tabs.executeScript` / `insertCSS`
     / `removeCSS` through `chrome.scripting` (files only; code strings are
     refused, as Chromium never runs them). Chromium 159 defines its own
     `browser` (plain `chrome.*` under another name, callbacks in MV2), so
     the shim replaces it in the add-on's own contexts. It also fills in
     `chrome.browserAction`, `chrome.menus` and MV2
     `chrome.tabs.executeScript` when missing (some Firefox builds call
     them on `chrome.*`). An add-on that injects scripts gets the shim as a
     content script on the hosts it already has (never more) and, in MV2,
     the `scripting` permission (listed before approval);
   - a scan of its scripts for Firefox-only APIs (sidebar, containers,
     `dns.resolve`, `filterResponseData`, theme, …) adds a plain note;
   - blockers (refused with the reason): not manifest version 2 or 3; a
     theme, dictionary or language pack; an MV3 background page; required
     Firefox containers; translation files with message names Chromium
     rejects; an unreadable version.
5. Install the prepared folder with `CrxInstaller` under a stable id:
   the manifest gets `"key" = base64(SHA-256("velocity-firefox-addon:" +
   Firefox id))`, so the add-on keeps its id across updates and reinstalls
   (and can't collide with a Chrome Web Store id). **Off until approved**
   on velocity://extensions, like everything else; its card says "From
   Firefox Add-ons" and lists "Notes from adding it".

**Manifest V2.** Most Firefox add-ons are MV2. Chromium 159's
`//extensions` still loads and runs MV2 (the switch that disables it,
`ManifestV2Handler`, only exists in `//chrome`). Checked by hand and by the
compatibility run: uBlock Origin's and Dark Reader's Firefox MV2 builds
run their background pages and work. Decision: MV2 add-ons are allowed,
with a plain note ("built for Manifest V2 … may stop working in a later
version"). Reversible: making MV2 a blocker is one line in
`firefox_addons::ConvertManifest`.

**Updates.** Every 5 hours with the Chrome Web Store ones (and on "Check
for updates"): for each Firefox add-on VELOCITY added (its source and
Firefox id are in its prefs, `velocity_store` / `velocity_store_info`),
ask AMO for its current file; a higher file id than the one installed →
the same download, checksum, conversion and install as above, as an
update. The stage 2 rule applies as for any update: one that asks for
more access is turned off until approved again (the same CrxInstaller
path as Chrome Web Store updates; the e2e suite covers an update that
keeps the same access).

**What is and isn't verified.** Checked: the package comes over https from
Mozilla's hosts and matches the sha256 Mozilla's API publishes for that
add-on; the package says it's that add-on. Not checked: Mozilla's own
signature inside the `.xpi` (`META-INF/mozilla.rsa`). So the guarantee is
"what addons.mozilla.org serves for this add-on", resting on AMO's TLS
and its API, not on an independent signature like the Chrome Web Store
path's publisher proof.

**Security log.** "Extension added (from Firefox Add-ons): off until you
approve it", updates, and every refusal ("Refused to install an
extension (from Firefox Add-ons: …)"): checksum mismatch, a different
add-on, a download outside Mozilla's servers, can't work in VELOCITY.

## Compatibility (stage 5)

`scripts/e2e/run.sh compat_live` (opt-in, needs the internet;
`COMPAT=cws` or `COMPAT=amo`) adds each extension from the real store,
approves it and checks: its background starts and what it logs, its
toolbar popup opens and renders, and where there's a simple probe, that
it does its job on a real page. "Works" = all of that including the
probe; "Runs" = installs, background up, popup renders, main job not
exercised (no accounts signed in, nothing filled). Run 2026-12-21,
Chromium 159.

**Chrome Web Store**

| Extension | Version | Result | Not available in VELOCITY / notes |
|---|---|---|---|
| uBlock Origin Lite | 2026.1218.1630 | Works (blocks an ad script) | — |
| Dark Reader | 4.9.135 | Works (darkens a light page) | `fontSettings` (font options). Leaves sites that are already dark alone (VELOCITY asks sites for dark by default). |
| Bitwarden | 2026.11.2 | Runs | `privacy`, `sidePanel`, `clipboardRead`/`clipboardWrite` |
| Proton Pass | 1.46.0 | Runs | `privacy` |
| 1Password | 8.12.50.20 | Runs (its toolbar button opened no popup in this run; not looked into) | `downloads`, `management`, `privacy` |
| Privacy Badger | 2026.9.15.2 | Runs | `privacy` (can't change WebRTC / prefetch settings) |
| SponsorBlock | 6.1.6 | Runs | — |
| Google Translate | 2.0.18 | Runs | — |
| OneTab | 2.24 | Runs | `bookmarks`, `favicon`, `readingList`, `tabGroups` |
| uBlock Origin (MV2) | — | Not offered | The store no longer serves it ("isn't available from the Chrome Web Store"); use the Firefox Add-ons build. |

**Firefox Add-ons**

| Add-on | Version | Result | Not available in VELOCITY / notes |
|---|---|---|---|
| uBlock Origin | 1.78.0 | Works (blocks an ad script) | MV2. `dns`, `privacy`; SVG icon replaced |
| Dark Reader | 4.9.137 | Works (darkens a light page) | MV2. `theme` |
| Bitwarden | 2026.11.2 | Runs | MV2. `privacy`, clipboard permissions, its sidebar |
| Proton Pass | 1.46.0 | Runs | MV3 (background scripts → service worker). `privacy` |
| Privacy Badger | 2026.9.15 | Runs | MV2. `privacy` |
| SponsorBlock | 6.1.7 | Runs | MV2 |
| Simple Translate | 3.1.0 | Runs | MV3 (background scripts → service worker) |
| OneTab | 2.25 | Runs | `bookmarks`, `tabGroups`, address-bar suggestions |
| Tree Style Tab | 4.5.2 | Refused | Needs Firefox containers; also built around Firefox's sidebar |
| Firefox Multi-Account Containers | 8.4.1 | Refused | Needs Firefox containers |

**Fixed while testing** (each found by this run): a crash when an
extension asked for `clipboardRead` (Bitwarden); a crash in
`i18n.getAcceptLanguages` (Google Translate); a crash on exit after an
extension's worker failed to start (Privacy Badger, OneTab: the profile
now stops being a valid extensions context before its services are
destroyed, as in Chrome); background workers that died on their first
line for want of `chrome.webNavigation` (Privacy Badger, password
managers), `chrome.commands` (OneTab) or `chrome.tabs.onReplaced` and the
other tab events (Privacy Badger); Bitwarden's popup blank without
`chrome.extension`; Dark Reader's settings lost without `storage.sync`;
Firefox builds: SVG icons and keyboard shortcuts Chromium refuses,
`chrome.browserAction` / `chrome.tabs.executeScript` called directly,
Chromium's own `browser` hiding the shim.

**Ported from `//chrome` in stage 5** (copied under `//velocity`, not
patched): `webNavigation` (all events but `onTabReplaced`, which VELOCITY
never needs since a suspended tab keeps its id; `getFrame`,
`getAllFrames`; same URL filters and details; private windows never
report; approval text "See the address of every page you visit"),
`commands` (see above), `extension` (`getBackgroundPage`, `getViews`,
`inIncognitoContext` always false, `isAllowedIncognitoAccess` false,
`isAllowedFileSchemeAccess`, MV2 `getURL` / `sendRequest`). The tab
events `onMoved`, `onHighlighted`, `onDetached`, `onAttached`,
`onReplaced`, `onZoomChange` and `windows.onBoundsChanged` are declared
(listeners can be added) but don't fire yet.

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
- `scripts/e2e/run.sh store` (10 checks, 3 launches) runs a local
  stand-in for the store (pages, update server, packages built by
  `scripts/e2e/crx3.mjs` with one key per extension so versions share an
  id) and checks: velocity://store's sections and its search link; "Add
  to VELOCITY" only on a store detail page; clicking it lands on the
  approval screen, off, "From the Chrome Web Store", worker not started,
  no cookies sent; "In VELOCITY" afterwards; junk links and unknown ids
  explained; a checksum mismatch and a package that's another extension
  refused, nothing installed; updates 1.0 → 1.1 (stays on) and 1.1 → 2.0
  with `tabs` (turned off, asks for more); all of it in velocity://security;
  still listed after a restart; no button in private windows. The toolbar
  button is pressed through the developer-build-only `testClickAdd`
  message.
- `scripts/e2e/run.sh firefox` (7 checks) runs a local stand-in for
  addons.mozilla.org (API v5 search and detail, add-on pages, `.xpi`
  packages zipped from `scripts/e2e/data/firefox_addon`, a Firefox-style
  MV2 add-on) and checks: search results on velocity://store with
  verdicts ("Should work", "Parts won't work… Add anyway"), no cookies,
  nothing downloaded by searching; an AMO link pasted, and "Add to
  VELOCITY" on an add-on's page, show the card first; refused: a checksum
  mismatch, an MV3 background page, a package that's another add-on,
  nothing installed; added: converted (`1.0b1` shown, MV2 and sidebar
  notes, "From Firefox Add-ons"), off, background not started; approved:
  `browser.storage` promises, a promise-returning `onMessage` listener
  answering the content script, `runtime.getBrowserInfo`,
  `tabs.executeScript` of a file (with `browser.*` inside it),
  `browserAction` badge, the options page with `browser.*`; update to a
  newer AMO file stays on; all of it in velocity://security.
- `scripts/e2e/run.sh compat_live` (opt-in, internet): the compatibility
  run above.
- `scripts/e2e/run.sh store_live` (opt-in, needs the internet) adds uBlock
  Origin Lite from the real store through the paste-a-link form: Google's
  package with its publisher signature verified, installed off.
- By hand: `scripts/manual/demo_extension` (a badge with a visit count) and
  `scripts/manual/pack_crx.mjs` (signed / tampered packages); steps in
  `ROADMAP.md`, Phase 5.
- `velocity_unittests`: `VelocityExtensionsClientTest.*` (permission-increase
  rules, `velocity://` pages unscriptable, no allowlist/`chrome://` access),
  `PermissionSummaryTest.*` (plain-language descriptions, site lists,
  what an approval covers), `ContextMenusTest.*` (which items show for
  which right-click, URL patterns, saved items),
  `ExtensionNavigationTargetTest.*` (what extensions may open),
  `NotificationText.ExtensionsAreNamedLikeSites`, `WebStoreTest.*` and
  `FirefoxAddonsTest.*` (AMO answers, stable ids, URLs and allowed
  hosts, permission verdicts, version conversion, manifest conversion,
  blockers, the shim in pages and for injected scripts, SVG icons and
  shortcuts).
