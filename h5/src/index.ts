/* TypeScript wrapper for the Emscripten WASM module built from h5/CMakeLists.txt.
 *
 * The public API mirrors the cross-platform LocationClient / LocationSdk /
 * AttendanceService contract documented in docs/unified_api.md.
 */

export interface GeoPoint {
  latitudeDeg: number;
  longitudeDeg: number;
  altitudeM?: number;
}

export interface Vec2 {
  eastM: number;
  northM: number;
}

export interface LocationEstimate {
  valid: boolean;
  timestampS: number;
  eastM: number;
  northM: number;
  velocityEastMps: number;
  velocityNorthMps: number;
  accuracyM: number;
  latitudeDeg: number;
  longitudeDeg: number;
  altitudeM: number;
  nis: number;
  accepted: boolean;
  outlierRejected: boolean;
  outlierReason: number;
  kalmanGated: boolean;
  pdrOnly: boolean;
  source: number;
}

/** Backwards-compatible alias for the original wrapper type name. */
export type Estimate = LocationEstimate;

export interface GeofenceEvent {
  geofenceId: string;
  type: number; // 1 = entered, 2 = exited
  timestampMs: number;
  eastM: number;
  northM: number;
  signedDistanceM: number;
  insideProbability: number;
  insideDurationMs: number;
}

export const AlgorithmCategory = {
  OUTLIER: 0,
  FUSION: 1,
  FILTER: 2,
  PDR: 3,
  GEOFENCE: 4,
  CORRECTION: 5,
  SOURCE_POLICY: 6,
  INDOOR: 7,
  INTEGRITY: 8,
} as const;

export const PositionSource = {
  UNKNOWN: 0,
  GNSS: 1,
  WIFI: 2,
  CELL: 3,
  BLUETOOTH: 4,
  PDR: 5,
  FUSED: 6,
} as const;

export const GeofenceState = {
  UNKNOWN: 0,
  OUTSIDE: 1,
  INSIDE: 2,
  NOT_FOUND: -1,
} as const;

export const GeofenceEventType = {
  NONE: 0,
  ENTERED: 1,
  EXITED: 2,
} as const;

export interface AlgorithmInfo {
  category: number;
  name: string;
  summary: string;
  isDefault: boolean;
}

export interface EnginePlugins {
  outlier: string;
  fusion: string;
  filter: string;
  pdr: string;
  geofence: string;
  correction: string;
  sourcePolicy: string;
  indoor: string;
}

export const DEFAULT_PLUGINS: Readonly<EnginePlugins> = Object.freeze({
  outlier: 'hampel_speed_gate',
  fusion: 'weighted_irls',
  filter: 'kalman_cv',
  pdr: 'weinberg_pdr',
  geofence: 'hysteresis_sdf',
  correction: 'pass_through_correction',
  sourcePolicy: 'strict_source_policy',
  indoor: 'pass_through_indoor',
});

export interface CorrectionConfig {
  eastOffsetM?: number;
  northOffsetM?: number;
  upOffsetM?: number;
  accuracyScale?: number;
}

export interface SourcePolicyConfig {
  fallbackAfterS?: number;
  networkTrustScale?: number;
  networkAccuracyScale?: number;
  allowNetworkSources?: boolean;
}

export interface IndoorConfig {
  referencePressureHpa?: number;
  floorHeightM?: number;
  pressureHysteresisHpa?: number;
}

export interface IndoorState {
  valid: boolean;
  floorKnown: boolean;
  floor: number;
  floorId: string;
  indoor: boolean;
  indoorConfidence: number;
  relativeAltitudeM: number;
  pressureHpa: number;
  source: string;
}

export interface IntegrityDecision {
  allowed: boolean;
  riskScore: number;
  integrity: string;
  reason: string;
  observedFlags: number;
  blockingFlags: number;
}

