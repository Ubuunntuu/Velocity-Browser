chrome.runtime.onMessage.addListener((msg, sender, reply) => {
  if (msg?.type !== 'visit') return false;
  (async () => {
    const {visits = 0} = await chrome.storage.local.get('visits');
    await chrome.storage.local.set({visits: visits + 1});
    reply({visits: visits + 1});
  })();
  return true;
});
