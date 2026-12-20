chrome.runtime.sendMessage({type: 'visit'}).then((r) => {
  const badge = document.createElement('div');
  badge.textContent = `Demo extension: page ${r.visits} (count kept by its service worker)`;
  badge.style.cssText = 'position:fixed;right:12px;bottom:12px;z-index:2147483647;' +
      'background:#1d4ed8;color:#fff;font:13px sans-serif;padding:6px 10px;border-radius:6px';
  document.documentElement.appendChild(badge);
  setTimeout(() => badge.remove(), 6000);
});
