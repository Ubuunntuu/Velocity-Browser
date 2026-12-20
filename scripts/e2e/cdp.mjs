// Minimal Chrome DevTools Protocol client (Node 22's built-in WebSocket).
// Used only with VELOCITY's dev-build test hook (browser/test_automation.h).
import fs from 'node:fs';

export async function connect(userDataDir, timeoutMs = 20000) {
  const portFile = `${userDataDir}/DevToolsActivePort`;
  const end = Date.now() + timeoutMs;
  while (!fs.existsSync(portFile)) {
    if (Date.now() > end) throw new Error('no DevToolsActivePort');
    await sleep(100);
  }
  const [port, path] = fs.readFileSync(portFile, 'utf8').trim().split('\n');
  const ws = new WebSocket(`ws://127.0.0.1:${port}${path}`);
  await new Promise((ok, fail) => { ws.onopen = ok; ws.onerror = fail; });
  let next = 1;
  const waiting = new Map();
  const listeners = [];
  ws.onmessage = (e) => {
    const msg = JSON.parse(e.data);
    if (msg.id && waiting.has(msg.id)) {
      const {ok, fail} = waiting.get(msg.id);
      waiting.delete(msg.id);
      msg.error ? fail(new Error(JSON.stringify(msg.error))) : ok(msg.result);
    } else {
      for (const l of listeners) l(msg);
    }
  };
  // If the browser dies, fail what's pending instead of hanging the suite.
  let closed = false;
  ws.onclose = () => {
    closed = true;
    for (const {fail} of waiting.values()) fail(new Error('browser connection closed'));
    waiting.clear();
  };
  const send = (method, params = {}, sessionId) => new Promise((ok, fail) => {
    if (closed) { fail(new Error('browser connection closed')); return; }
    const id = next++;
    waiting.set(id, {ok, fail});
    ws.send(JSON.stringify({id, method, params, sessionId}));
  });
  return {send, listeners, close: () => ws.close()};
}

export const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

// The first page target (VELOCITY's active tab), attached with its own session.
export async function attachPage(cdp) {
  const {targetInfos} = await cdp.send('Target.getTargets');
  const page = targetInfos.find((t) => t.type === 'page');
  if (!page) throw new Error('no page target');
  const {sessionId} = await cdp.send('Target.attachToTarget',
                                     {targetId: page.targetId, flatten: true});
  const tab = {
    targetId: page.targetId,
    sessionId,
    eval: async (expression) => {
      const r = await cdp.send('Runtime.evaluate',
          {expression, awaitPromise: true, returnByValue: true}, sessionId);
      if (r.exceptionDetails)
        throw new Error('page error: ' + JSON.stringify(r.exceptionDetails.exception?.description));
      return r.result.value;
    },
    url: async () => (await cdp.send('Target.getTargetInfo', {targetId: page.targetId})).targetInfo.url,
    go: async (url) => { await cdp.send('Page.navigate', {url}, sessionId); },
  };
  return tab;
}

// Polls `fn` until it returns a truthy value (or throws after timeout).
export async function until(fn, timeoutMs = 15000, what = 'condition') {
  const end = Date.now() + timeoutMs;
  let last;
  while (Date.now() < end) {
    try { last = await fn(); if (last) return last; } catch (e) { last = e.message; }
    await sleep(250);
  }
  throw new Error(`timed out waiting for ${what} (last: ${JSON.stringify(last)})`);
}
