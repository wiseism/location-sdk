'use strict';

// Validate the attended HTML page dumped by headless Chromium for PC Web and
// mobile Web profiles. Checks that the attendance UI rendered, the WASM
// AttendanceService returned the expected result, and the resolved street
// address (not raw coordinates) is displayed in the record card and log.
// Usage: node check_attendance_dom.cjs <pc|mobile> <dom.html> <expectedResult> <expectedAddress>

const fs = require('fs');
const assert = require('assert');

function decodeEntities(text) {
  return text
    .replace(/&lt;/g, '<')
    .replace(/&gt;/g, '>')
    .replace(/&quot;/g, '"')
    .replace(/&#39;/g, "'")
    .replace(/&amp;/g, '&');
}

function readAttr(tag, name) {
  const match = tag.match(new RegExp('\\s' + name + '="([^"]*)"'));
  return match ? decodeEntities(match[1]) : null;
}

function main() {
  const profile = process.argv[2];
  const domPath = process.argv[3];
  const expectedResult = process.argv[4];
  const expectedAddress = process.argv[5];
  assert.ok(['pc', 'mobile'].includes(profile) && domPath && expectedResult && expectedAddress,
    'usage: check_attendance_dom.cjs <pc|mobile> <dom.html> <expectedResult> <expectedAddress>');

  const dom = fs.readFileSync(domPath, 'utf8');
  const appTagMatch = dom.match(/<div[^>]*id="app"[^>]*>/);
  assert.ok(appTagMatch, `app root missing in ${domPath}; DOM preview: ${dom.slice(0, 400)}`);
  const tag = appTagMatch[0];
  const ready = readAttr(tag, 'data-ready');
  const result = readAttr(tag, 'data-result');
  const address = readAttr(tag, 'data-address');
  const addressResolved = readAttr(tag, 'data-address-resolved');
  const error = readAttr(tag, 'data-error');
  assert.strictEqual(ready, 'done', `attendance UI did not finish (ready=${ready}, error=${error})`);
  assert.strictEqual(result, expectedResult, `unexpected attendance result (error=${error})`);
  assert.strictEqual(addressResolved, 'true', 'address was not resolved to a street address');
  assert.strictEqual(address, expectedAddress, `unexpected address: ${address}`);
  assert.ok(!/^\s*-?\d+(?:\.\d+)?\s*,\s*-?\d+(?:\.\d+)?\s*$/.test(address),
    'address still looks like raw coordinates');

  // Verify the aligned Android-style UI sections and displayed address text exist.
  const decoded = decodeEntities(dom);
  ['考勤打卡', '点击打卡', '办公地点', '当前距办公点', '定位示意', '定位地址：',
    '打卡记录', '纯文本记录 · attendance.log', '考勤设置', '保存设置'].forEach((marker) => {
    assert.ok(decoded.includes(marker), `missing UI marker: ${marker}`);
  });
  const expectedPrefix = '地址 ' + expectedAddress;
  assert.ok(decoded.includes(expectedPrefix), `record card does not show street address: ${expectedPrefix}`);
  const expectedStatusText = expectedResult === 'SUCCESS' ? '打卡成功' : '不在范围';
  assert.ok(decoded.includes(expectedStatusText), `record status text missing: ${expectedStatusText}`);
  assert.ok(decoded.includes('address=' + expectedAddress), 'raw attendance.log does not contain street address');

  // Profile / responsive layout checks.
  const viewport = readAttr(tag, 'data-viewport') || '';
  const [widthStr] = viewport.split('x');
  const width = parseInt(widthStr, 10);
  const appWidth = parseInt(readAttr(tag, 'data-app-width') || '0', 10);
  const ua = readAttr(tag, 'data-user-agent') || '';
  const dpr = parseFloat(readAttr(tag, 'data-dpr') || '1');
  if (profile === 'pc') {
    assert.ok(width >= 1000, `PC viewport too narrow: ${viewport}`);
    assert.ok(!/Mobile/i.test(ua), `PC profile got mobile UA: ${ua}`);
    assert.ok(appWidth > 0 && appWidth <= 480, `PC centered phone-style app too wide: ${appWidth}`);
  } else {
    assert.ok(width <= 500, `mobile viewport too wide: ${viewport}`);
    assert.ok(/Mobile/i.test(ua), `mobile profile missing Mobile UA: ${ua}`);
    assert.ok(dpr >= 2, `mobile DPR not applied: ${dpr}`);
    assert.ok(appWidth >= 350, `mobile app width too small: ${appWidth}`);
  }

  console.log(`Attendance UI regression (${profile}) PASSED: result=${result}, address=${address}`);
}

main();