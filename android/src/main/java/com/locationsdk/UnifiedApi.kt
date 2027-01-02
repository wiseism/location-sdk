package com.locationsdk

/** Cross-platform unified data model: geographic point. */
data class GeoPoint(
    val latitudeDeg: Double,
    val longitudeDeg: Double,
    val altitudeM: Double = 0.0
)

/** Local East/North coordinates in meters. */
data class Vec2(val eastM: Double, val northM: Double)

data class CorrectionConfig(
    val eastOffsetM: Double = 0.0,
    val northOffsetM: Double = 0.0,
    val upOffsetM: Double = 0.0,
    val accuracyScale: Double = 1.0
)

data class SourcePolicyConfig(
    val fallbackAfterS: Double = 3.0,
    val networkTrustScale: Double = 0.85,
    val networkAccuracyScale: Double = 1.5,
    val allowNetworkSources: Boolean = true
)

data class IndoorConfig(
    val referencePressureHpa: Double = 1013.25,
    val floorHeightM: Double = 3.0,
    val pressureHysteresisHpa: Double = 0.05
)

data class IndoorState(
    val valid: Boolean,
    val floorKnown: Boolean,
    val floor: Int,
    val floorId: String,
    val indoor: Boolean,
    val indoorConfidence: Double,
    val relativeAltitudeM: Double,
    val pressureHpa: Double,
    val source: String
)

data class IntegrityDecision(
    val allowed: Boolean,
    val riskScore: Double,
    val integrity: String,
    val reason: String,
    val observedFlags: Int,
    val blockingFlags: Int
)

data class ClientConfig(
    val origin: GeoPoint,
    val plugins: EnginePlugins = EnginePlugins.default,
    val enablePdr: Boolean = false,
    val fusionWindowS: Double = 0.75,
    val gnssGapPdrAfterS: Double = 3.0,
    val correction: CorrectionConfig = CorrectionConfig(),
    val sourcePolicy: SourcePolicyConfig = SourcePolicyConfig(),
    val indoor: IndoorConfig = IndoorConfig()
)

data class LocationSample(
    val timestampS: Double,
    val latitudeDeg: Double,
    val longitudeDeg: Double,
    val altitudeM: Double = 0.0,
    val accuracyM: Double,
    val source: Int = PositionSource.GNSS,
    val trust: Double = 1.0
)

data class ImuSample(
    val timestampS: Double,
    val ax: Double,
    val ay: Double,
    val az: Double,
    val gx: Double,
    val gy: Double,
    val gz: Double
)

data class FenceOptions(
    val minDwellMs: Long = 0L,
    val exitGraceMs: Long = 0L,
    val enterMarginM: Double = 0.0,
    val exitMarginM: Double = 0.0
)

data class AttendanceConfig(
    val office: GeoPoint,
    val radiusM: Double = 50.0,
    val officeName: String = "",
    val integrityAlgorithm: String = ""
)

data class AttendanceRequest(
    val userId: String,
    val position: GeoPoint,
    val timestampS: Double,
    val timestampText: String = "",
    val accuracyM: Double = 10.0,
    val source: Int = PositionSource.GNSS,
    val trust: Double = 1.0,
    val integrityFlags: Int = 0,
    val addressText: String = "",
    val gnssWifiImuConsistent: Boolean = true,
    val serverTimeVerified: Boolean = true,
    val integrityAlgorithm: String = ""
)

data class AttendanceResult(
    val success: Boolean,
    val status: String,
    val reason: String,
    val userId: String,
    val timestamp: String,
    val address: String,
    val officeName: String,
    val distanceM: Double,
    val radiusM: Double,
    val accuracyM: Double,
    val latitudeDeg: Double,
    val longitudeDeg: Double,
    val altitudeM: Double,
    val integrity: String,
    val plainText: String,
    val integrityRiskScore: Double = 0.0
)