export interface ClientConfig {
  origin: GeoPoint;
  plugins?: Partial<EnginePlugins>;
  enablePdr?: boolean;
  fusionWindowS?: number;
  gnssGapPdrAfterS?: number;
  correction?: CorrectionConfig;
  sourcePolicy?: SourcePolicyConfig;
  indoor?: IndoorConfig;
}

export interface LocationSample {
  timestampS: number;
  latitudeDeg: number;
  longitudeDeg: number;
  altitudeM?: number;
  accuracyM: number;
  source?: number;
  trust?: number;
}

export interface ImuSample {
  timestampS: number;
  ax: number;
  ay: number;
  az: number;
  gx: number;
  gy: number;
  gz: number;
}

export interface FenceOptions {
  minDwellMs?: number;
  exitGraceMs?: number;
  enterMarginM?: number;
  exitMarginM?: number;
}

export interface AttendanceConfig {
  office: GeoPoint;
  radiusM?: number;
  officeName?: string;
  integrityAlgorithm?: string;
}

export interface AttendanceRequest {
  userId: string;
  position: GeoPoint;
  timestampS: number;
  timestampText?: string;
  accuracyM?: number;
  source?: number;
  trust?: number;
  integrityFlags?: number;
  addressText?: string;
  gnssWifiImuConsistent?: boolean;
  serverTimeVerified?: boolean;
  integrityAlgorithm?: string;
}

export interface AttendanceResult {
  success: boolean;
  status: string;
  reason: string;
  userId: string;
  timestamp: string;
  address: string;
  officeName: string;
  distanceM: number;
  radiusM: number;
  accuracyM: number;
  latitudeDeg: number;
  longitudeDeg: number;
  altitudeM: number;
  integrity: string;
  plainText: string;
  integrityRiskScore: number;
}

export interface AlgorithmInfoList {
  size(): number;
  get(index: number): AlgorithmInfo;
  delete(): void;
}

export interface GeofenceEventList {
  size(): number;
  get(index: number): GeofenceEvent;
  delete(): void;
}

export interface WasmEngine {
  valid(): boolean;
  reset(): void;
  activePlugins(): EnginePlugins;
  setCorrection(eastM: number, northM: number, upM: number, accuracyScale: number): boolean;
  setSourcePolicy(
    fallbackAfterS: number,
    networkTrustScale: number,
    networkAccuracyScale: number,
    allowNetworkSources: boolean
  ): boolean;
  calibrateBarometer(referencePressureHpa: number): boolean;
  ingestBarometer(timestampS: number, pressureHpa: number, indoorHint: number): IndoorState;
  ingestFingerprint(timestampS: number, fingerprintKey: string): IndoorState;
  indoorState(): IndoorState;
  addCircleFence(
    id: string,
    cx: number,
    cy: number,
    radius: number,
    minDwellMs: number,
    exitGraceMs: number,
    enterMarginM: number,
    exitMarginM: number
  ): boolean;
  addPolygonFence(
    id: string,
    xy: number[],
    minDwellMs: number,
    exitGraceMs: number,
    enterMarginM: number,
    exitMarginM: number
  ): boolean;
  removeFence(id: string): boolean;
  geofenceState(id: string): number;
  ingest(
    timestampS: number,
    latitudeDeg: number,
    longitudeDeg: number,
    altitudeM: number,
    accuracyM: number,
    source: number,
    trust: number
  ): LocationEstimate;
  ingestNmea(line: string, timestampS: number): LocationEstimate;
  ingestImu(
    timestampS: number,
    ax: number,
    ay: number,
    az: number,
    gx: number,
    gy: number,
    gz: number
  ): LocationEstimate;
  pollEvents(maxEvents: number): GeofenceEventList;
  delete(): void;
}

