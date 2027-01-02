@file:Suppress("unused")

package com.locationsdk

/** Mirrors location_sdk::PositionSource. */
object PositionSource {
    const val UNKNOWN = 0
    const val GNSS = 1
    const val WIFI = 2
    const val CELL = 3
    const val BLUETOOTH = 4
    const val PDR = 5
    const val FUSED = 6
}

object GeofenceEventType {
    const val NONE = 0
    const val ENTERED = 1
    const val EXITED = 2
}

object GeofenceState {
    const val UNKNOWN = 0
    const val OUTSIDE = 1
    const val INSIDE = 2
    const val NOT_FOUND = -1
}

/** Mirrors ls_algorithm_category. */
object AlgorithmCategory {
    const val OUTLIER = 0
    const val FUSION = 1
    const val FILTER = 2
    const val PDR = 3
    const val GEOFENCE = 4
    const val CORRECTION = 5
    const val SOURCE_POLICY = 6
    const val INDOOR = 7
    const val INTEGRITY = 8
}

/** One runtime-discoverable algorithm implementation. */
data class AlgorithmInfo(
    val category: Int,
    val name: String,
    val summary: String,
    val isDefault: Boolean
)

/** Pluggable algorithm names selected when constructing LocationEngine. */
data class EnginePlugins(
    val outlier: String = "hampel_speed_gate",
    val fusion: String = "weighted_irls",
    val filter: String = "kalman_cv",
    val pdr: String = "weinberg_pdr",
    val geofence: String = "hysteresis_sdf",
    val correction: String = "pass_through_correction",
    val sourcePolicy: String = "strict_source_policy",
    val indoor: String = "pass_through_indoor"
) {
    companion object {
        val default = EnginePlugins()
    }
}

data class LocationEstimate(
    val valid: Boolean,
    val timestampS: Double,
    val latitudeDeg: Double,
    val longitudeDeg: Double,
    val altitudeM: Double,
    val eastM: Double,
    val northM: Double,
    val velocityEastMps: Double,
    val velocityNorthMps: Double,
    val accuracyM: Double,
    val nis: Double,
    val accepted: Boolean,
    val outlierRejected: Boolean,
    val outlierReason: Int,
    val kalmanGated: Boolean,
    val pdrOnly: Boolean,
    val source: Int
)

data class GeofenceEvent(
    val geofenceId: String,
    val type: Int,
    val timestampMs: Long,
    val eastM: Double,
    val northM: Double,
    val signedDistanceM: Double,
    val insideProbability: Double,
    val insideDurationMs: Long = 0L
)

internal object NativeEngine {
    init {
        System.loadLibrary("location_sdk_jni")
    }