internal fun parseIndoorState(line: String?): IndoorState? {
    if (line.isNullOrBlank()) return null
    val cols = line.split('\t')
    if (cols.size < 9) return null
    return IndoorState(
        valid = cols[0] == "1",
        floorKnown = cols[1] == "1",
        floor = cols[2].toIntOrNull() ?: 0,
        floorId = cols[3],
        indoor = cols[4] == "1",
        indoorConfidence = cols[5].toDoubleOrNull() ?: 0.0,
        relativeAltitudeM = cols[6].toDoubleOrNull() ?: 0.0,
        pressureHpa = cols[7].toDoubleOrNull() ?: 0.0,
        source = cols[8]
    )
}

internal fun parseIntegrityDecision(line: String?): IntegrityDecision? {
    if (line.isNullOrBlank()) return null
    val cols = line.split('\t', limit = 6)
    if (cols.size < 6) return null
    return IntegrityDecision(
        allowed = cols[0] == "1",
        riskScore = cols[1].toDoubleOrNull() ?: 0.0,
        observedFlags = cols[2].toIntOrNull() ?: 0,
        blockingFlags = cols[3].toIntOrNull() ?: 0,
        integrity = cols[4],
        reason = cols[5]
    )
}

internal fun parseEstimate(values: DoubleArray): LocationEstimate? {
    if (values.size < 17) return null
    return LocationEstimate(
        valid = values[0] != 0.0,
        eastM = values[1],
        northM = values[2],
        accuracyM = values[3],
        latitudeDeg = values[4],
        longitudeDeg = values[5],
        accepted = values[6] != 0.0,
        outlierReason = values[7].toInt(),
        source = values[8].toInt(),
        timestampS = values[9],
        altitudeM = values[10],
        velocityEastMps = values[11],
        velocityNorthMps = values[12],
        nis = values[13],
        outlierRejected = values[14] != 0.0,
        kalmanGated = values[15] != 0.0,
        pdrOnly = values[16] != 0.0
    )
}

/** Module-level facade shared by all platforms. */
object LocationSdk {
    fun version(): String = NativeEngine.nativeVersion()

    fun lastError(): String = NativeEngine.nativeLastError()

    fun availableAlgorithms(): List<AlgorithmInfo> = LocationEngine.availableAlgorithms()

    fun defaultPlugins(): EnginePlugins {
        val parts = NativeEngine.nativeDefaultPluginsV2().split('\n')
        if (parts.size < 8 || parts.any { it.isBlank() }) return EnginePlugins.default
        return EnginePlugins(parts[0], parts[1], parts[2], parts[3], parts[4],
            parts[5], parts[6], parts[7])
    }

    /** Returns null when configuration or native engine creation fails; inspect lastError(). */
    fun createClient(config: ClientConfig): LocationClient? {
        val handle = NativeEngine.nativeCreateWithExtendedConfig(
            config.origin.latitudeDeg, config.origin.longitudeDeg, config.origin.altitudeM,
            config.enablePdr, config.fusionWindowS, config.gnssGapPdrAfterS,
            config.plugins.outlier, config.plugins.fusion, config.plugins.filter,
            config.plugins.pdr, config.plugins.geofence,
            config.plugins.correction, config.plugins.sourcePolicy, config.plugins.indoor,
            config.correction.eastOffsetM, config.correction.northOffsetM,
            config.correction.upOffsetM, config.correction.accuracyScale,
            config.sourcePolicy.fallbackAfterS, config.sourcePolicy.networkTrustScale,
            config.sourcePolicy.networkAccuracyScale, config.sourcePolicy.allowNetworkSources,
            config.indoor.referencePressureHpa, config.indoor.floorHeightM,
            config.indoor.pressureHysteresisHpa
        )
        return if (handle == 0L) null else LocationClient(handle)
    }

