(async () => {
  const root = document.documentElement;
  try {
    const r = await browser.runtime.sendMessage({ping: 'hello'});
    const i = await browser.runtime.sendMessage({inject: true});
    root.dataset.velocityFirefox = JSON.stringify({...r, ...i});
  } catch (e) {
    root.dataset.velocityFirefox = JSON.stringify({error: String(e)});
  }
})();
