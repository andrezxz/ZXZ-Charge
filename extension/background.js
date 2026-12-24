
const endpoint = 'http://127.0.0.1:47863/0000000000000000000000000000000000000000000000000000000000000000/sync';
chrome.runtime.onMessage.addListener((request, sender, reply) => {
  if (sender.id !== chrome.runtime.id || !sender.tab ||
      !sender.url?.startsWith('https://music.youtube.com/') ||
      request?.type !== 'zxz-sync' || typeof request.body !== 'string' ||
      request.body.length > 4096) return;
  fetch(endpoint, {
    method: 'POST',
    body: request.body,
    headers: { 'Content-Type': 'text/plain' },
    cache: 'no-store',
    signal: AbortSignal.timeout(1800)
  }).then(async response => reply({ connected: response.ok, command: response.ok ? await response.text() : '' }))
    .catch(() => reply({ connected: false, command: '' }));
  return true;
});
