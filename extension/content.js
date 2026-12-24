(() => {
  const tab = crypto.randomUUID();
  let acknowledged = '0';
  let busy = false;
  let timer;
  let failures = 0;
  const bar = () => document.querySelector('ytmusic-player-bar');
  function report() {
    const player = bar();
    const title = player?.querySelector('yt-formatted-string.title')?.textContent?.trim() || '';
    const artist = player?.querySelector('.byline')?.textContent?.trim() || '';
    const video = document.querySelector('video');
    const playing = !!video && !video.paused && !video.ended;
    return [tab, playing ? '1' : '0', encodeURIComponent(title.slice(0, 200)),
      encodeURIComponent(artist.slice(0, 200)), acknowledged, '1'].join('\n');
  }
  function command(text) {
    const [id, action] = String(text || '').split('\t');
    if (!id || id === acknowledged) return;
    const selectors = {
      toggle: '#play-pause-button',
      next: '.next-button',
      previous: '.previous-button'
    };
    const selector = selectors[action];
    const button = selector ? bar()?.querySelector(selector) : null;
    if (!button || button.disabled || button.getAttribute('aria-disabled') === 'true') return;
    acknowledged = id;
    button.click();
  }
  async function sync() {
    if (busy) return;
    clearTimeout(timer);
    busy = true;
    try {
      const result = await chrome.runtime.sendMessage({ type: 'zxz-sync', body: report() });
      command(result?.command);
      failures = result?.connected ? 0 : failures + 1;
    } catch {
      failures++;
    } finally {
      busy = false;
      timer = setTimeout(sync, failures > 2 ? 10000 : 2000);
    }
  }
  document.addEventListener('play', sync, true);
  document.addEventListener('pause', sync, true);
  document.addEventListener('ended', sync, true);
  sync();
})();
