'use strict';

// Full-trajectory regression test for the H5/WASM positioning engine.
// Usage: node h5/test/trajectory.cjs <location_sdk.js> <dataset.jsonl> [report.json]

const fs = require('fs');
const path = require('path');
const assert = require('assert');

const SOURCE_CODES = {
  unknown: 0,
  gnss: 1,
  wifi: 2,
  cell: 3,
  bluetooth: 4,
  pdr: 5,
  fused: 6,
};

// Regression gates derived from the synthetic 60 s walking trajectory
// (origin Hefei, speed 3 m/s, GNSS sigma 5 m, 3% gross outliers 150 m,
// WiFi sigma 12 m, Cell sigma 120 m rejected by the 100 m accuracy gate).
const LIMITS = {
  rmse2d: 5.0,
  meanError: 4.2,
  cep50: 4.2,
  cep95: 8.5,
  maxError: 11.0,
  minImprovementRmsePercent: 70.0,
  maxEventTimeErrorS: 1.5,
  minAccepted: 75,
  maxHampelRejected: 5,
};

function percentile(values, p) {
  if (values.length === 0) return NaN;
  const ordered = [...values].sort((a, b) => a - b);
  if (p <= 0) return ordered[0];
  if (p >= 100) return ordered[ordered.length - 1];
  const rank = ((ordered.length - 1) * p) / 100.0;
  const lo = Math.floor(rank);
  const hi = Math.ceil(rank);
  if (lo === hi) return ordered[lo];
  const frac = rank - lo;
  return ordered[lo] * (1 - frac) + ordered[hi] * frac;
}

function evaluatePositions(truthPts, estPts) {
  assert.strictEqual(truthPts.length, estPts.length);
  const n = truthPts.length;
  if (n === 0) {
    return { count: 0, rmse2d: 0, meanError: 0, cep50: 0, cep95: 0, maxError: 0, biasEast: 0, biasNorth: 0 };
  }
  const errors = [];
  let sq = 0;
  let sumErr = 0;
  let biasEast = 0;
  let biasNorth = 0;
  for (let i = 0; i < n; i += 1) {
    const de = estPts[i][0] - truthPts[i][0];
    const dn = estPts[i][1] - truthPts[i][1];
    const err = Math.hypot(de, dn);
    errors.push(err);
    sq += err * err;
    sumErr += err;
    biasEast += de;
    biasNorth += dn;
  }
  return {
    count: n,
    rmse2d: Math.sqrt(sq / n),
    meanError: sumErr / n,
    cep50: percentile(errors, 50),
    cep95: percentile(errors, 95),
    maxError: Math.max(...errors),
    biasEast: biasEast / n,
    biasNorth: biasNorth / n,
  };
}

function interpTruth(truth, t) {
  if (truth.length === 0) return [0, 0];
  if (t <= truth[0].t) return [truth[0].east_m, truth[0].north_m];
  if (t >= truth[truth.length - 1].t) {
    const last = truth[truth.length - 1];
    return [last.east_m, last.north_m];
  }
  let lo = 0;
  let hi = truth.length - 1;
  while (hi - lo > 1) {
    const mid = (lo + hi) >> 1;
    if (truth[mid].t <= t) lo = mid;
    else hi = mid;
  }
  const a = truth[lo];
  const b = truth[hi];
  const span = b.t - a.t;
  const frac = span <= 0 ? 0 : (t - a.t) / span;
  return [a.east_m + frac * (b.east_m - a.east_m), a.north_m + frac * (b.north_m - a.north_m)];
}

function loadDataset(datasetPath) {
  const meta = {};
  const truth = [];
  const measurements = [];
  for (const rawLine of fs.readFileSync(datasetPath, 'utf8').split(/\r?\n/)) {
    const line = rawLine.trim();
    if (!line) continue;
    const rec = JSON.parse(line);
    if (rec.type === 'meta') {
      Object.assign(meta, rec);
    } else if (rec.type === 'truth') {
      truth.push(rec);
    } else if (rec.type === 'measurement') {
      measurements.push(rec);
    }
  }
  measurements.sort((a, b) => a.t - b.t);
  truth.sort((a, b) => a.t - b.t);
  return { meta, truth, measurements };
}

