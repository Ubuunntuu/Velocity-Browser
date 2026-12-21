// Copied from Chromium 159 chrome/renderer/resources/extensions/
// action_custom_bindings.js (BSD license, The Chromium Authors).
// chrome.action.setIcon: //extensions' setIcon module turns paths and
// ImageData into bitmaps before they're sent to the browser.

const getSetIconHandler = require('setIcon').getSetIconHandler;

apiBridge.registerCustomHook(function(bindingsAPI) {
  const apiFunctions = bindingsAPI.apiFunctions;

  apiFunctions.setHandleRequest('setIcon', getSetIconHandler('action.setIcon'));
});
