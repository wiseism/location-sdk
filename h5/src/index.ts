/* TypeScript wrapper for the Emscripten WASM module built from h5/CMakeLists.txt. */

export interface Estimate {
  valid: boolean;
  timestampS: number;
  eastM: number;
  northM: number;
  accuracyM: number;
  latitudeDeg: number;
  longitudeDeg: number;
  accepted: boolean;
  outlierRejected: boolean;
  outlierReason: number;
  pdrOnly: boolean;
  source: number;
}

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
}

export const DEFAULT_PLUGINS: Readonly<EnginePlugins> = Object.freeze({
  outlier: 'hampel_speed_gate',
  fusion: 'weighted_irls',
  filter: 'kalman_cv',
  pdr: 'weinberg_pdr',
  geofence: 'hysteresis_sdf',
});

export interface AlgorithmInfoList {
  size(): number;
  get(index: number): AlgorithmInfo;
  delete(): void;
}

export interface WasmEngine {
  valid(): boolean;
  activePlugins(): EnginePlugins;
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
  geofenceState(id: string): number;
  ingest(
    timestampS: number,
    latitudeDeg: number,
    longitudeDeg: number,
    altitudeM: number,
    accuracyM: number,
    source: number,
    trust: number
  ): Estimate;
  pollEvents(maxEvents: number): { size(): number; get(i: number): GeofenceEvent; delete(): void };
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
  };
  sdkVersion(): string;
  lastError(): string;
  algorithmCatalog(): AlgorithmInfoList;
  defaultPlugins(): EnginePlugins;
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

/** High-level helper mirroring the native multi-language API. */
export class LocationClient {
  private engine: WasmEngine;

  constructor(
    private module: LocationSdkModule,
    originLat: number,
    originLon: number,
    originAlt = 0,
    plugins?: Partial<EnginePlugins>
  ) {
    if (plugins) {
      const resolved: EnginePlugins = { ...DEFAULT_PLUGINS, ...plugins };
      this.engine = new module.Engine(
        originLat,
        originLon,
        originAlt,
        resolved.outlier,
        resolved.fusion,
        resolved.filter,
        resolved.pdr,
        resolved.geofence
      );
    } else {
      this.engine = new module.Engine(originLat, originLon, originAlt);
    }
  }

  /** True when the native engine accepted all selected plugins. */
  get isValid(): boolean {
    return this.engine.valid();
  }

  /** Active plugin names resolved by the native engine. */
  get activePlugins(): EnginePlugins {
    return { ...this.engine.activePlugins() };
  }

  /** Discovery for all built-in and registered algorithm plugins. */
  static availableAlgorithms(module: LocationSdkModule): AlgorithmInfo[] {
    const list = module.algorithmCatalog();
    const out: AlgorithmInfo[] = [];
    for (let i = 0; i < list.size(); i += 1) out.push({ ...list.get(i) });
    list.delete();
    return out;
  }

  static defaultPlugins(module: LocationSdkModule): EnginePlugins {
    return { ...module.defaultPlugins() };
  }

  static lastError(module: LocationSdkModule): string {
    return module.lastError();
  }

  addCircleFence(id: string, cx: number, cy: number, radius: number, dwellMs = 0, graceMs = 0): boolean {
    return this.engine.addCircleFence(id, cx, cy, radius, dwellMs, graceMs, 0, 0);
  }

  ingest(timestampS: number, lat: number, lon: number, alt: number, accuracyM: number, source = 1): Estimate {
    return this.engine.ingest(timestampS, lat, lon, alt, accuracyM, source, 1.0);
  }

  pollEvents(maxEvents = 8): GeofenceEvent[] {
    const list = this.engine.pollEvents(maxEvents);
    const out: GeofenceEvent[] = [];
    for (let i = 0; i < list.size(); i += 1) out.push({ ...list.get(i) });
    list.delete();
    return out;
  }

  close(): void {
    this.engine.delete();
  }
}
