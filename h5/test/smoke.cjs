'use strict';

// Node smoke test for the Emscripten/embind WASM binding.
// Usage: node h5/test/smoke.cjs <path-to-location_sdk.js>

const path = require('path');
const assert = require('assert');

async function main() {
  const modulePath = process.argv[2];
  assert.ok(modulePath, 'usage: node smoke.cjs <path-to-location_sdk.js>');
  const createLocationSdkModule = require(path.resolve(modulePath));
  const mod = await createLocationSdkModule();

  assert.strictEqual(mod.sdkVersion(), '0.1.0');

  const engine = new mod.Engine(31.8206, 117.2272, 30.0);
  assert.strictEqual(engine.geofenceState('missing'), -1);
  assert.strictEqual(engine.addCircleFence('office', 0.0, 0.0, 20.0, 0, 0, 2.0, 2.0), true);
  assert.strictEqual(engine.geofenceState('office'), 0);

  // 30 m north of origin -> outside the 20 m circle.
  const northLat = 31.8206 + 30.0 / 111319.49;
  let est = engine.ingest(0.0, northLat, 117.2272, 30.0, 5.0, 1, 1.0);
  assert.strictEqual(est.valid, true);
  assert.strictEqual(est.accepted, true);
  assert.ok(Math.abs(est.northM - 30.0) < 0.5, `northM=${est.northM}`);
  assert.strictEqual(engine.geofenceState('office'), 1);

  // Move to origin -> inside circle, ENTER event queued.
  est = engine.ingest(2.0, 31.8206, 117.2272, 30.0, 5.0, 1, 1.0);
  assert.strictEqual(est.valid, true);
  assert.strictEqual(est.accepted, true);
  assert.strictEqual(engine.geofenceState('office'), 2);

  let events = engine.pollEvents(8);
  assert.strictEqual(events.size(), 1);
  let ev = events.get(0);
  assert.strictEqual(ev.geofenceId, 'office');
  assert.strictEqual(ev.type, 1);
  assert.ok(ev.insideProbability > 0.9, `insideProbability=${ev.insideProbability}`);
  events.delete();

  events = engine.pollEvents(8);
  assert.strictEqual(events.size(), 0, 'event queue should be drained');
  events.delete();

  // Polygon fence: origin inside square -> ENTER event.
  assert.strictEqual(
    engine.addPolygonFence('square', [-10, -10, 10, -10, 10, 10, -10, 10], 0, 0, 0.0, 0.0),
    true
  );
  est = engine.ingest(3.0, 31.8206, 117.2272, 30.0, 5.0, 1, 1.0);
  assert.strictEqual(engine.geofenceState('square'), 2);
  events = engine.pollEvents(8);
  assert.strictEqual(events.size(), 1);
  ev = events.get(0);
  assert.strictEqual(ev.geofenceId, 'square');
  assert.strictEqual(ev.type, 1);
  events.delete();

  // Outlier: 1000 m jump must be rejected and not move the filter.
  const farLat = 31.8206 + 1000.0 / 111319.49;
  est = engine.ingest(4.0, farLat, 117.2272, 30.0, 5.0, 1, 1.0);
  assert.strictEqual(est.accepted, false);
  assert.strictEqual(est.outlierRejected, true);
  assert.notStrictEqual(est.outlierReason, 0);
  assert.ok(Math.abs(est.northM) < 5.0, `northM=${est.northM}`);

  // Invalid fence polygon rejected.
  assert.strictEqual(engine.addPolygonFence('bad', [0, 0, 1, 1], 0, 0, 0.0, 0.0), false);

  engine.delete();
  console.log('H5 WASM smoke test OK');
}

main().catch((err) => {
  console.error(err);
  process.exit(1);
});