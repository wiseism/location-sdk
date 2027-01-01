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
    val geofence: String = "hysteresis_sdf"
) {
    companion object {
        val default = EnginePlugins()
    }
}

data class LocationEstimate(
    val valid: Boolean,
    val eastM: Double,
    val northM: Double,
    val accuracyM: Double,
    val latitudeDeg: Double,
    val longitudeDeg: Double,
    val accepted: Boolean,
    val outlierReason: Int,
    val source: Int
)

data class GeofenceEvent(
    val geofenceId: String,
    val type: Int,
    val timestampMs: Long,
    val eastM: Double,
    val northM: Double,
    val signedDistanceM: Double,
    val insideProbability: Double
)

private object NativeEngine {
    init {
        System.loadLibrary("location_sdk_jni")
    }

    external fun nativeCreate(lat: Double, lon: Double, alt: Double): Long
    external fun nativeCreateWithPlugins(
        lat: Double, lon: Double, alt: Double,
        outlier: String?, fusion: String?, filter: String?, pdr: String?, geofence: String?
    ): Long
    external fun nativeLastError(): String
    external fun nativeAlgorithmCatalog(): String
    external fun nativePluginNames(handle: Long): String
    external fun nativeDestroy(handle: Long)
    external fun nativeAddCircleFence(
        handle: Long, id: String, cx: Double, cy: Double, radius: Double,
        minDwellMs: Long, exitGraceMs: Long, enterMarginM: Double, exitMarginM: Double
    ): Boolean
    external fun nativeAddPolygonFence(
        handle: Long, id: String, coordinates: DoubleArray,
        minDwellMs: Long, exitGraceMs: Long, enterMarginM: Double, exitMarginM: Double
    ): Boolean
    external fun nativeGeofenceState(handle: Long, id: String): Int
    external fun nativeIngest(
        handle: Long, timestampS: Double, lat: Double, lon: Double, alt: Double,
        accuracyM: Double, source: Int, trust: Double
    ): DoubleArray
    external fun nativePollEvent(handle: Long, idHolder: Array<String?>): DoubleArray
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
            val parts = NativeEngine.nativePluginNames(handle).split('\n')
            require(parts.size >= 5) { "native plugin metadata unavailable" }
            return EnginePlugins(parts[0], parts[1], parts[2], parts[3], parts[4])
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

    fun ingest(
        timestampS: Double, lat: Double, lon: Double, alt: Double = 0.0,
        accuracyM: Double, source: Int = PositionSource.GNSS, trust: Double = 1.0
    ): LocationEstimate? {
        checkOpen()
        val values = NativeEngine.nativeIngest(
            handle, timestampS, lat, lon, alt, accuracyM, source, trust
        )
        if (values.size < 9) return null
        return LocationEstimate(
            valid = values[0] != 0.0,
            eastM = values[1],
            northM = values[2],
            accuracyM = values[3],
            latitudeDeg = values[4],
            longitudeDeg = values[5],
            accepted = values[6] != 0.0,
            outlierReason = values[7].toInt(),
            source = values[8].toInt()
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