browser.storage.local.get('pinged').then((r) => {
  document.getElementById('out').textContent = 'stored: ' + (r.pinged || 'nothing');
});
