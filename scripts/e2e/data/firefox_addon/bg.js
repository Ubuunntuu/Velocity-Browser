// Firefox style: browser.* promises, an onMessage listener answering with
// a promise, browserAction, menus, tabs.executeScript.
browser.runtime.onMessage.addListener(async (msg, sender) => {
  if (msg.ping) {
    await browser.storage.local.set({pinged: msg.ping});
    const got = await browser.storage.local.get('pinged');
    const info = await browser.runtime.getBrowserInfo();
    return {pong: got.pinged, browser: info.name};
  }
  if (msg.inject) {
    const r = await browser.tabs.executeScript(sender.tab.id, {file: 'inject.js'});
    return {injected: r[0]};
  }
});
browser.menus.create({id: 'e2e', title: 'E2E menu item', contexts: ['page']});
browser.browserAction.setBadgeText({text: 'FF'});
// Firefox-only, guarded (VELOCITY notes it before approval).
if (browser.sidebarAction) browser.sidebarAction.open();