export interface LocationSdkModule {
  Engine: {
    new (lat: number, lon: number, alt: number): WasmEngine;
    new (
      lat: number,
      lon: number,
      alt: number,
      outlier: string,
      fusion: string,
      filter: string,
      pdr: string,
      geofence: string
    ): WasmEngine;
    new (
      lat: number,
      lon: number,
      alt: number,
      enablePdr: boolean,
      fusionWindowS: number,
      gnssGapPdrAfterS: number,
      outlier: string,
      fusion: string,
      filter: string,
      pdr: string,
      geofence: string
    ): WasmEngine;
    new (
      lat: number,
      lon: number,
      alt: number,
      enablePdr: boolean,
      fusionWindowS: number,
      gnssGapPdrAfterS: number,
      outlier: string,
      fusion: string,
      filter: string,
      pdr: string,
      geofence: string,
      correction: string,
      sourcePolicy: string,
      indoor: string,
      correctionEastM: number,
      correctionNorthM: number,
      correctionAccuracyScale: number,
      sourceFallbackAfterS: number,
      sourceNetworkTrustScale: number,
      sourceNetworkAccuracyScale: number,
      allowNetworkSources: boolean,
      indoorReferencePressureHpa: number,
      indoorFloorHeightM: number,
      indoorPressureHysteresisHpa: number
    ): WasmEngine;
  };
  sdkVersion(): string;
  lastError(): string;
  algorithmCatalog(): AlgorithmInfoList;
  defaultPlugins(): EnginePlugins;
  integrityEvaluate(
    integrityFlags: number,
    trust: number,
    gnssWifiImuConsistent: boolean,
    serverTimeVerified: boolean,
    minTrust: number,
    blockingFlags: number,
    algorithmName: string
  ): IntegrityDecision;
  attendanceCheckIn(
    officeLat: number,
    officeLon: number,
    officeAlt: number,
    radiusM: number,
    officeName: string,
    userId: string,
    lat: number,
    lon: number,
    alt: number,
    timestampS: number,
    timestampText: string,
    accuracyM: number,
    source: number,
    trust: number,
    addressText: string
  ): string;
  attendanceCheckInResult(
    officeLat: number,
    officeLon: number,
    officeAlt: number,
    radiusM: number,
    officeName: string,
    userId: string,
    lat: number,
    lon: number,
    alt: number,
    timestampS: number,
    timestampText: string,
    accuracyM: number,
    source: number,
    trust: number,
    integrityFlags: number,
    addressText: string
  ): AttendanceResult;
  attendanceCheckInResultEx(
    officeLat: number,
    officeLon: number,
    officeAlt: number,
    radiusM: number,
    officeName: string,
    userId: string,
    lat: number,
    lon: number,
    alt: number,
    timestampS: number,
    timestampText: string,
    accuracyM: number,
    source: number,
    trust: number,
    integrityFlags: number,
    gnssWifiImuConsistent: boolean,
    serverTimeVerified: boolean,
    addressText: string,
    integrityAlgorithm: string
  ): AttendanceResult;
}

export type ModuleFactory = (options?: Record<string, unknown>) => Promise<LocationSdkModule>;

/**
 * Load the WASM module produced by `emcmake cmake -S h5 -B build-h5 && cmake --build build-h5`.
 * `moduleUrl` points at the generated location_sdk.js.
 */
export async function loadLocationSdk(moduleUrl: string): Promise<LocationSdkModule> {
  const factory = (await import(/* @vite-ignore */ moduleUrl)).default as ModuleFactory;
  return factory();
}

/** Cross-platform unified facade over a WASM engine instance. */
export class LocationClient {
  private engine: WasmEngine | null;

  /** Prefer LocationSdk.createClient(); direct construction is for tests/embedding. */
  constructor(engine: WasmEngine | null) {
    if (engine && engine.valid()) {
      this.engine = engine;
    } else {
      if (engine) engine.delete();
      this.engine = null;
    }
  }

  get isValid(): boolean {
    return this.engine !== null;
  }

  get activePlugins(): EnginePlugins | null {
    if (!this.engine) return null;
    return { ...this.engine.activePlugins() };
  }

  reset(): void {
    this.engine?.reset();
  }

