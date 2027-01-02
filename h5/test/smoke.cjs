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

  assert.strictEqual(mod.sdkVersion(), '0.4.0');

  // Algorithm registry discovery and runtime plugin selection.
  const catalog = mod.algorithmCatalog();
  assert.ok(catalog.size() >= 10, `catalog size=${catalog.size()}`);
  const names = new Set();
  let defaultFilter = null;
  for (let i = 0; i < catalog.size(); i += 1) {
    const info = catalog.get(i);
    names.add(info.name);
    if (info.category === 2 && info.name === 'kalman_cv' && info.isDefault) defaultFilter = info;
  }
  catalog.delete();
  assert.ok(names.has('hampel_speed_gate'), 'catalog missing hampel_speed_gate');
  assert.ok(names.has('kalman_cv_fixed_q'), 'catalog missing kalman_cv_fixed_q');
  assert.ok(names.has('instant_geofence'), 'catalog missing instant_geofence');
  assert.ok(defaultFilter, 'catalog missing default filter kalman_cv');

  const defaults = mod.defaultPlugins();
  assert.strictEqual(defaults.outlier, 'hampel_speed_gate');
  assert.strictEqual(defaults.fusion, 'weighted_irls');
  assert.strictEqual(defaults.filter, 'kalman_cv');
  assert.strictEqual(defaults.pdr, 'weinberg_pdr');
  assert.strictEqual(defaults.geofence, 'hysteresis_sdf');

  const pluginEngine = new mod.Engine(
    31.8206, 117.2272, 30.0,
    'speed_gate', 'weighted_mean', 'kalman_cv_fixed_q', 'fixed_stride_pdr', 'instant_geofence');
  assert.strictEqual(pluginEngine.valid(), true);
  const active = pluginEngine.activePlugins();
  assert.strictEqual(active.outlier, 'speed_gate');
  assert.strictEqual(active.fusion, 'weighted_mean');
  assert.strictEqual(active.filter, 'kalman_cv_fixed_q');
  assert.strictEqual(active.pdr, 'fixed_stride_pdr');
  assert.strictEqual(active.geofence, 'instant_geofence');
  assert.strictEqual(pluginEngine.ingest(0.0, 31.8206, 117.2272, 30.0, 5.0, 1, 1.0).accepted, true);
  pluginEngine.delete();

  const badEngine = new mod.Engine(
    31.8206, 117.2272, 30.0, 'no_such_plugin', '', '', '', '');
  assert.strictEqual(badEngine.valid(), false);
  assert.ok(mod.lastError().includes('no_such_plugin'), `lastError=${mod.lastError()}`);
  badEngine.delete();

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

  // Unified client primitives: config constructor, reset/remove, NMEA/IMU and attendance result.
  const configured = new mod.Engine(
    31.8206, 117.2272, 30.0, true, 0.5, 2.0,
    'speed_gate', 'weighted_mean', 'kalman_cv_fixed_q', 'fixed_stride_pdr', 'instant_geofence');
  assert.strictEqual(configured.valid(), true);
  assert.strictEqual(configured.addCircleFence('cfg', 0.0, 0.0, 20.0, 0, 0, 0.0, 0.0), true);
  const configuredEst = configured.ingest(0.0, 31.8206, 117.2272, 30.0, 5.0, 1, 1.0);
  assert.strictEqual(configuredEst.valid, true);
  assert.strictEqual(configuredEst.accepted, true);
  assert.strictEqual(typeof configuredEst.latitudeDeg, 'number');
  assert.strictEqual(typeof configuredEst.velocityEastMps, 'number');
  let configuredEvents = configured.pollEvents(4);
  assert.strictEqual(configuredEvents.size(), 1);
  configuredEvents.delete();
  assert.strictEqual(configured.removeFence('cfg'), true);
  assert.strictEqual(configured.removeFence('cfg'), false);
  configured.reset();
  const nmeaEst = configured.ingestNmea('$GNGGA,120000.00,3149.23600,N,11713.63200,E,1,12,0.9,30.0,M,-5.0,M,,*00', 1.0);
  assert.strictEqual(typeof nmeaEst.valid, 'boolean');
  const imuEst = configured.ingestImu(1.0, 0.0, 0.0, 9.80665, 0.0, 0.0, 0.0);
  assert.strictEqual(typeof imuEst.valid, 'boolean');
  configured.delete();

  const attendance = mod.attendanceCheckInResult(
    31.8206, 117.2272, 30.0, 50.0, 'Hefei HQ', 'U1001',
    31.8206, 117.2272, 30.0, 1700000000.0, '', 5.0, 1, 1.0, 0, '安徽省合肥市蜀山区黄山路1号');
  assert.strictEqual(attendance.success, true, `attendance=${JSON.stringify(attendance)}`);
  assert.strictEqual(attendance.status, 'SUCCESS');
  assert.strictEqual(attendance.address, '安徽省合肥市蜀山区黄山路1号');
  assert.ok(Math.abs(attendance.distanceM) < 0.5, `distanceM=${attendance.distanceM}`);

  const blocked = mod.attendanceCheckInResult(
    31.8206, 117.2272, 30.0, 50.0, 'Hefei HQ', 'U1001',
    31.8206, 117.2272, 30.0, 1700000001.0, '', 5.0, 1, 0.2, 1, '安徽省合肥市蜀山区黄山路1号');
  assert.strictEqual(blocked.success, false);
  assert.strictEqual(blocked.status, 'REJECTED_INTEGRITY');
  assert.strictEqual(blocked.integrity, 'mock_location');

  // v0.5 capability plugins: correction, source policy, indoor/barometer, integrity and ex2.
  assert.strictEqual(defaults.correction, 'pass_through_correction');
  assert.strictEqual(defaults.sourcePolicy, 'strict_source_policy');
  assert.strictEqual(defaults.indoor, 'pass_through_indoor');
  assert.ok(names.has('fingerprint_indoor'), 'catalog missing fingerprint_indoor');

  const extended = new mod.Engine(
    31.8206, 117.2272, 30.0, false, 0.75, 3.0,
    'hampel_speed_gate', 'weighted_irls', 'kalman_cv', 'weinberg_pdr', 'hysteresis_sdf',
    'enu_bias_correction', 'network_fallback_policy', 'barometric_floor_indoor',
    3.0, 0.0, 1.0, 2.5, 0.7, 1.8, true, 1013.25, 3.0, 0.05);
  assert.strictEqual(extended.valid(), true, `lastError=${mod.lastError()}`);
  const extActive = extended.activePlugins();
  assert.strictEqual(extActive.correction, 'enu_bias_correction');
  assert.strictEqual(extActive.sourcePolicy, 'network_fallback_policy');
  assert.strictEqual(extActive.indoor, 'barometric_floor_indoor');
  const correctedEst = extended.ingest(0.0, 31.8206, 117.2272, 30.0, 10.0, 1, 1.0);
  assert.ok(Math.abs(correctedEst.eastM - 3.0) < 0.1, `eastM=${correctedEst.eastM}`);
  assert.strictEqual(extended.setCorrection(6.0, 0.0, 0.0, 1.0), true);
  extended.reset();
  const correctedAgain = extended.ingest(0.0, 31.8206, 117.2272, 30.0, 10.0, 1, 1.0);
  assert.ok(Math.abs(correctedAgain.eastM - 6.0) < 0.1, `eastM=${correctedAgain.eastM}`);
  assert.strictEqual(extended.setSourcePolicy(4.0, 0.6, 1.2, true), true);

  const sixMetersPressure = 1013.25 * Math.pow(1.0 - 6.0 / 44330.0, 5.255);
  const indoor = extended.ingestBarometer(0.0, sixMetersPressure, 1);
  assert.strictEqual(indoor.valid, true);
  assert.strictEqual(indoor.floor, 2);
  assert.strictEqual(indoor.indoor, true);
  assert.strictEqual(indoor.source, 'barometric');
  assert.strictEqual(extended.calibrateBarometer(sixMetersPressure), true);
  const calibrated = extended.ingestBarometer(1.0, sixMetersPressure, 1);
  assert.strictEqual(calibrated.floor, 0);
  const copiedIndoor = extended.indoorState();
  assert.strictEqual(copiedIndoor.valid, true);
  const fingerprint = extended.ingestFingerprint(2.0, 'wifi-1f');
  assert.strictEqual(typeof fingerprint.valid, 'boolean');
  extended.delete();

  const vpnDefault = mod.integrityEvaluate(1 << 6, 0.9, true, true, 0.5, 0, 'rule_based_integrity');
  assert.strictEqual(vpnDefault.allowed, true);
  assert.ok(vpnDefault.riskScore > 0.0);
  const vpnStrict = mod.integrityEvaluate(1 << 6, 0.9, true, true, 0.5, 0, 'strict_integrity');
  assert.strictEqual(vpnStrict.allowed, false);
  assert.strictEqual(vpnStrict.integrity, 'vpn_or_proxy');

  const evidenceBlocked = mod.attendanceCheckInResultEx(
    31.8206, 117.2272, 30.0, 50.0, 'Hefei HQ', 'U1001',
    31.8206, 117.2272, 30.0, 1700000002.0, '', 5.0, 1, 1.0, 0, false, true,
    '安徽省合肥市蜀山区黄山路1号', '');
  assert.strictEqual(evidenceBlocked.success, false);
  assert.strictEqual(evidenceBlocked.status, 'REJECTED_INTEGRITY');
  assert.strictEqual(evidenceBlocked.reason, 'inconsistent_sources');
  assert.ok(evidenceBlocked.integrityRiskScore > 0.0);
  const strictTimeBlocked = mod.attendanceCheckInResultEx(
    31.8206, 117.2272, 30.0, 50.0, 'Hefei HQ', 'U1001',
    31.8206, 117.2272, 30.0, 1700000003.0, '', 5.0, 1, 1.0, 0, true, false,
    '安徽省合肥市蜀山区黄山路1号', 'strict_integrity');
  assert.strictEqual(strictTimeBlocked.reason, 'unverified_server_time');

  console.log('H5 WASM smoke test OK');
}

main().catch((err) => {
  console.error(err);
  process.exit(1);
});