    external fun nativeCreate(lat: Double, lon: Double, alt: Double): Long
    external fun nativeCreateWithPlugins(
        lat: Double, lon: Double, alt: Double,
        outlier: String?, fusion: String?, filter: String?, pdr: String?, geofence: String?
    ): Long
    external fun nativeCreateWithConfig(
        lat: Double, lon: Double, alt: Double,
        enablePdr: Boolean, fusionWindowS: Double, gnssGapPdrAfterS: Double,
        outlier: String?, fusion: String?, filter: String?, pdr: String?, geofence: String?
    ): Long
    external fun nativeCreateWithExtendedConfig(
        lat: Double, lon: Double, alt: Double,
        enablePdr: Boolean, fusionWindowS: Double, gnssGapPdrAfterS: Double,
        outlier: String?, fusion: String?, filter: String?, pdr: String?, geofence: String?,
        correction: String?, sourcePolicy: String?, indoor: String?,
        correctionEastM: Double, correctionNorthM: Double, correctionUpM: Double,
        correctionAccuracyScale: Double, sourceFallbackAfterS: Double,
        sourceNetworkTrustScale: Double, sourceNetworkAccuracyScale: Double,
        allowNetworkSources: Boolean, indoorReferencePressureHpa: Double,
        indoorFloorHeightM: Double, indoorPressureHysteresisHpa: Double
    ): Long
    external fun nativeVersion(): String
    external fun nativeDefaultPlugins(): String
    external fun nativeDefaultPluginsV2(): String
    external fun nativeLastError(): String
    external fun nativeAlgorithmCatalog(): String
    external fun nativePluginNames(handle: Long): String
    external fun nativePluginNamesV2(handle: Long): String
    external fun nativeSetCorrection(
        handle: Long, eastM: Double, northM: Double, upM: Double, accuracyScale: Double
    ): Boolean
    external fun nativeSetSourcePolicy(
        handle: Long, fallbackAfterS: Double, networkTrustScale: Double,
        networkAccuracyScale: Double, allowNetworkSources: Boolean
    ): Boolean
    external fun nativeCalibrateBarometer(handle: Long, referencePressureHpa: Double): Boolean
    external fun nativeIngestBarometer(
        handle: Long, timestampS: Double, pressureHpa: Double, indoorHint: Int
    ): String?
    external fun nativeIndoorState(handle: Long): String?
    external fun nativeIngestFingerprint(
        handle: Long, timestampS: Double, fingerprintKey: String?
    ): String?
    external fun nativeIntegrityEvaluate(
        integrityFlags: Int, trust: Double, gnssWifiImuConsistent: Boolean,
        serverTimeVerified: Boolean, minTrust: Double, blockingFlags: Int,
        algorithmName: String?
    ): String?
    external fun nativeDestroy(handle: Long)
    external fun nativeReset(handle: Long)
    external fun nativeAddCircleFence(
        handle: Long, id: String, cx: Double, cy: Double, radius: Double,
        minDwellMs: Long, exitGraceMs: Long, enterMarginM: Double, exitMarginM: Double
    ): Boolean
    external fun nativeAddPolygonFence(
        handle: Long, id: String, coordinates: DoubleArray,
        minDwellMs: Long, exitGraceMs: Long, enterMarginM: Double, exitMarginM: Double
    ): Boolean
    external fun nativeRemoveFence(handle: Long, id: String): Boolean
    external fun nativeGeofenceState(handle: Long, id: String): Int
    external fun nativeIngest(
        handle: Long, timestampS: Double, lat: Double, lon: Double, alt: Double,
        accuracyM: Double, source: Int, trust: Double
    ): DoubleArray
    external fun nativeIngestNmea(handle: Long, line: String, timestampS: Double): DoubleArray
    external fun nativeIngestImu(
        handle: Long, timestampS: Double, ax: Double, ay: Double, az: Double,
        gx: Double, gy: Double, gz: Double
    ): DoubleArray
    external fun nativePollEvent(handle: Long, idHolder: Array<String?>): DoubleArray
    external fun nativePollEvents(handle: Long, maxEvents: Int): Array<String>
    external fun nativeAttendanceCheckIn(
        officeLat: Double, officeLon: Double, officeAlt: Double, radiusM: Double,
        officeName: String?, userId: String?, lat: Double, lon: Double, alt: Double,
        timestampS: Double, timestampText: String?, accuracyM: Double, source: Int, trust: Double,
        integrityFlags: Int, addressText: String?
    ): Array<String>
    external fun nativeAttendanceCheckInEx2(
        officeLat: Double, officeLon: Double, officeAlt: Double, radiusM: Double,
        officeName: String?, userId: String?, lat: Double, lon: Double, alt: Double,
        timestampS: Double, timestampText: String?, accuracyM: Double, source: Int, trust: Double,
        integrityFlags: Int, gnssWifiImuConsistent: Boolean, serverTimeVerified: Boolean,
        addressText: String?, integrityAlgorithm: String?
    ): Array<String>
}

/**
 * Thread-safe? No: callers must serialize calls per engine instance (typical
 * usage: one positioning worker thread per engine).
 */
