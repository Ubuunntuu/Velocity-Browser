// Content script (isolated world). Marks the page, then asks the service
// worker for a reply and writes it where the e2e test (page world) can read it.
const secretOnlyInContentWorld = 'not visible to the page';
window.__velocityContentSecret = secretOnlyInContentWorld;
document.documentElement.dataset.velocityExt = 'injected';
document.documentElement.dataset.velocityExtApis =
    [typeof chrome.runtime?.sendMessage, typeof chrome.storage?.local].join(',');
chrome.runtime.sendMessage({type: 'ping'}).then(
    (r) => { document.documentElement.dataset.velocityReply = JSON.stringify(r); },
    (e) => { document.documentElement.dataset.velocityReply = 'error: ' + e.message; });
