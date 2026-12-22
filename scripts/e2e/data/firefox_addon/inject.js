// Run by tabs.executeScript: returns whether browser.* is here too.
typeof browser === 'object' && typeof browser.runtime.sendMessage === 'function'
    ? 'browser.* present' : 'no browser.*';
