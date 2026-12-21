// Records that it ran, so the suite can tell it started only after approval.
chrome.runtime.onInstalled.addListener(() => chrome.storage.local.set({ran: true}));