    fun integrityEvaluate(
        integrityFlags: Int,
        trust: Double,
        gnssWifiImuConsistent: Boolean = true,
        serverTimeVerified: Boolean = true,
        minTrust: Double = 0.5,
        blockingFlags: Int = 0,
        algorithmName: String = ""
    ): IntegrityDecision? = parseIntegrityDecision(
        NativeEngine.nativeIntegrityEvaluate(
            integrityFlags, trust, gnssWifiImuConsistent, serverTimeVerified,
            minTrust, blockingFlags, algorithmName
        )
    )

    fun createAttendanceService(config: AttendanceConfig): AttendanceService = AttendanceService(config)
}

/** Unified positioning and geofencing facade, mirroring C++/iOS/H5 LocationClient. */
class LocationClient internal constructor(private var handle: Long) : AutoCloseable {
    val isValid: Boolean
        get() = handle != 0L

    val activePlugins: EnginePlugins?
        get() {
            if (handle == 0L) return null
            val parts = NativeEngine.nativePluginNamesV2(handle).split('\n')
            if (parts.size < 8) return null
            return EnginePlugins(parts[0], parts[1], parts[2], parts[3], parts[4],
                parts[5], parts[6], parts[7])
        }

    fun reset() {
        if (handle != 0L) NativeEngine.nativeReset(handle)
    }

    fun setCorrection(config: CorrectionConfig): Boolean {
        if (handle == 0L) return false
        return NativeEngine.nativeSetCorrection(
            handle, config.eastOffsetM, config.northOffsetM, config.upOffsetM, config.accuracyScale
        )
    }

    fun setSourcePolicy(config: SourcePolicyConfig): Boolean {
        if (handle == 0L) return false
        return NativeEngine.nativeSetSourcePolicy(
            handle, config.fallbackAfterS, config.networkTrustScale,
            config.networkAccuracyScale, config.allowNetworkSources
        )
    }

    fun calibrateBarometer(referencePressureHpa: Double): Boolean {
        if (handle == 0L) return false
        return NativeEngine.nativeCalibrateBarometer(handle, referencePressureHpa)
    }

    fun ingestBarometer(timestampS: Double, pressureHpa: Double, indoorHint: Int = -1): IndoorState? {
        if (handle == 0L) return null
        return parseIndoorState(
            NativeEngine.nativeIngestBarometer(handle, timestampS, pressureHpa, indoorHint)
        )
    }

    fun ingestFingerprint(timestampS: Double, fingerprintKey: String): IndoorState? {
        if (handle == 0L) return null
        return parseIndoorState(NativeEngine.nativeIngestFingerprint(handle, timestampS, fingerprintKey))
    }

    val indoorState: IndoorState?
        get() = if (handle == 0L) null else parseIndoorState(NativeEngine.nativeIndoorState(handle))

    fun ingest(sample: LocationSample): LocationEstimate? {
        if (handle == 0L) return null
        return parseEstimate(
            NativeEngine.nativeIngest(
                handle, sample.timestampS, sample.latitudeDeg, sample.longitudeDeg,
                sample.altitudeM, sample.accuracyM, sample.source, sample.trust
            )
        )
    }

    fun ingestNmea(line: String, timestampS: Double): LocationEstimate? {
        if (handle == 0L) return null
        return parseEstimate(NativeEngine.nativeIngestNmea(handle, line, timestampS))
    }

    fun ingestImu(sample: ImuSample): LocationEstimate? {
        if (handle == 0L) return null
        return parseEstimate(
            NativeEngine.nativeIngestImu(
                handle, sample.timestampS, sample.ax, sample.ay, sample.az,
                sample.gx, sample.gy, sample.gz
            )
        )
    }

    fun addCircleFence(
        id: String,
        center: Vec2,
        radiusM: Double,
        options: FenceOptions = FenceOptions()
    ): Boolean {
        if (handle == 0L) return false
        return NativeEngine.nativeAddCircleFence(
            handle, id, center.eastM, center.northM, radiusM,
            options.minDwellMs, options.exitGraceMs, options.enterMarginM, options.exitMarginM
        )
    }