class LocationEngine @JvmOverloads constructor(
    originLat: Double,
    originLon: Double,
    originAlt: Double = 0.0,
    plugins: EnginePlugins = EnginePlugins.default
) : AutoCloseable {
    private var handle: Long = NativeEngine.nativeCreateWithPlugins(
        originLat, originLon, originAlt,
        plugins.outlier, plugins.fusion, plugins.filter, plugins.pdr, plugins.geofence
    )

    init {
        require(handle != 0L) {
            val detail = NativeEngine.nativeLastError()
            if (detail.isBlank()) "failed to create native LocationEngine"
            else "failed to create native LocationEngine: $detail"
        }
    }

    /** Active plugin names resolved by the native engine. */
    val activePlugins: EnginePlugins
        get() {
            checkOpen()
            val parts = NativeEngine.nativePluginNamesV2(handle).split('\n')
            require(parts.size >= 8) { "native plugin metadata unavailable" }
            return EnginePlugins(parts[0], parts[1], parts[2], parts[3], parts[4],
                parts[5], parts[6], parts[7])
        }

    companion object {
        /** Discovery for all built-in and registered algorithm plugins. */
        @JvmStatic
        fun availableAlgorithms(): List<AlgorithmInfo> =
            NativeEngine.nativeAlgorithmCatalog().lineSequence()
                .filter { it.isNotBlank() }
                .mapNotNull { line ->
                    val cols = line.split('\t')
                    if (cols.size < 4) return@mapNotNull null
                    AlgorithmInfo(
                        category = cols[0].toIntOrNull() ?: return@mapNotNull null,
                        name = cols[1],
                        summary = cols[2],
                        isDefault = cols[3] == "1"
                    )
                }
                .toList()
    }

    fun addCircleFence(
        id: String, centerEastM: Double, centerNorthM: Double, radiusM: Double,
        minDwellMs: Long = 0L, exitGraceMs: Long = 0L,
        enterMarginM: Double = 0.0, exitMarginM: Double = 0.0
    ): Boolean {
        checkOpen()
        return NativeEngine.nativeAddCircleFence(
            handle, id, centerEastM, centerNorthM, radiusM,
            minDwellMs, exitGraceMs, enterMarginM, exitMarginM
        )
    }

    /** Coordinates as [x0, y0, x1, y1, ...] in local ENU meters. */
    fun addPolygonFence(
        id: String, coordinates: DoubleArray,
        minDwellMs: Long = 0L, exitGraceMs: Long = 0L,
        enterMarginM: Double = 0.0, exitMarginM: Double = 0.0
    ): Boolean {
        checkOpen()
        return NativeEngine.nativeAddPolygonFence(
            handle, id, coordinates, minDwellMs, exitGraceMs, enterMarginM, exitMarginM
        )
    }

    fun geofenceState(id: String): Int {
        checkOpen()
        return NativeEngine.nativeGeofenceState(handle, id)
    }

    fun reset() {
        checkOpen()
        NativeEngine.nativeReset(handle)
    }

    fun ingest(
        timestampS: Double, lat: Double, lon: Double, alt: Double = 0.0,
        accuracyM: Double, source: Int = PositionSource.GNSS, trust: Double = 1.0
    ): LocationEstimate? {
        checkOpen()
        return parseEstimate(
            NativeEngine.nativeIngest(handle, timestampS, lat, lon, alt, accuracyM, source, trust)
        )
    }

    /** Returns null when no event is queued. */
    fun pollEvent(): GeofenceEvent? {
        checkOpen()
        val idHolder = arrayOfNulls<String>(1)
        val values = NativeEngine.nativePollEvent(handle, idHolder)
        if (values.size < 6 || values[0] == 0.0) return null
        return GeofenceEvent(
            geofenceId = idHolder[0] ?: "",
            type = values[0].toInt(),
            timestampMs = values[1].toLong(),
            eastM = values[2],
            northM = values[3],
            signedDistanceM = values[4],
            insideProbability = values[5]
        )
    }

    override fun close() {
        if (handle != 0L) {
            NativeEngine.nativeDestroy(handle)
            handle = 0L
        }
    }

    private fun checkOpen() {
        check(handle != 0L) { "LocationEngine is closed" }
    }
}