  ingest(sample: LocationSample): LocationEstimate | null {
    if (!this.engine) return null;
    return {
      ...this.engine.ingest(
        sample.timestampS,
        sample.latitudeDeg,
        sample.longitudeDeg,
        sample.altitudeM ?? 0,
        sample.accuracyM,
        sample.source ?? PositionSource.GNSS,
        sample.trust ?? 1.0
      ),
    };
  }

  ingestNmea(line: string, timestampS: number): LocationEstimate | null {
    if (!this.engine) return null;
    return { ...this.engine.ingestNmea(line, timestampS) };
  }

  ingestImu(sample: ImuSample): LocationEstimate | null {
    if (!this.engine) return null;
    return {
      ...this.engine.ingestImu(
        sample.timestampS,
        sample.ax,
        sample.ay,
        sample.az,
        sample.gx,
        sample.gy,
        sample.gz
      ),
    };
  }

  ingestBarometer(timestampS: number, pressureHpa: number, indoorHint = -1): IndoorState | null {
    if (!this.engine) return null;
    return { ...this.engine.ingestBarometer(timestampS, pressureHpa, indoorHint) };
  }

  ingestFingerprint(timestampS: number, fingerprintKey: string): IndoorState | null {
    if (!this.engine) return null;
    return { ...this.engine.ingestFingerprint(timestampS, fingerprintKey) };
  }

  get indoorState(): IndoorState | null {
    if (!this.engine) return null;
    return { ...this.engine.indoorState() };
  }

  calibrateBarometer(referencePressureHpa: number): boolean {
    if (!this.engine) return false;
    return this.engine.calibrateBarometer(referencePressureHpa);
  }

  setCorrection(config: CorrectionConfig): boolean {
    if (!this.engine) return false;
    return this.engine.setCorrection(
      config.eastOffsetM ?? 0,
      config.northOffsetM ?? 0,
      config.upOffsetM ?? 0,
      config.accuracyScale ?? 1
    );
  }

  setSourcePolicy(config: SourcePolicyConfig): boolean {
    if (!this.engine) return false;
    return this.engine.setSourcePolicy(
      config.fallbackAfterS ?? 3,
      config.networkTrustScale ?? 0.85,
      config.networkAccuracyScale ?? 1.5,
      config.allowNetworkSources ?? true
    );
  }

  addCircleFence(
    id: string,
    center: Vec2,
    radiusM: number,
    options: FenceOptions = {}
  ): boolean {
    if (!this.engine) return false;
    return this.engine.addCircleFence(
      id,
      center.eastM,
      center.northM,
      radiusM,
      options.minDwellMs ?? 0,
      options.exitGraceMs ?? 0,
      options.enterMarginM ?? 0,
      options.exitMarginM ?? 0
    );
  }

  addPolygonFence(id: string, vertices: Vec2[], options: FenceOptions = {}): boolean {
    if (!this.engine) return false;
    const xy: number[] = [];
    for (const vertex of vertices) xy.push(vertex.eastM, vertex.northM);
    return this.engine.addPolygonFence(
      id,
      xy,
      options.minDwellMs ?? 0,
      options.exitGraceMs ?? 0,
      options.enterMarginM ?? 0,
      options.exitMarginM ?? 0
    );
  }

  removeFence(id: string): boolean {
    if (!this.engine) return false;
    return this.engine.removeFence(id);
  }

  geofenceState(id: string): number {
    if (!this.engine) return GeofenceState.NOT_FOUND;
    return this.engine.geofenceState(id);
  }

  pollEvents(maxEvents = 8): GeofenceEvent[] {
    if (!this.engine) return [];
    const list = this.engine.pollEvents(maxEvents);
    const out: GeofenceEvent[] = [];
    for (let i = 0; i < list.size(); i += 1) out.push({ ...list.get(i) });
    list.delete();
    return out;
  }

  close(): void {
    if (this.engine) {
      this.engine.delete();
      this.engine = null;
    }
  }
}

/** Stateless attendance check-in module using the same WASM module. */
export class AttendanceService {
  constructor(
    private module: LocationSdkModule,
    private config: AttendanceConfig
  ) {}

