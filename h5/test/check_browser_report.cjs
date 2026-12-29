'use strict';

// Parse the DOM dumped by headless Chromium for a PC Web or mobile Web profile,
// validate the browser environment + trajectory regression result, then persist
// the JSON report as a CI artifact.
// Usage: node check_browser_report.cjs <pc|mobile> <dom.html> <report.json>

const fs = require('fs');
const path = require('path');
const assert = require('assert');

function decodeEntities(text) {
  return text
    .replace(/&lt;/g, '<')
    .replace(/&gt;/g, '>')
    .replace(/&quot;/g, '"')
    .replace(/&#39;/g, "'")
    .replace(/&amp;/g, '&');
}

function main() {
  const profile = process.argv[2];
  const domPath = process.argv[3];
  const reportPath = process.argv[4];
  assert.ok(['pc', 'mobile'].includes(profile) && domPath && reportPath,
    'usage: node check_browser_report.cjs <pc|mobile> <dom.html> <report.json>');

  const dom = fs.readFileSync(domPath, 'utf8');
  const match = dom.match(/<pre id="report">([\s\S]*?)<\/pre>/);
  assert.ok(match, `report block missing in ${domPath}; DOM preview: ${dom.slice(0, 400)}`);
  const rawText = decodeEntities(match[1]).trim();
  let report;
  try {
    report = JSON.parse(rawText);
  } catch (err) {
    throw new Error(`report JSON parse failed (${err.message}); raw text: ${rawText.slice(0, 400)}`);
  }

  console.log(JSON.stringify(report, null, 2));
  assert.strictEqual(report.passed, true,
    `browser trajectory regression failed: ${JSON.stringify(report.failures || report.error || report)}`);
  assert.ok(report.environment, 'environment block missing');
  assert.ok(report.filtered && report.limits, 'metrics block missing');
  assert.ok(report.filtered.rmse2d <= report.limits.rmse2d, 'RMSE gate not satisfied');
  assert.ok(report.filtered.cep50 <= report.limits.cep50, 'CEP50 gate not satisfied');
  assert.ok(report.filtered.cep95 <= report.limits.cep95, 'CEP95 gate not satisfied');
  assert.ok(report.filtered.maxError <= report.limits.maxError, 'max error gate not satisfied');

  const env = report.environment;
  if (profile === 'pc') {
    assert.ok(env.innerWidth >= 1000, `PC Web viewport too narrow: ${env.innerWidth}`);
    assert.ok(!/Mobile/i.test(env.userAgent), `PC Web profile got mobile user agent: ${env.userAgent}`);
  } else {
    assert.ok(env.innerWidth <= 500, `mobile Web viewport too wide: ${env.innerWidth}`);
    assert.ok(/Mobile/i.test(env.userAgent), `mobile Web profile missing Mobile UA: ${env.userAgent}`);
    assert.ok(env.devicePixelRatio >= 2, `mobile Web DPR not applied: ${env.devicePixelRatio}`);
  }

  const out = path.resolve(reportPath);
  fs.mkdirSync(path.dirname(out), { recursive: true });
  fs.writeFileSync(out, JSON.stringify(report, null, 2) + '\n', 'utf8');
  console.log(`Browser trajectory regression (${profile}) PASSED`);
}

main();