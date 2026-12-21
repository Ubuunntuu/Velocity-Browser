// Shows the tab it was opened over and tells the worker it opened (the e2e
// suite checks that). The buttons are for trying it by hand.
chrome.tabs.query({active: true, currentWindow: true}).then(([tab]) => {
  document.getElementById('tab').textContent = tab?.title ?? '(none)';
  chrome.runtime.sendMessage({type: 'popupOpened', url: tab?.url ?? null});
});
document.getElementById('count').onclick = async () => {
  const n = Number(await chrome.action.getBadgeText({})) || 0;
  await chrome.action.setBadgeText({text: String(n + 1)});
};
document.getElementById('notify').onclick = () => {
  chrome.notifications.create({type: 'basic', iconUrl: 'icon32.png',
                               title: 'Hello from the API test extension',
                               message: 'Click me: the extension is told.'});
};
