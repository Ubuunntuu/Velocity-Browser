// Records every event it gets in chrome.storage.local ("events"), so the
// e2e suite can read them even if the worker was restarted in between.
let chain = Promise.resolve();
function record(type, data) {
  chain = chain.then(async () => {
    const {events = []} = await chrome.storage.local.get('events');
    events.push({type, ...data, at: Date.now()});
    await chrome.storage.local.set({events});
  });
  return chain;
}
self.events = async () => { await chain; return (await chrome.storage.local.get('events')).events ?? []; };

chrome.runtime.onInstalled.addListener(() => {
  chrome.contextMenus.create({id: 'page-item', title: 'API test: page', contexts: ['page']});
  chrome.contextMenus.create({id: 'link-item', title: 'API test: link', contexts: ['link']});
  chrome.contextMenus.create({id: 'sel-item', title: 'Look up "%s"', contexts: ['selection']});
  chrome.contextMenus.create({id: 'check-item', title: 'Remember', type: 'checkbox',
                              contexts: ['page'], checked: false});
});

chrome.tabs.onCreated.addListener((t) => record('tabs.onCreated', {tabId: t.id, url: t.pendingUrl ?? t.url}));
chrome.tabs.onUpdated.addListener((id, info, t) => {
  if (info.status === 'complete') record('tabs.onUpdated', {tabId: id, url: t.url, title: t.title});
});
chrome.tabs.onRemoved.addListener((id, info) => record('tabs.onRemoved', {tabId: id, windowId: info.windowId}));
chrome.tabs.onActivated.addListener((info) => record('tabs.onActivated', info));
chrome.windows.onCreated.addListener((w) => record('windows.onCreated', {windowId: w.id}));
chrome.windows.onRemoved.addListener((id) => record('windows.onRemoved', {windowId: id}));
chrome.action.onClicked.addListener((t) => record('action.onClicked', {tabId: t.id, url: t.url}));
chrome.contextMenus.onClicked.addListener((info, t) =>
  record('contextMenus.onClicked', {menuItemId: info.menuItemId, checked: info.checked,
                                    selectionText: info.selectionText, linkUrl: info.linkUrl,
                                    pageUrl: info.pageUrl, tabId: t?.id}));
chrome.notifications.onClicked.addListener((id) => record('notifications.onClicked', {id}));
chrome.notifications.onClosed.addListener((id, byUser) => record('notifications.onClosed', {id, byUser}));
chrome.runtime.onMessage.addListener((msg, sender, reply) => {
  if (msg?.type === 'popupOpened') record('popupOpened', {url: msg.url});
  if (msg?.type === 'fromPage') {
    record('fromPage', {tabId: sender.tab?.id, url: sender.tab?.url});
    reply({ok: true});
  }
});