    fun addPolygonFence(
        id: String,
        vertices: List<Vec2>,
        options: FenceOptions = FenceOptions()
    ): Boolean {
        if (handle == 0L || vertices.size < 3) return false
        val coordinates = DoubleArray(vertices.size * 2)
        for (i in vertices.indices) {
            coordinates[i * 2] = vertices[i].eastM
            coordinates[i * 2 + 1] = vertices[i].northM
        }
        return NativeEngine.nativeAddPolygonFence(
            handle, id, coordinates,
            options.minDwellMs, options.exitGraceMs, options.enterMarginM, options.exitMarginM
        )
    }

    fun removeFence(id: String): Boolean {
        if (handle == 0L) return false
        return NativeEngine.nativeRemoveFence(handle, id)
    }

    fun geofenceState(id: String): Int {
        if (handle == 0L) return GeofenceState.NOT_FOUND
        return NativeEngine.nativeGeofenceState(handle, id)
    }

    fun pollEvents(maxEvents: Int = 8): List<GeofenceEvent> {
        if (handle == 0L || maxEvents <= 0) return emptyList()
        return NativeEngine.nativePollEvents(handle, maxEvents).mapNotNull { line ->
            val cols = line.split('\t', limit = 8)
            if (cols.size < 8) return@mapNotNull null
            GeofenceEvent(
                geofenceId = cols[7],
                type = cols[0].toIntOrNull() ?: GeofenceEventType.NONE,
                timestampMs = cols[1].toDoubleOrNull()?.toLong() ?: 0L,
                eastM = cols[2].toDoubleOrNull() ?: 0.0,
                northM = cols[3].toDoubleOrNull() ?: 0.0,
                signedDistanceM = cols[4].toDoubleOrNull() ?: 0.0,
                insideProbability = cols[5].toDoubleOrNull() ?: 0.0,
                insideDurationMs = cols[6].toDoubleOrNull()?.toLong() ?: 0L
            )
        }
    }

    override fun close() {
        if (handle != 0L) {
            NativeEngine.nativeDestroy(handle)
            handle = 0L
        }
    }
}

/** Stateless attendance check-in facade aligned with C++/iOS/H5 AttendanceService. */
class AttendanceService(val config: AttendanceConfig) {
    fun checkIn(request: AttendanceRequest): AttendanceResult? {
        val fields = NativeEngine.nativeAttendanceCheckInEx2(
            config.office.latitudeDeg, config.office.longitudeDeg, config.office.altitudeM,
            config.radiusM, config.officeName, request.userId,
            request.position.latitudeDeg, request.position.longitudeDeg, request.position.altitudeM,
            request.timestampS, request.timestampText, request.accuracyM, request.source,
            request.trust, request.integrityFlags, request.gnssWifiImuConsistent,
            request.serverTimeVerified, request.addressText,
            request.integrityAlgorithm.ifEmpty { config.integrityAlgorithm }
        )
        if (fields.size < 16) return null
        return AttendanceResult(
            success = fields[0] == "1",
            status = fields[1],
            reason = fields[2],
            userId = fields[3],
            timestamp = fields[4],
            address = fields[5],
            officeName = fields[6],
            distanceM = fields[7].toDoubleOrNull() ?: 0.0,
            radiusM = fields[8].toDoubleOrNull() ?: 0.0,
            accuracyM = fields[9].toDoubleOrNull() ?: 0.0,
            latitudeDeg = fields[10].toDoubleOrNull() ?: 0.0,
            longitudeDeg = fields[11].toDoubleOrNull() ?: 0.0,
            altitudeM = fields[12].toDoubleOrNull() ?: 0.0,
            integrity = fields[13],
            plainText = fields[14],
            integrityRiskScore = fields[15].toDoubleOrNull() ?: 0.0
        )
    }
}
