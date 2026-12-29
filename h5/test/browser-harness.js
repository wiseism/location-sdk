'use strict';

// Browser-side full-trajectory regression harness. Loaded by h5/test/browser.html
// in headless Chromium for both desktop (PC Web) and mobile-emulated (mobile Web)
// profiles. Fetches the WASM module + JSONL dataset over HTTP, replays the whole
// trajectory through the real browser WASM runtime, and writes a JSON report into
// <pre id="report"> for CI to parse via --dump-dom.

(function () {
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

  const SOURCE_CODES = {
    unknown: 0,
    gnss: 1,
    wifi: 2,
    cell: 3,
    bluetooth: 4,
    pdr: 5,
    fused: 6,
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
    if (truthPts.length !== estPts.length) throw new Error('truth/estimate count mismatch');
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

  function loadScript(src) {
    return new Promise((resolve, reject) => {
      const script = document.createElement('script');
      script.src = src;
      script.onload = () => resolve();
      script.onerror = () => reject(new Error('failed to load script: ' + src));
      document.head.appendChild(script);
    });
  }

  function environmentInfo() {
    return {
      userAgent: navigator.userAgent,
      innerWidth: window.innerWidth,
      innerHeight: window.innerHeight,
      devicePixelRatio: window.devicePixelRatio,
      touch: ('ontouchstart' in window) || (navigator.maxTouchPoints > 0),
      href: location.href,
    };
  }

  async function run() {
    const params = new URLSearchParams(location.search);
    const moduleUrl = params.get('module') || '/build-h5/location_sdk.js';
    const datasetUrl = params.get('dataset') || '/benchmark_results/dataset.jsonl';
    const environment = environmentInfo();

    await loadScript(moduleUrl);
    const createLocationSdkModule = window.createLocationSdkModule;
    if (typeof createLocationSdkModule !== 'function') {
      throw new Error('createLocationSdkModule not exposed by ' + moduleUrl);
    }
    const mod = await createLocationSdkModule();

    const datasetResponse = await fetch(datasetUrl);
    if (!datasetResponse.ok) {
      throw new Error('dataset fetch failed: ' + datasetResponse.status + ' ' + datasetUrl);
    }
    const datasetText = await datasetResponse.text();
    const meta = {};
    const truth = [];
    const measurements = [];
    for (const rawLine of datasetText.split(/\r?\n/)) {
      const line = rawLine.trim();
      if (!line) continue;
      const rec = JSON.parse(line);
      if (rec.type === 'meta') Object.assign(meta, rec);
      else if (rec.type === 'truth') truth.push(rec);
      else if (rec.type === 'measurement') measurements.push(rec);
    }
    truth.sort((a, b) => a.t - b.t);
    measurements.sort((a, b) => a.t - b.t);
    if (!meta.origin || truth.length === 0 || measurements.length === 0) {
      throw new Error('dataset missing origin, truth or measurements');
    }

    const origin = meta.origin;
    const alt = Number(origin.alt ?? 0);
    const engine = new mod.Engine(Number(origin.lat), Number(origin.lon), alt);
    if (!engine.addCircleFence('circle', 0.0, 0.0, 20.0, 0, 0, 2.0, 2.0)) {
      throw new Error('failed to add circle fence');
    }

    const acceptedTruth = [];
    const acceptedEst = [];
    const rejectedByReason = {};
    const events = [];
    const failures = [];
    let estimates = 0;

    for (const m of measurements) {
      estimates += 1;
      const est = engine.ingest(
        Number(m.t),
        Number(m.lat),
        Number(m.lon),
        alt,
        Number(m.accuracy_m),
        SOURCE_CODES[m.source] ?? 0,
        Number(m.trust ?? 1.0)
      );
      if (est.accepted) {
        acceptedTruth.push(interpTruth(truth, Number(m.t)));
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
    engine.delete();

    const filtered = evaluatePositions(acceptedTruth, acceptedEst);
    const gnssTruth = [];
    const gnssEst = [];
    for (const m of measurements) {
      if (m.source !== 'gnss') continue;
      gnssTruth.push(interpTruth(truth, Number(m.t)));
      gnssEst.push([Number(m.east_m), Number(m.north_m)]);
    }
    const rawGnss = evaluatePositions(gnssTruth, gnssEst);
    const improvementRmsePercent =
      rawGnss.rmse2d > 0 ? (1.0 - filtered.rmse2d / rawGnss.rmse2d) * 100.0 : 0.0;

    const check = (condition, message) => {
      if (!condition) failures.push(message);
    };
    check(filtered.count >= LIMITS.minAccepted,
      `too few accepted estimates: ${filtered.count}/${measurements.length} (min ${LIMITS.minAccepted})`);
    check((rejectedByReason['2'] || 0) === 6,
      `expected 6 invalid_accuracy rejections, got ${rejectedByReason['2'] || 0}`);
    check((rejectedByReason['3'] || 0) === 1,
      `expected 1 implied_speed rejection, got ${rejectedByReason['3'] || 0}`);
    check((rejectedByReason['5'] || 0) <= LIMITS.maxHampelRejected,
      `too many Hampel rejections: ${rejectedByReason['5'] || 0} (max ${LIMITS.maxHampelRejected})`);
    check(filtered.rmse2d <= LIMITS.rmse2d,
      `RMSE ${filtered.rmse2d.toFixed(3)} m > ${LIMITS.rmse2d} m`);
    check(filtered.meanError <= LIMITS.meanError,
      `mean error ${filtered.meanError.toFixed(3)} m > ${LIMITS.meanError} m`);
    check(filtered.cep50 <= LIMITS.cep50,
      `CEP50 ${filtered.cep50.toFixed(3)} m > ${LIMITS.cep50} m`);
    check(filtered.cep95 <= LIMITS.cep95,
      `CEP95 ${filtered.cep95.toFixed(3)} m > ${LIMITS.cep95} m`);
    check(filtered.maxError <= LIMITS.maxError,
      `max error ${filtered.maxError.toFixed(3)} m > ${LIMITS.maxError} m`);
    check(improvementRmsePercent >= LIMITS.minImprovementRmsePercent,
      `RMSE improvement ${improvementRmsePercent.toFixed(1)}% < ${LIMITS.minImprovementRmsePercent}%`);

    const expectedEvents = [
      { geofenceId: 'circle', type: 1, timestampS: 22.0 },
      { geofenceId: 'circle', type: 2, timestampS: 32.1 },
    ];
    check(events.length === expectedEvents.length,
      `expected ${expectedEvents.length} geofence events, got ${events.length}`);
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

    const report = {
      module: moduleUrl,
      dataset: datasetUrl,
      environment,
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
      passed: failures.length === 0,
      failures,
    };
    window.__h5TrajectoryReport = report;
    document.getElementById('report').textContent = JSON.stringify(report, null, 2);
    document.title = failures.length === 0 ? 'PASS' : 'FAIL';
  }

  run().catch((err) => {
    const report = {
      passed: false,
      error: String((err && err.stack) || err),
      environment: environmentInfo(),
    };
    window.__h5TrajectoryReport = report;
    const el = document.getElementById('report');
    if (el) el.textContent = JSON.stringify(report, null, 2);
    document.title = 'FAIL';
  });
})();