// vpad WS 延迟 A/B 量化：node tools/vpad-latency.js http://<设备IP>/vpad
// 需要 playwright；页面需为本次固件（带 vpadPing/vpadBench/vpadState）。
const { chromium } = require('playwright');

(async () => {
  const url = process.argv[2];
  if (!url) {
    console.error('usage: node tools/vpad-latency.js http://<device-ip>/vpad');
    process.exit(1);
  }
  const browser = await chromium.launch({ headless: true });
  const page = await (await browser.newContext({ viewport: { width: 800, height: 390 } })).newPage();
  await page.goto(url, { waitUntil: 'load', timeout: 15000 });
  await page.waitForFunction(() => window.vpadState &&
    document.getElementById('status').textContent === 'connected', null, { timeout: 10000 });

  const tap = await page.evaluate(async () => {
    const key = (t, k) => document.dispatchEvent(new KeyboardEvent(t, { key: k, bubbles: true }));
    key('keydown', 'i'); key('keyup', 'i');
    const immediate = await vpadState();
    await new Promise(r => setTimeout(r, 250));
    return { immediate, after250ms: await vpadState() };
  });
  console.log('短按锁存:', JSON.stringify(tap), '(期望 immediate=512, after250ms=0)');

  const rows = [];
  for (const [label, nodelay, ps] of [['优化后', 1, 0], ['基线', 0, 1], ['优化后复测', 1, 0]]) {
    await page.evaluate(([a, b]) => { vpadBench(a, b); vpadReset(); }, [nodelay, ps]);
    await page.waitForTimeout(300);
    await page.evaluate(() => document.dispatchEvent(new KeyboardEvent('keydown', { key: 'i', bubbles: true })));
    const s = await page.evaluate(() => new Promise(res => vpadPing(60, res)));
    await page.evaluate(() => document.dispatchEvent(new KeyboardEvent('keyup', { key: 'i', bubbles: true })));
    rows.push({ label, n: s.n, rtt: s.rtt, dev: s.dev });
  }
  console.table(rows.map(r => ({
    配置: r.label, 样本: r.n,
    'RTT p50(ms)': r.rtt.p50.toFixed(1), 'RTT p95(ms)': r.rtt.p95.toFixed(1), 'RTT max(ms)': r.rtt.max.toFixed(1),
    '设备 p50(us)': r.dev.p50, '设备 p95(us)': r.dev.p95,
  })));
  await browser.close();
})();