async function main() {
  const modulePath = process.argv[2];
  const datasetPath = process.argv[3];
  const reportPath = process.argv[4] || '';
  assert.ok(modulePath && datasetPath, 'usage: node trajectory.cjs <location_sdk.js> <dataset.jsonl> [report.json]');

  const createLocationSdkModule = require(path.resolve(modulePath));
  const mod = await createLocationSdkModule();
  const { meta, truth, measurements } = loadDataset(datasetPath);
  assert.ok(meta.origin, 'dataset meta.origin missing');
  assert.ok(measurements.length > 0, 'dataset has no measurements');
  assert.ok(truth.length > 0, 'dataset has no truth points');

  const origin = meta.origin;
  const alt = Number(origin.alt ?? 0);
  const engine = new mod.Engine(Number(origin.lat), Number(origin.lon), alt);
  // Same fence as tools/replay.py: circle center (0,0), radius 20 m,
  // enter/exit margin 2 m, no dwell / grace.
  assert.strictEqual(engine.addCircleFence('circle', 0.0, 0.0, 20.0, 0, 0, 2.0, 2.0), true);

  const acceptedTruth = [];
  const acceptedEst = [];
  const rejectedByReason = {};
  const events = [];
  let estimates = 0;

  for (const m of measurements) {
    const sourceCode = SOURCE_CODES[m.source] ?? 0;
    const est = engine.ingest(
      Number(m.t),
      Number(m.lat),
      Number(m.lon),
      alt,
      Number(m.accuracy_m),
      sourceCode,
      Number(m.trust ?? 1.0)
    );
    estimates += 1;
    if (est.accepted) {
      const [tx, ty] = interpTruth(truth, Number(m.t));
      acceptedTruth.push([tx, ty]);
      acceptedEst.push([est.eastM, est.northM]);
    } else {
      const reason = String(est.outlierReason);
      rejectedByReason[reason] = (rejectedByReason[reason] || 0) + 1;
    }

    const batch = engine.pollEvents(16);
    for (let i = 0; i < batch.size(); i += 1) {
      const ev = batch.get(i);
      events.push({
        geofenceId: ev.geofenceId,
        type: ev.type,
        typeName: ev.type === 1 ? 'entered' : ev.type === 2 ? 'exited' : 'none',
        timestampS: ev.timestampMs / 1000.0,
        signedDistanceM: ev.signedDistanceM,
        insideProbability: ev.insideProbability,
      });
    }
    batch.delete();
  }

  const filtered = evaluatePositions(acceptedTruth, acceptedEst);

  const gnssTruth = [];
  const gnssEst = [];
  for (const m of measurements) {
    if (m.source !== 'gnss') continue;
    const [tx, ty] = interpTruth(truth, Number(m.t));
    gnssTruth.push([tx, ty]);
    gnssEst.push([Number(m.east_m), Number(m.north_m)]);
  }
  const rawGnss = evaluatePositions(gnssTruth, gnssEst);
  const improvementRmsePercent =
    rawGnss.rmse2d > 0 ? (1.0 - filtered.rmse2d / rawGnss.rmse2d) * 100.0 : 0.0;

  const report = {
    module: modulePath,
    dataset: datasetPath,
    meta,
    counts: {
      measurements: measurements.length,
      estimates,
      accepted: acceptedEst.length,
      rejectedByReason,
      events: events.length,
    },
    filtered,
    rawGnss,
    improvementRmsePercent,
    geofenceEvents: events,
    limits: LIMITS,
  };

  const text = JSON.stringify(report, null, 2);
  console.log(text);
  if (reportPath) {
    fs.mkdirSync(path.dirname(path.resolve(reportPath)), { recursive: true });
    fs.writeFileSync(reportPath, text + '\n', 'utf8');
  }

  // Regression assertions (run after printing/writing the report so failures stay diagnosable).
  const failures = [];
  const check = (condition, message) => {
    if (!condition) failures.push(message);
  };

  check(filtered.count === measurements.length - Object.values(rejectedByReason).reduce((a, b) => a + b, 0),
    `accepted count mismatch: ${filtered.count}`);
  check(filtered.count >= LIMITS.minAccepted,
    `too few accepted estimates: ${filtered.count}/${measurements.length} (min ${LIMITS.minAccepted})`);
  check((rejectedByReason['2'] || 0) === 6,
    `expected 6 invalid_accuracy rejections, got ${rejectedByReason['2'] || 0}`);
  check((rejectedByReason['3'] || 0) === 1,
    `expected 1 implied_speed rejection, got ${rejectedByReason['3'] || 0}`);
  check((rejectedByReason['5'] || 0) <= LIMITS.maxHampelRejected,
    `too many Hampel rejections: ${rejectedByReason['5'] || 0} (max ${LIMITS.maxHampelRejected})`);
  check(filtered.rmse2d <= LIMITS.rmse2d, `RMSE ${filtered.rmse2d.toFixed(3)} m > ${LIMITS.rmse2d} m`);
  check(filtered.meanError <= LIMITS.meanError, `mean error ${filtered.meanError.toFixed(3)} m > ${LIMITS.meanError} m`);
  check(filtered.cep50 <= LIMITS.cep50, `CEP50 ${filtered.cep50.toFixed(3)} m > ${LIMITS.cep50} m`);
  check(filtered.cep95 <= LIMITS.cep95, `CEP95 ${filtered.cep95.toFixed(3)} m > ${LIMITS.cep95} m`);
  check(filtered.maxError <= LIMITS.maxError, `max error ${filtered.maxError.toFixed(3)} m > ${LIMITS.maxError} m`);
  check(improvementRmsePercent >= LIMITS.minImprovementRmsePercent,
    `RMSE improvement ${improvementRmsePercent.toFixed(1)}% < ${LIMITS.minImprovementRmsePercent}%`);

  const expectedEvents = [
    { geofenceId: 'circle', type: 1, timestampS: 22.0 },
    { geofenceId: 'circle', type: 2, timestampS: 32.1 },
  ];
  check(events.length === expectedEvents.length,
    `expected ${expectedEvents.length} geofence events, got ${events.length}: ${JSON.stringify(events)}`);
  for (let i = 0; i < Math.min(events.length, expectedEvents.length); i += 1) {
    const actual = events[i];
    const expected = expectedEvents[i];
    check(actual.geofenceId === expected.geofenceId,
      `event[${i}] id ${actual.geofenceId} != ${expected.geofenceId}`);
    check(actual.type === expected.type,
      `event[${i}] type ${actual.type} != ${expected.type}`);
    const dt = Math.abs(actual.timestampS - expected.timestampS);
    check(dt <= LIMITS.maxEventTimeErrorS,
      `event[${i}] (${actual.typeName}) timestamp ${actual.timestampS}s differs from ${expected.timestampS}s by ${dt.toFixed(3)}s`);
  }

  if (failures.length > 0) {
    for (const message of failures) console.error(`REGRESSION FAIL: ${message}`);
    throw new Error(`${failures.length} H5 trajectory regression assertion(s) failed`);
  }
  console.log('H5 trajectory regression PASSED');
}

main().catch((err) => {
  console.error(err);
  process.exit(1);
});