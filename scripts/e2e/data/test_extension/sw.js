// Background service worker: records install time, answers pings with a
// counter kept in chrome.storage.local.
chrome.runtime.onInstalled.addListener(async (details) => {
  await chrome.storage.local.set({installedAt: Date.now(), reason: details.reason});
});

chrome.runtime.onMessage.addListener((msg, sender, reply) => {
  if (!msg || msg.type !== 'ping') return false;
  (async () => {
    const {count = 0, installedAt} = await chrome.storage.local.get(['count', 'installedAt']);
    await chrome.storage.local.set({count: count + 1});
    reply({pong: true, count: count + 1, installedAt, from: sender.url});
  })();
  return true;  // reply is async
});