  checkIn(request: AttendanceRequest): AttendanceResult | null {
    const office = this.config.office;
    const position = request.position;
    const raw = this.module.attendanceCheckInResultEx(
      office.latitudeDeg,
      office.longitudeDeg,
      office.altitudeM ?? 0,
      this.config.radiusM ?? 50,
      this.config.officeName ?? '',
      request.userId,
      position.latitudeDeg,
      position.longitudeDeg,
      position.altitudeM ?? 0,
      request.timestampS,
      request.timestampText ?? '',
      request.accuracyM ?? 10,
      request.source ?? PositionSource.GNSS,
      request.trust ?? 1.0,
      request.integrityFlags ?? 0,
      request.gnssWifiImuConsistent ?? true,
      request.serverTimeVerified ?? true,
      request.addressText ?? '',
      request.integrityAlgorithm ?? this.config.integrityAlgorithm ?? ''
    );
    if (!raw || !raw.status) return null;
    return { ...raw };
  }
}

/** Top-level entry point mirroring Mars-style module facades on all platforms. */
export class LocationSdk {
  private constructor(private module: LocationSdkModule) {}

  static async load(moduleUrl: string): Promise<LocationSdk> {
    return new LocationSdk(await loadLocationSdk(moduleUrl));
  }

  static fromModule(module: LocationSdkModule): LocationSdk {
    return new LocationSdk(module);
  }

  version(): string {
    return this.module.sdkVersion();
  }

  lastError(): string {
    return this.module.lastError();
  }

  availableAlgorithms(): AlgorithmInfo[] {
    const list = this.module.algorithmCatalog();
    const out: AlgorithmInfo[] = [];
    for (let i = 0; i < list.size(); i += 1) out.push({ ...list.get(i) });
    list.delete();
    return out;
  }

  defaultPlugins(): EnginePlugins {
    return { ...this.module.defaultPlugins() };
  }

  createClient(config: ClientConfig): LocationClient | null {
    const plugins: EnginePlugins = { ...DEFAULT_PLUGINS, ...(config.plugins ?? {}) };
    const correction = config.correction ?? {};
    const sourcePolicy = config.sourcePolicy ?? {};
    const indoor = config.indoor ?? {};
    const origin = config.origin;
    const engine = new this.module.Engine(
      origin.latitudeDeg,
      origin.longitudeDeg,
      origin.altitudeM ?? 0,
      config.enablePdr ?? false,
      config.fusionWindowS ?? 0.75,
      config.gnssGapPdrAfterS ?? 3.0,
      plugins.outlier,
      plugins.fusion,
      plugins.filter,
      plugins.pdr,
      plugins.geofence,
      plugins.correction,
      plugins.sourcePolicy,
      plugins.indoor,
      correction.eastOffsetM ?? 0,
      correction.northOffsetM ?? 0,
      correction.accuracyScale ?? 1,
      sourcePolicy.fallbackAfterS ?? 3,
      sourcePolicy.networkTrustScale ?? 0.85,
      sourcePolicy.networkAccuracyScale ?? 1.5,
      sourcePolicy.allowNetworkSources ?? true,
      indoor.referencePressureHpa ?? 1013.25,
      indoor.floorHeightM ?? 3,
      indoor.pressureHysteresisHpa ?? 0.05
    );
    if (!engine.valid()) {
      engine.delete();
      return null;
    }
    return new LocationClient(engine);
  }

  integrityEvaluate(
    integrityFlags: number,
    trust: number,
    gnssWifiImuConsistent = true,
    serverTimeVerified = true,
    minTrust = 0.5,
    blockingFlags = 0,
    algorithmName = ''
  ): IntegrityDecision {
    return {
      ...this.module.integrityEvaluate(
        integrityFlags,
        trust,
        gnssWifiImuConsistent,
        serverTimeVerified,
        minTrust,
        blockingFlags,
        algorithmName
      ),
    };
  }

  createAttendanceService(config: AttendanceConfig): AttendanceService {
    return new AttendanceService(this.module, config);
  }
}
