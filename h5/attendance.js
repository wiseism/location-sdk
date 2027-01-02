'use strict';

(function () {
  const STORAGE_SETTINGS = 'location_sdk_attendance_settings_v1';
  const STORAGE_LOG = 'location_sdk_attendance_log_v1';
  const MAX_VISIBLE_RECORDS = 5;
  const ADDRESS_TIMEOUT_MS = 4000;
  const ADDRESS_GRID_SCALE = 2000; // 0.0005 degree ~= 55 m grid
  const ADDRESS_CACHE_TTL_MS = 30 * 60 * 1000;
  const ADDRESS_FAILURE_RETRY_MS = 30 * 1000;
  const ADDRESS_CACHE_MAX = 128;
  const ADDRESS_MIN_INTERVAL_MS = 1100;

  const DEFAULT_SETTINGS = {
    officeName: 'Hefei HQ',
    officeLat: 31.8206,
    officeLon: 117.2272,
    officeAlt: 0,
    radius: 50,
    userId: 'U1001',
    useCurrentAsOffice: false,
  };

  const COLORS = {
    primary: '#1677FF',
    success: '#00B42A',
    warning: '#FF7D00',
    danger: '#F53F3F',
    textSecondary: '#6B7785',
  };

  const params = new URLSearchParams(window.location.search);
  const testMode = params.get('test') === '1';

  const state = {
    module: null,
    settings: Object.assign({}, DEFAULT_SETTINGS),
    records: [],
    lastLocation: null,
    lastAddressText: null,
    lastAddressResolved: false,
    busy: false,
    mockLat: Number.isFinite(parseFloat(params.get('mockLat'))) ? parseFloat(params.get('mockLat')) : null,
    mockLon: Number.isFinite(parseFloat(params.get('mockLon'))) ? parseFloat(params.get('mockLon')) : null,
    mockAccuracy: Number.isFinite(parseFloat(params.get('mockAccuracy'))) ? parseFloat(params.get('mockAccuracy')) : 5,
    mockAddress: params.get('mockAddress') || null,
    addressCache: new Map(),
    addressInFlight: new Map(),
    addressNextAllowedMs: 0,
    mapBounds: { w: 0, h: 0 },
  };

  function byId(id) {
    return document.getElementById(id);
  }

  function clamp(value, min, max) {
    return Math.max(min, Math.min(max, value));
  }

  function formatMeters(value) {
    if (!Number.isFinite(value)) return '--';
    if (value < 100) return value.toFixed(1) + ' m';
    return Math.round(value).toFixed(0) + ' m';
  }

  function haversineMeters(lat1, lon1, lat2, lon2) {
    const R = 6371000.0;
    const dLat = (lat2 - lat1) * Math.PI / 180.0;
    const dLon = (lon2 - lon1) * Math.PI / 180.0;
    const a = Math.sin(dLat / 2) ** 2 +
      Math.cos(lat1 * Math.PI / 180.0) * Math.cos(lat2 * Math.PI / 180.0) *
      Math.sin(dLon / 2) ** 2;
    const c = 2 * Math.atan2(Math.sqrt(a), Math.sqrt(Math.max(0, 1 - a)));
    return R * c;
  }

  function pad2(value) {
    return String(value).padStart(2, '0');
  }

  function formatClock(date) {
    return pad2(date.getHours()) + ':' + pad2(date.getMinutes());
  }

  function formatIsoWithOffset(date) {
    const offsetMin = -date.getTimezoneOffset();
    const sign = offsetMin >= 0 ? '+' : '-';
    const abs = Math.abs(offsetMin);
    const offset = sign + pad2(Math.floor(abs / 60)) + ':' + pad2(abs % 60);
    return date.getFullYear() + '-' + pad2(date.getMonth() + 1) + '-' + pad2(date.getDate()) +
      'T' + pad2(date.getHours()) + ':' + pad2(date.getMinutes()) + ':' + pad2(date.getSeconds()) + offset;
  }

  function formatDateTitle(date) {
    const weeks = ['星期日', '星期一', '星期二', '星期三', '星期四', '星期五', '星期六'];
    return (date.getMonth() + 1) + '月' + date.getDate() + '日 ' + weeks[date.getDay()];
  }

  function loadSettings() {
    try {
      const raw = window.localStorage.getItem(STORAGE_SETTINGS);
      if (!raw) return Object.assign({}, DEFAULT_SETTINGS);
      const parsed = JSON.parse(raw);
      return Object.assign({}, DEFAULT_SETTINGS, parsed || {});
    } catch (err) {
      return Object.assign({}, DEFAULT_SETTINGS);
    }
  }

  function saveSettingsStorage() {
    try {
      window.localStorage.setItem(STORAGE_SETTINGS, JSON.stringify(state.settings));
    } catch (err) {
      // ignore storage failures (private mode / test sandbox)
    }
  }

  function loadLogLines() {
    try {
      const raw = window.localStorage.getItem(STORAGE_LOG) || '';
      return raw.split('\n').filter(function (line) { return line.trim() !== ''; });
    } catch (err) {
      return [];
    }
  }

  function appendLogLine(line) {
    try {
      const raw = window.localStorage.getItem(STORAGE_LOG) || '';
      window.localStorage.setItem(STORAGE_LOG, raw + line + '\n');
    } catch (err) {
      // ignore storage failures
    }
  }

  function parseRecord(line) {
    const fields = {};
    if (!line) return fields;
    line.split('\t').forEach(function (part) {
      const index = part.indexOf('=');
      if (index > 0) fields[part.substring(0, index)] = part.substring(index + 1);
    });
    return fields;
  }

  function looksLikeCoordinates(text) {
    return /^\s*-?\d+(?:\.\d+)?\s*,\s*-?\d+(?:\.\d+)?\s*$/.test(text || '');
  }

  function cleanAddress(raw) {
    if (!raw) return null;
    let text = String(raw).replace(/[\t\r\n]+/g, ' ').replace(/\s+/g, ' ').trim();
    if (!text || looksLikeCoordinates(text)) return null;
    if (text.length > 160) text = text.slice(0, 160);
    return text;
  }

  function applyQueryOverrides() {
    state.settings = loadSettings();
    if (testMode) {
      state.settings = Object.assign({}, DEFAULT_SETTINGS);
    }
    const numberKeys = [
      ['officeLat', 'officeLat'], ['officeLon', 'officeLon'], ['officeAlt', 'officeAlt'],
      ['radius', 'radius'],
    ];
    numberKeys.forEach(function (pair) {
      if (params.has(pair[0])) {
        const value = parseFloat(params.get(pair[0]));
        if (Number.isFinite(value)) state.settings[pair[1]] = value;
      }
    });
    if (params.has('officeName')) state.settings.officeName = params.get('officeName');
    if (params.has('userId')) state.settings.userId = params.get('userId');
    if (params.has('useCurrentAsOffice')) {
      state.settings.useCurrentAsOffice = params.get('useCurrentAsOffice') === '1' ||
        params.get('useCurrentAsOffice') === 'true';
    }
  }

  function populateInputs() {
    byId('officeNameInput').value = state.settings.officeName;
    byId('officeLatInput').value = String(state.settings.officeLat);
    byId('officeLonInput').value = String(state.settings.officeLon);
    byId('radiusInput').value = String(state.settings.radius);
    byId('userIdInput').value = state.settings.userId;
    byId('useCurrentAsOffice').checked = !!state.settings.useCurrentAsOffice;
  }

  function readNumberInput(id) {
    const raw = byId(id).value.trim();
    if (raw === '') return null;
    const value = Number(raw);
    return Number.isFinite(value) ? value : null;
  }

  function validateSettings() {
    const officeName = byId('officeNameInput').value.trim() || '未命名办公地点';
    const officeLat = readNumberInput('officeLatInput');
    const officeLon = readNumberInput('officeLonInput');
    const radius = readNumberInput('radiusInput');
    const userId = byId('userIdInput').value.trim();
    if (!userId) { toast('请输入用户编号'); return null; }
    if (radius === null || radius <= 0) { toast('打卡范围 x（米）必须为正数'); return null; }
    if (officeLat === null || officeLon === null ||
        officeLat < -90 || officeLat > 90 || officeLon < -180 || officeLon > 180) {
      toast('办公地点经纬度不合法');
      return null;
    }
    return {
      officeName: officeName,
      officeLat: officeLat,
      officeLon: officeLon,
      officeAlt: state.settings.officeAlt || 0,
      radius: radius,
      userId: userId,
      useCurrentAsOffice: byId('useCurrentAsOffice').checked,
    };
  }

  function saveSettingsFromInputs(closeAfter) {
    const next = validateSettings();
    if (!next) return false;
    next.officeAlt = state.settings.officeAlt || 0;
    state.settings = next;
    saveSettingsStorage();
    if (closeAfter) byId('settingsSection').hidden = true;
    updateHeaderInfo();
    renderOfficeCard();
    setButtonIdleIfPossible();
    return true;
  }

  function updateHeaderInfo() {
    const dateText = formatDateTitle(new Date());
    const userId = (state.settings.userId || '').trim() || '未设置用户';
    const officeName = (state.settings.officeName || '').trim() || '未命名办公地点';
    byId('headerSubtitle').textContent = dateText + '  ·  ' + userId + '  ·  ' + officeName;
  }

  function updateClock() {
    byId('punchTime').textContent = formatClock(new Date());
  }

  function setButtonState(kind, hint) {
    const button = byId('punchButton');
    button.classList.remove('state-idle', 'state-locating', 'state-success', 'state-failed');
    button.classList.add('state-' + kind);
    button.disabled = kind === 'locating';
    byId('punchHint').textContent = hint;
  }

  function setButtonIdleIfPossible() {
    if (!state.busy) setButtonState('idle', '点击打卡');
  }

  function setPill(text) {
    byId('statusPill').textContent = text;
  }

  let toastTimer = null;
  function toast(text) {
    const el = byId('toast');
    el.textContent = text;
    el.classList.add('show');
    if (toastTimer) clearTimeout(toastTimer);
    toastTimer = setTimeout(function () { el.classList.remove('show'); }, 2200);
  }

  function styleBadge(id, text, kind) {
    const el = byId(id);
    el.textContent = text;
    el.className = 'badge badge-' + kind;
  }

  function renderAddressLine() {
    const el = byId('currentAddress');
    if (!state.lastLocation) {
      el.textContent = '定位地址：等待定位';
    } else if (state.lastAddressText === null) {
      el.textContent = '定位地址：正在解析地址…';
    } else if (state.lastAddressResolved) {
      el.textContent = '定位地址：' + state.lastAddressText;
    } else {
      el.textContent = '定位地址：暂未解析到街道地址（坐标 ' + state.lastAddressText + '）';
    }
  }

  function renderOfficeCard() {
    const s = state.settings;
    const name = (s.officeName || '').trim() || '未命名办公地点';
    byId('officeNameLabel').textContent = name;
    byId('officeCoords').textContent = Number.isFinite(s.officeLat) && Number.isFinite(s.officeLon)
      ? s.officeLat.toFixed(6) + ', ' + s.officeLon.toFixed(6) : '--';

    const valid = Number.isFinite(s.officeLat) && Number.isFinite(s.officeLon) &&
      Number.isFinite(s.radius) && s.radius > 0;
    if (!valid) {
      byId('officeCoords').textContent = '请检查办公地点与范围设置';
      byId('mapRadiusChip').textContent = '范围 --';
      byId('distanceValue').textContent = '-- m';
      byId('distanceValue').style.color = '';
      byId('distanceFill').style.width = '0%';
      byId('distanceFill').classList.remove('inside');
      styleBadge('distanceBadge', '待设置', 'muted');
      styleBadge('officeStatusBadge', '待设置', 'muted');
      byId('mapDistanceChip').textContent = '距办公点 --';
      byId('mapDistanceChip').style.color = COLORS.textSecondary;
      byId('fillOfficeButton').disabled = !state.lastLocation;
      renderAddressLine();
      drawMap();
      return;
    }

    byId('mapRadiusChip').textContent = '范围 ' + formatMeters(s.radius);
    byId('fillOfficeButton').disabled = !state.lastLocation;

    if (!state.lastLocation) {
      byId('distanceValue').textContent = '-- m';
      byId('distanceValue').style.color = '';
      byId('distanceFill').style.width = '0%';
      byId('distanceFill').classList.remove('inside');
      styleBadge('distanceBadge', '等待定位', 'muted');
      styleBadge('officeStatusBadge', '待定位', 'primary');
      byId('mapDistanceChip').textContent = '距办公点 --';
      byId('mapDistanceChip').style.color = COLORS.textSecondary;
      renderAddressLine();
      drawMap();
      return;
    }

    const distance = haversineMeters(s.officeLat, s.officeLon, state.lastLocation.lat, state.lastLocation.lon);
    const inside = distance <= s.radius;
    byId('distanceValue').textContent = formatMeters(distance);
    byId('distanceValue').style.color = inside ? COLORS.success : COLORS.warning;
    const fill = byId('distanceFill');
    fill.style.width = clamp((distance / s.radius) * 100, 0, 100).toFixed(1) + '%';
    fill.classList.toggle('inside', inside);
    fill.style.background = inside ? COLORS.success : COLORS.warning;
    if (inside) {
      styleBadge('distanceBadge', '可打卡', 'success');
      styleBadge('officeStatusBadge', '范围内', 'success');
      byId('mapDistanceChip').textContent = formatMeters(distance) + ' · 范围内';
      byId('mapDistanceChip').style.color = COLORS.success;
    } else {
      styleBadge('distanceBadge', '超出范围', 'warning');
      styleBadge('officeStatusBadge', '范围外', 'warning');
      byId('mapDistanceChip').textContent = formatMeters(distance) + ' · 范围外';
      byId('mapDistanceChip').style.color = COLORS.warning;
    }
    renderAddressLine();
    drawMap();
  }

  function roundRect(ctx, left, top, right, bottom, radius) {
    const r = Math.min(radius, (right - left) / 2, (bottom - top) / 2);
    ctx.beginPath();
    ctx.moveTo(left + r, top);
    ctx.arcTo(right, top, right, bottom, r);
    ctx.arcTo(right, bottom, left, bottom, r);
    ctx.arcTo(left, bottom, left, top, r);
    ctx.arcTo(left, top, right, top, r);
    ctx.closePath();
    ctx.fill();
  }

  function drawMap() {
    const canvas = byId('miniMap');
    if (!canvas) return;
    const frame = byId('mapFrame');
    const cssW = Math.max(1, frame.clientWidth);
    const cssH = Math.max(1, frame.clientHeight);
    const dpr = window.devicePixelRatio || 1;
    if (canvas.width !== Math.round(cssW * dpr) || canvas.height !== Math.round(cssH * dpr)) {
      canvas.width = Math.round(cssW * dpr);
      canvas.height = Math.round(cssH * dpr);
    }
    const ctx = canvas.getContext('2d');
    if (!ctx) return;
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    ctx.clearRect(0, 0, cssW, cssH);
    const w = cssW;
    const h = cssH;
    const corner = 5;
    const s = state.settings;

    // Blocks.
    ctx.fillStyle = '#D9E7FF';
    roundRect(ctx, w * 0.04, h * 0.08, w * 0.28, h * 0.34, corner);
    roundRect(ctx, w * 0.60, h * 0.58, w * 0.94, h * 0.90, corner);
    roundRect(ctx, w * 0.08, h * 0.62, w * 0.30, h * 0.90, corner);
    ctx.fillStyle = '#D6F1E0';
    roundRect(ctx, w * 0.62, h * 0.08, w * 0.92, h * 0.32, corner);
    ctx.fillStyle = '#CDE5FF';
    roundRect(ctx, w * 0.34, h * 0.06, w * 0.54, h * 0.22, corner);

    // Main roads.
    ctx.lineCap = 'butt';
    ctx.strokeStyle = '#D5E2F4';
    ctx.lineWidth = 11;
    ctx.beginPath();
    ctx.moveTo(0, h * 0.46); ctx.lineTo(w, h * 0.46);
    ctx.moveTo(w * 0.44, 0); ctx.lineTo(w * 0.44, h);
    ctx.moveTo(0, h * 0.92); ctx.lineTo(w, h * 0.18);
    ctx.stroke();
    ctx.strokeStyle = '#FFFFFF';
    ctx.lineWidth = 7;
    ctx.beginPath();
    ctx.moveTo(0, h * 0.46); ctx.lineTo(w, h * 0.46);
    ctx.moveTo(w * 0.44, 0); ctx.lineTo(w * 0.44, h);
    ctx.moveTo(0, h * 0.92); ctx.lineTo(w, h * 0.18);
    ctx.stroke();
    ctx.strokeStyle = '#F7FAFF';
    ctx.lineWidth = 3;
    ctx.beginPath();
    ctx.moveTo(0, h * 0.78); ctx.lineTo(w, h * 0.78);
    ctx.moveTo(w * 0.74, 0); ctx.lineTo(w * 0.74, h);
    ctx.stroke();

    const cx = w * 0.42;
    const cy = h * 0.50;
    const circleRadius = Math.min(w, h) * 0.25;

    // Geofence circle.
    ctx.fillStyle = 'rgba(22, 119, 255, 0.10)';
    ctx.beginPath();
    ctx.arc(cx, cy, circleRadius, 0, Math.PI * 2);
    ctx.fill();
    ctx.strokeStyle = 'rgba(22, 119, 255, 0.40)';
    ctx.lineWidth = 1.5;
    ctx.stroke();

    // Office marker.
    ctx.fillStyle = 'rgba(0, 0, 0, 0.13)';
    ctx.beginPath(); ctx.arc(cx, cy + 2, 11, 0, Math.PI * 2); ctx.fill();
    ctx.fillStyle = '#FFFFFF';
    ctx.beginPath(); ctx.arc(cx, cy, 11, 0, Math.PI * 2); ctx.fill();
    ctx.fillStyle = COLORS.primary;
    ctx.beginPath(); ctx.arc(cx, cy, 7.5, 0, Math.PI * 2); ctx.fill();
    ctx.fillStyle = '#FFFFFF';
    ctx.beginPath(); ctx.arc(cx, cy, 2.5, 0, Math.PI * 2); ctx.fill();

    if (!state.lastLocation || !Number.isFinite(s.officeLat) || !Number.isFinite(s.officeLon) ||
        !Number.isFinite(s.radius) || s.radius <= 0) {
      return;
    }

    const dLat = state.lastLocation.lat - s.officeLat;
    const dLon = state.lastLocation.lon - s.officeLon;
    const northM = dLat * 111320.0;
    const eastM = dLon * 111320.0 * Math.cos(s.officeLat * Math.PI / 180.0);
    const distance = Math.hypot(eastM, northM);
    const inside = distance <= s.radius;
    const safeRadius = s.radius > 0 ? s.radius : 50.0;
    let dxPx = (eastM / safeRadius) * circleRadius;
    let dyPx = (-northM / safeRadius) * circleRadius;
    const maxPx = Math.min(w, h) * 0.38;
    const lengthPx = Math.hypot(dxPx, dyPx);
    if (lengthPx > maxPx && lengthPx > 0) {
      const scale = maxPx / lengthPx;
      dxPx *= scale;
      dyPx *= scale;
    }
    const userX = cx + dxPx;
    const userY = cy + dyPx;

    // Dashed connector.
    ctx.save();
    ctx.setLineDash([4, 4]);
    ctx.strokeStyle = inside ? 'rgba(22, 119, 255, 0.55)' : 'rgba(255, 125, 0, 0.65)';
    ctx.lineWidth = 1.5;
    ctx.beginPath();
    ctx.moveTo(cx, cy);
    ctx.lineTo(userX, userY);
    ctx.stroke();
    ctx.restore();

    // User dot.
    ctx.fillStyle = inside ? 'rgba(0, 180, 42, 0.20)' : 'rgba(255, 125, 0, 0.20)';
    ctx.beginPath(); ctx.arc(userX, userY, 15, 0, Math.PI * 2); ctx.fill();
    ctx.fillStyle = '#FFFFFF';
    ctx.beginPath(); ctx.arc(userX, userY, 10, 0, Math.PI * 2); ctx.fill();
    ctx.fillStyle = inside ? COLORS.success : COLORS.warning;
    ctx.beginPath(); ctx.arc(userX, userY, 7, 0, Math.PI * 2); ctx.fill();
  }

  function recordMeta(result) {
    if (result === 'SUCCESS') return { kind: 'success', icon: '✓', label: '打卡成功' };
    if (result === 'OUTSIDE') return { kind: 'warning', icon: '!', label: '不在范围' };
    if (result === 'INVALID_MEASUREMENT') return { kind: 'danger', icon: '!', label: '定位无效' };
    if (result === 'REJECTED_INTEGRITY') return { kind: 'danger', icon: '!', label: '环境风险' };
    return { kind: 'neutral', icon: 'i', label: result || 'UNKNOWN' };
  }

  function renderRecords() {
    const container = byId('recordsContainer');
    container.innerHTML = '';
    byId('recordCount').textContent = state.records.length + ' 条';

    if (state.records.length === 0) {
      const empty = document.createElement('div');
      empty.className = 'empty-records';
      empty.textContent = '暂无打卡记录\n点击上方时钟按钮开始第一次打卡';
      container.appendChild(empty);
      byId('rawLog').textContent = '(暂无记录)';
      return;
    }

    const start = Math.max(0, state.records.length - MAX_VISIBLE_RECORDS);
    for (let i = state.records.length - 1; i >= start; i -= 1) {
      const fields = parseRecord(state.records[i]);
      const result = fields.result || 'UNKNOWN';
      const meta = recordMeta(result);
      const time = (fields.time || 'unknown').replace('T', ' ');
      const userId = fields.user_id || 'unknown';
      const office = fields.office || '办公地点';
      const address = fields.address || '--';
      const distance = fields.distance_m || '--';
      const radius = fields.radius_m || '--';

      const card = document.createElement('div');
      card.className = 'record-card';
      card.dataset.result = result;

      const icon = document.createElement('div');
      icon.className = 'record-icon ' + meta.kind;
      icon.textContent = meta.icon;
      card.appendChild(icon);

      const middle = document.createElement('div');
      middle.className = 'record-middle';
      const timeEl = document.createElement('div');
      timeEl.className = 'record-time';
      timeEl.textContent = time;
      middle.appendChild(timeEl);
      const userEl = document.createElement('div');
      userEl.className = 'record-user';
      userEl.textContent = '用户 ' + userId + ' · ' + office;
      middle.appendChild(userEl);
      const addrEl = document.createElement('div');
      addrEl.className = 'record-address';
      addrEl.textContent = (looksLikeCoordinates(address) ? '坐标 ' : '地址 ') + address;
      middle.appendChild(addrEl);
      card.appendChild(middle);

      const right = document.createElement('div');
      right.className = 'record-right';
      const statusEl = document.createElement('div');
      statusEl.className = 'record-status ' + meta.kind;
      statusEl.textContent = meta.label;
      right.appendChild(statusEl);
      const distEl = document.createElement('div');
      distEl.className = 'record-distance';
      distEl.textContent = '距办公点 ' + distance + 'm';
      right.appendChild(distEl);
      const radiusEl = document.createElement('div');
      radiusEl.className = 'record-radius';
      radiusEl.textContent = '范围 ' + radius + 'm';
      right.appendChild(radiusEl);
      card.appendChild(right);

      container.appendChild(card);
    }

    const rawLines = state.records.slice(-4);
    byId('rawLog').textContent = rawLines.join('\n');
  }

  function renderAll() {
    populateInputs();
    updateHeaderInfo();
    renderOfficeCard();
    renderRecords();
  }

  function openSettings() {
    byId('settingsSection').hidden = false;
    byId('settingsSection').scrollIntoView({ behavior: 'smooth', block: 'nearest' });
  }

  function closeSettings() {
    byId('settingsSection').hidden = true;
  }

  function toggleSettings() {
    const section = byId('settingsSection');
    section.hidden = !section.hidden;
    if (!section.hidden) section.scrollIntoView({ behavior: 'smooth', block: 'nearest' });
  }

  function fillOfficeFromLastLocation() {
    if (!state.lastLocation) {
      toast('请先点击打卡按钮获取一次定位');
      return;
    }
    byId('officeLatInput').value = state.lastLocation.lat.toFixed(6);
    byId('officeLonInput').value = state.lastLocation.lon.toFixed(6);
    byId('useCurrentAsOffice').checked = false;
    if (saveSettingsFromInputs(false)) {
      setPill('已更新办公地点，点击按钮打卡');
      toast('已把上次定位设为办公地点');
    }
  }

  function loadScript(src) {
    return new Promise(function (resolve, reject) {
      const script = document.createElement('script');
      script.src = src;
      script.onload = function () { resolve(); };
      script.onerror = function () { reject(new Error('failed to load script: ' + src)); };
      document.head.appendChild(script);
    });
  }

  async function loadModule() {
    const moduleUrl = params.get('module') || '/build-h5/location_sdk.js';
    if (typeof window.createLocationSdkModule !== 'function') {
      await loadScript(moduleUrl);
    }
    const factory = window.createLocationSdkModule;
    if (typeof factory !== 'function') {
      throw new Error('createLocationSdkModule not exposed by ' + moduleUrl);
    }
    return factory();
  }

  function geolocationErrorMessage(error) {
    if (!error) return '定位失败，请检查浏览器定位权限';
    if (error.code === 1) return '定位权限被拒绝，请允许浏览器获取位置';
    if (error.code === 2) return '暂时无法获取位置，请检查设备定位服务';
    if (error.code === 3) return '定位超时，请到开阔处重试';
    return error.message || '定位失败，请重试';
  }

  const LOCATION_SOURCE = Object.freeze({
    unknown: 0,
    gnss: 1,
    wifi: 2,
    cell: 3,
    bluetooth: 4,
    pdr: 5,
    fused: 6,
  });

  // W3C Geolocation does not reveal whether the browser used GNSS, Wi-Fi or
  // cell; it returns a fused fix. Default to FUSED; if the embedding page
  // knows the real source, pass ?source=gnss|wifi|cell|fused (or ?source=1..6).
  function resolveLocationSource() {
    try {
      const raw = new URLSearchParams(window.location.search).get('source');
      if (!raw) return LOCATION_SOURCE.fused;
      const key = raw.toLowerCase();
      if (Object.prototype.hasOwnProperty.call(LOCATION_SOURCE, key)) {
        return LOCATION_SOURCE[key];
      }
      const numeric = Number(raw);
      if (Number.isInteger(numeric) && numeric >= 0 && numeric <= 6) {
        return numeric;
      }
    } catch (err) {
      // ignore malformed URL/search params and fall back to FUSED
    }
    return LOCATION_SOURCE.fused;
  }

  function getCurrentLocation() {
    const source = resolveLocationSource();
    if (state.mockLat !== null && state.mockLon !== null) {
      return Promise.resolve({
        lat: state.mockLat,
        lon: state.mockLon,
        accuracy: state.mockAccuracy,
        alt: 0,
        timestampMs: Date.now(),
        source: source,
      });
    }
    return new Promise(function (resolve, reject) {
      if (!navigator.geolocation) {
        reject(new Error('浏览器不支持定位'));
        return;
      }
      if (!window.isSecureContext && window.location.hostname !== 'localhost' &&
          window.location.hostname !== '127.0.0.1') {
        reject(new Error('浏览器定位需要 HTTPS 或 localhost'));
        return;
      }
      navigator.geolocation.getCurrentPosition(function (position) {
        resolve({
          lat: position.coords.latitude,
          lon: position.coords.longitude,
          accuracy: Number.isFinite(position.coords.accuracy) ? position.coords.accuracy : 50,
          alt: Number.isFinite(position.coords.altitude) ? position.coords.altitude : 0,
          timestampMs: position.timestamp || Date.now(),
          source: source,
        });
      }, function (error) {
        reject(new Error(geolocationErrorMessage(error)));
      }, { enableHighAccuracy: true, timeout: 20000, maximumAge: 0 });
    });
  }

  async function fetchJson(url, timeoutMs) {
    const controller = new AbortController();
    const timer = setTimeout(function () { controller.abort(); }, timeoutMs);
    try {
      const response = await fetch(url, {
        method: 'GET',
        headers: { Accept: 'application/json', 'Accept-Language': 'zh-CN,zh;q=0.9' },
        signal: controller.signal,
      });
      if (!response.ok) throw new Error('HTTP ' + response.status);
      return await response.json();
    } finally {
      clearTimeout(timer);
    }
  }

  function joinAddressParts(parts) {
    const clean = [];
    parts.forEach(function (part) {
      const value = cleanAddress(part);
      if (!value) return;
      for (let i = 0; i < clean.length; i += 1) {
        if (clean[i] === value || clean[i].includes(value)) return;
      }
      clean.push(value);
    });
    if (clean.length === 0) return null;
    const hasCjk = clean.some(function (part) { return /[\u4e00-\u9fff]/.test(part); });
    return clean.join(hasCjk ? '' : ' ');
  }

  function sleep(ms) {
    return new Promise(function (resolve) { setTimeout(resolve, ms); });
  }

  async function throttleAddressNetwork() {
    const now = Date.now();
    if (now >= state.addressNextAllowedMs) {
      state.addressNextAllowedMs = now + ADDRESS_MIN_INTERVAL_MS;
      return;
    }
    const waitMs = state.addressNextAllowedMs - now;
    state.addressNextAllowedMs = state.addressNextAllowedMs + ADDRESS_MIN_INTERVAL_MS;
    await sleep(waitMs);
  }

  function addressGridKey(lat, lon) {
    return Math.round(lat * ADDRESS_GRID_SCALE) + ':' + Math.round(lon * ADDRESS_GRID_SCALE);
  }

  function trimAddressCache() {
    while (state.addressCache.size > ADDRESS_CACHE_MAX) {
      const oldestKey = state.addressCache.keys().next().value;
      state.addressCache.delete(oldestKey);
    }
  }

  async function resolveAddressNetwork(lat, lon) {
    try {
      const url = 'https://nominatim.openstreetmap.org/reverse?format=jsonv2&lat=' +
        lat.toFixed(6) + '&lon=' + lon.toFixed(6) +
        '&zoom=18&addressdetails=1&accept-language=zh-CN';
      await throttleAddressNetwork();
      const json = await fetchJson(url, 1800);
      if (json && json.address) {
        const a = json.address;
        const composed = joinAddressParts([
          a.state, a.city, a.district, a.county, a.suburb, a.town, a.road, a.house_number,
          a.neighbourhood, a.amenity,
        ]);
        if (composed) return composed;
      }
      if (json && json.display_name) {
        return cleanAddress(String(json.display_name).replace(/, /g, ' ').replace(/，/g, ' '));
      }
    } catch (err) {
      // try next provider
    }
    try {
      const url = 'https://api.bigdatacloud.net/data/reverse-geocode-client?latitude=' +
        lat.toFixed(6) + '&longitude=' + lon.toFixed(6) + '&localityLanguage=zh';
      await throttleAddressNetwork();
      const json = await fetchJson(url, 1800);
      const composed = joinAddressParts([
        json.principalSubdivision, json.city, json.locality,
      ]);
      if (composed) return composed;
    } catch (err) {
      // fall through
    }
    return null;
  }

  function resolveAddress(lat, lon) {
    if (state.mockAddress) {
      const mock = cleanAddress(state.mockAddress);
      return Promise.resolve({ address: mock, resolved: !!mock });
    }
    const key = addressGridKey(lat, lon);
    const now = Date.now();
    const cached = state.addressCache.get(key);
    if (cached) {
      const age = now - cached.storedAtMs;
      if (age <= ADDRESS_CACHE_TTL_MS && (cached.resolved || age <= ADDRESS_FAILURE_RETRY_MS)) {
        return Promise.resolve({ address: cached.address, resolved: cached.resolved });
      }
      state.addressCache.delete(key);
    }
    if (state.addressInFlight.has(key)) {
      return state.addressInFlight.get(key);
    }
    const pending = new Promise(function (resolve) {
      let finished = false;
      const finish = function (address, resolved) {
        if (finished) return;
        finished = true;
        clearTimeout(timer);
        resolve({ address: address, resolved: resolved });
      };
      const timer = setTimeout(function () { finish(null, false); }, ADDRESS_TIMEOUT_MS);
      resolveAddressNetwork(lat, lon).then(function (address) {
        const clean = cleanAddress(address);
        finish(clean, !!clean);
      }).catch(function () {
        finish(null, false);
      });
    }).then(function (result) {
      const stored = {
        address: result.address,
        resolved: result.resolved,
        storedAtMs: Date.now(),
      };
      state.addressCache.set(key, stored);
      trimAddressCache();
      state.addressInFlight.delete(key);
      return result;
    });
    state.addressInFlight.set(key, pending);
    return pending;
  }

  async function punch() {
    if (state.busy) return;
    if (!state.module) {
      toast('SDK 模块加载中，请稍后重试');
      return;
    }
    if (!byId('settingsSection').hidden) {
      if (!saveSettingsFromInputs(true)) return;
    }
    const s = state.settings;
    if (!s.userId || !s.userId.trim()) {
      toast('请输入用户编号');
      openSettings();
      return;
    }
    if (!Number.isFinite(s.radius) || s.radius <= 0) {
      toast('打卡范围 x（米）必须为正数');
      openSettings();
      return;
    }
    if (!Number.isFinite(s.officeLat) || !Number.isFinite(s.officeLon) ||
        s.officeLat < -90 || s.officeLat > 90 || s.officeLon < -180 || s.officeLon > 180) {
      toast('办公地点经纬度不合法');
      openSettings();
      return;
    }

    state.busy = true;
    const app = byId('app');
    setButtonState('locating', '定位中…');
    setPill('正在获取浏览器定位…');

    try {
      const position = await getCurrentLocation();
      state.lastLocation = { lat: position.lat, lon: position.lon };
      state.lastAddressText = null;
      state.lastAddressResolved = false;

      if (s.useCurrentAsOffice) {
        s.officeLat = position.lat;
        s.officeLon = position.lon;
        s.officeAlt = position.alt || 0;
        byId('officeLatInput').value = s.officeLat.toFixed(6);
        byId('officeLonInput').value = s.officeLon.toFixed(6);
        saveSettingsStorage();
      }
      updateHeaderInfo();
      renderOfficeCard();
      setButtonState('locating', '解析地址…');
      setPill('已获取定位，正在解析位置地址…');

      const resolved = await resolveAddress(position.lat, position.lon);
      state.lastAddressResolved = resolved.resolved && !!resolved.address;
      state.lastAddressText = state.lastAddressResolved
        ? resolved.address
        : position.lat.toFixed(6) + ',' + position.lon.toFixed(6);

      const timestampMs = position.timestampMs || Date.now();
      const timestampS = timestampMs / 1000.0;
      const timestampText = formatIsoWithOffset(new Date(timestampMs));
      const record = state.module.attendanceCheckIn(
        s.officeLat, s.officeLon, s.officeAlt || 0, s.radius,
        s.officeName || '', s.userId.trim(),
        position.lat, position.lon, position.alt || 0,
        timestampS, timestampText, position.accuracy || 50,
        position.source == null ? 6 : position.source,
        1.0, state.lastAddressResolved ? state.lastAddressText : ''
      );

      appendLogLine(record);
      state.records = loadLogLines();
      renderOfficeCard();
      renderRecords();

      const fields = parseRecord(record);
      const status = fields.result || 'UNKNOWN';
      const shortTime = (fields.time || timestampText).slice(11, 16);
      app.dataset.result = status;
      app.dataset.address = state.lastAddressText;
      app.dataset.addressResolved = state.lastAddressResolved ? 'true' : 'false';
      app.dataset.distance = fields.distance_m || '';
      app.dataset.ready = 'done';

      if (status === 'SUCCESS') {
        setButtonState('success', '打卡成功');
        setPill('✓ 打卡成功 · ' + shortTime);
        toast('打卡成功');
      } else if (status === 'OUTSIDE') {
        setButtonState('failed', '不在范围');
        setPill('不在办公地点范围内 · ' + shortTime);
        toast('不在办公地点范围内');
      } else if (status === 'INVALID_MEASUREMENT') {
        setButtonState('failed', '定位无效');
        setPill('定位质量不足，未打卡成功');
        toast('定位精度不足，未打卡成功');
      } else if (status === 'REJECTED_INTEGRITY') {
        setButtonState('failed', '环境风险');
        setPill('检测到风险环境，已拒绝打卡');
        toast('设备环境异常，已拒绝打卡');
      } else {
        setButtonState('failed', '未打卡');
        setPill('打卡结果：' + status);
      }
    } catch (err) {
      app.dataset.result = 'ERROR';
      app.dataset.error = err && err.message ? err.message : String(err);
      app.dataset.ready = 'done';
      setButtonState('failed', '定位失败');
      setPill(err && err.message ? err.message : '定位失败，请重试');
      toast(err && err.message ? err.message : '定位失败，请重试');
    } finally {
      state.busy = false;
      byId('punchButton').disabled = false;
    }
  }

  function bindEvents() {
    byId('settingsToggle').addEventListener('click', toggleSettings);
    byId('collapseSettings').addEventListener('click', closeSettings);
    byId('saveSettings').addEventListener('click', function () {
      if (saveSettingsFromInputs(true)) {
        setPill('考勤设置已保存，点击按钮开始定位打卡');
        toast('设置已保存');
      }
    });
    byId('editRangeLink').addEventListener('click', openSettings);
    byId('fillOfficeButton').addEventListener('click', fillOfficeFromLastLocation);
    byId('punchButton').addEventListener('click', punch);
    window.addEventListener('resize', drawMap);
  }

  async function init() {
    applyQueryOverrides();
    if (testMode) {
      try {
        window.localStorage.removeItem(STORAGE_LOG);
        window.localStorage.removeItem(STORAGE_SETTINGS);
      } catch (err) {
        // ignore storage failures
      }
    }
    state.records = testMode ? [] : loadLogLines();
    bindEvents();
    renderAll();
    updateClock();
    setInterval(updateClock, 1000);

    const app = byId('app');
    app.dataset.viewport = window.innerWidth + 'x' + window.innerHeight;
    app.dataset.userAgent = navigator.userAgent;
    app.dataset.dpr = String(window.devicePixelRatio || 1);
    app.dataset.appWidth = String(Math.round(app.getBoundingClientRect().width));

    try {
      state.module = await loadModule();
      byId('app').dataset.ready = 'module';
    } catch (err) {
      byId('app').dataset.ready = 'error';
      byId('app').dataset.error = err && err.message ? err.message : String(err);
      setPill('SDK 模块加载失败：' + (err && err.message ? err.message : err));
      return;
    }

    if (params.get('autoPunch') === '1') {
      await punch();
    }
  }

  if (document.readyState === 'loading') {
    document.addEventListener('DOMContentLoaded', init);
  } else {
    init();
  }
})();