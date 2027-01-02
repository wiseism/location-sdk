package com.locationsdk;

/**
 * Host-JDK smoke test for the JNI bridge. Class name and native method names
 * intentionally match the Kotlin `NativeEngine` declarations so the JNI symbols
 * exported by location_sdk_jni.cpp resolve without extra registration.
 */
public final class NativeEngine {
    static native long nativeCreate(double lat, double lon, double alt);
    static native long nativeCreateWithPlugins(
            double lat, double lon, double alt,
            String outlier, String fusion, String filter, String pdr, String geofence);
    static native long nativeCreateWithConfig(
            double lat, double lon, double alt,
            boolean enablePdr, double fusionWindowS, double gnssGapPdrAfterS,
            String outlier, String fusion, String filter, String pdr, String geofence);
    static native String nativeVersion();
    static native String nativeDefaultPlugins();
    static native String nativeLastError();
    static native String nativeAlgorithmCatalog();
    static native String nativePluginNames(long handle);
    static native void nativeDestroy(long handle);
    static native void nativeReset(long handle);
    static native boolean nativeAddCircleFence(
            long handle, String id, double cx, double cy, double radius,
            long minDwellMs, long exitGraceMs, double enterMarginM, double exitMarginM);
    static native boolean nativeAddPolygonFence(
            long handle, String id, double[] coordinates,
            long minDwellMs, long exitGraceMs, double enterMarginM, double exitMarginM);
    static native boolean nativeRemoveFence(long handle, String id);
    static native int nativeGeofenceState(long handle, String id);
    static native double[] nativeIngest(
            long handle, double timestampS, double lat, double lon, double alt,
            double accuracyM, int source, double trust);
    static native double[] nativeIngestNmea(long handle, String line, double timestampS);
    static native double[] nativeIngestImu(
            long handle, double timestampS, double ax, double ay, double az,
            double gx, double gy, double gz);
    static native double[] nativePollEvent(long handle, String[] idHolder);
    static native String[] nativePollEvents(long handle, int maxEvents);
    static native String[] nativeAttendanceCheckIn(
            double officeLat, double officeLon, double officeAlt, double radiusM,
            String officeName, String userId, double lat, double lon, double alt,
            double timestampS, String timestampText, double accuracyM, int source, double trust,
            int integrityFlags, String addressText);

    private static void check(boolean condition, String message) {
        if (!condition) {
            throw new AssertionError(message);
        }
    }

    public static void main(String[] args) {
        System.loadLibrary("location_sdk_jni");

        check("0.4.0".equals(nativeVersion()), "unexpected native version: " + nativeVersion());
        check("hampel_speed_gate\nweighted_irls\nkalman_cv\nweinberg_pdr\nhysteresis_sdf".equals(
                nativeDefaultPlugins()), "unexpected default plugins: " + nativeDefaultPlugins());

        final String catalog = nativeAlgorithmCatalog();
        check(catalog.contains("kalman_cv"), "algorithm catalog missing kalman_cv");
        check(catalog.contains("instant_geofence"), "algorithm catalog missing instant_geofence");

        final long pluginEngine = nativeCreateWithPlugins(
                31.8206, 117.2272, 30.0,
                "speed_gate", "weighted_mean", "kalman_cv_fixed_q", "fixed_stride_pdr", "instant_geofence");
        check(pluginEngine != 0L, "nativeCreateWithPlugins returned null handle");
        final String pluginNames = nativePluginNames(pluginEngine);
        check(pluginNames.equals(
                "speed_gate\nweighted_mean\nkalman_cv_fixed_q\nfixed_stride_pdr\ninstant_geofence"),
                "unexpected active plugin names: " + pluginNames);
        double[] pluginEst = nativeIngest(pluginEngine, 0.0, 31.8206, 117.2272, 30.0, 5.0, 1, 1.0);
        check(pluginEst[0] == 1.0 && pluginEst[6] == 1.0, "plugin engine ingest failed");
        nativeDestroy(pluginEngine);

        final long badEngine = nativeCreateWithPlugins(
                31.8206, 117.2272, 30.0,
                "no_such_plugin", null, null, null, null);
        check(badEngine == 0L, "unknown plugin should fail engine creation");
        check(nativeLastError().contains("no_such_plugin"),
                "last error should mention unknown plugin: " + nativeLastError());

        final long engine = nativeCreate(31.8206, 117.2272, 30.0);
        check(engine != 0L, "nativeCreate returned null handle");
        check(nativeGeofenceState(engine, "missing") == -1, "missing fence should be NOT_FOUND");

        check(nativeAddCircleFence(engine, "office", 0.0, 0.0, 20.0, 0L, 0L, 2.0, 2.0),
                "add circle fence failed");
        check(nativeGeofenceState(engine, "office") == 0, "initial state should be UNKNOWN");

        // 30 m north of origin -> outside the 20 m circle.
        final double northLat = 31.8206 + 30.0 / 111319.49;
        double[] est = nativeIngest(engine, 0.0, northLat, 117.2272, 30.0, 5.0, 1, 1.0);
        check(est.length == 17, "unexpected estimate array length: " + est.length);
        check(est[0] == 1.0, "estimate should be valid");
        check(est[6] == 1.0, "measurement should be accepted");
        check(Math.abs(est[2] - 30.0) < 0.5, "north position mismatch: " + est[2]);
        check(nativeGeofenceState(engine, "office") == 1, "state should be OUTSIDE");

        // Move to origin -> inside circle, ENTER event queued.
        est = nativeIngest(engine, 2.0, 31.8206, 117.2272, 30.0, 5.0, 1, 1.0);
        check(est[0] == 1.0 && est[6] == 1.0, "second measurement should be accepted");
        check(nativeGeofenceState(engine, "office") == 2, "state should be INSIDE");

        String[] holder = new String[1];
        double[] ev = nativePollEvent(engine, holder);
        check(ev[0] == 1.0, "expected ENTER event, got type " + ev[0]);
        check("office".equals(holder[0]), "expected office fence id, got " + holder[0]);
        check(ev[5] > 0.9, "inside probability should be high: " + ev[5]);
        check(nativePollEvent(engine, holder)[0] == 0.0, "event queue should be drained");

        // Polygon fence: origin is inside [-10,10]^2 -> ENTER event.
        final double[] square = {-10.0, -10.0, 10.0, -10.0, 10.0, 10.0, -10.0, 10.0};
        check(nativeAddPolygonFence(engine, "square", square, 0L, 0L, 0.0, 0.0),
                "add polygon fence failed");
        est = nativeIngest(engine, 3.0, 31.8206, 117.2272, 30.0, 5.0, 1, 1.0);
        check(nativeGeofenceState(engine, "square") == 2, "polygon state should be INSIDE");
        ev = nativePollEvent(engine, holder);
        check(ev[0] == 1.0 && "square".equals(holder[0]), "expected square ENTER event");

        // Outlier: a 1000 m jump after 1 s must be rejected rather than entering the filter.
        final double farLat = 31.8206 + 1000.0 / 111319.49;
        est = nativeIngest(engine, 4.0, farLat, 117.2272, 30.0, 5.0, 1, 1.0);
        check(est[6] == 0.0, "1000 m jump should be rejected");
        check(est[7] != 0.0, "outlier reason should be populated");
        check(Math.abs(est[2]) < 5.0, "estimate should stay near origin, got " + est[2]);

        // Invalid source code: C API returns 0 and JNI returns an empty array.
        est = nativeIngest(engine, 5.0, 31.8206, 117.2272, 30.0, 5.0, 99, 1.0);
        check(est.length == 0, "invalid source should not produce an estimate");

        nativeDestroy(engine);

        // Unified client native primitives: config creation, reset/remove, pollEvents, NMEA/IMU.
        final long configured = nativeCreateWithConfig(
                31.8206, 117.2272, 30.0, true, 0.5, 2.0,
                "speed_gate", "weighted_mean", "kalman_cv_fixed_q", "fixed_stride_pdr", "instant_geofence");
        check(configured != 0L, "nativeCreateWithConfig returned null handle");
        check("speed_gate\nweighted_mean\nkalman_cv_fixed_q\nfixed_stride_pdr\ninstant_geofence".equals(
                nativePluginNames(configured)), "configured plugin names mismatch");
        check(nativeAddCircleFence(configured, "cfg", 0.0, 0.0, 20.0, 0L, 0L, 0.0, 0.0),
                "configured circle fence failed");
        double[] cfgEst = nativeIngest(configured, 0.0, 31.8206, 117.2272, 30.0, 5.0, 1, 1.0);
        check(cfgEst.length == 17 && cfgEst[0] == 1.0 && cfgEst[6] == 1.0,
                "configured engine ingest failed");
        String[] cfgEvents = nativePollEvents(configured, 4);
        check(cfgEvents.length == 1 && cfgEvents[0].endsWith("\tcfg"),
                "unexpected configured poll events length=" + cfgEvents.length);
        check(nativeRemoveFence(configured, "cfg"), "removeFence should succeed");
        check(!nativeRemoveFence(configured, "cfg"), "second removeFence should be false");
        nativeReset(configured);
        check(nativePollEvents(configured, 4).length == 0, "reset should drain events");

        final String nmeaBody = "GNGGA,120000.00,3149.23600,N,11713.63200,E,1,12,0.9,30.0,M,-5.0,M,,";
        int checksum = 0;
        for (int i = 0; i < nmeaBody.length(); i++) checksum ^= nmeaBody.charAt(i);
        final String nmeaLine = "$" + nmeaBody + "*" + String.format("%02X", checksum);
        double[] nmeaEst = nativeIngestNmea(configured, nmeaLine, 2.0);
        check(nmeaEst.length == 17 && nmeaEst[0] == 1.0, "NMEA ingest failed");
        double[] imuEst = nativeIngestImu(configured, 2.0, 0.0, 0.0, 9.80665, 0.0, 0.0, 0.0);
        check(imuEst.length == 17, "IMU ingest failed");
        nativeDestroy(configured);

        String[] attest = nativeAttendanceCheckIn(
                31.8206, 117.2272, 30.0, 50.0, "Hefei HQ", "U1001",
                31.8206, 117.2272, 30.0, 1700000000.0, "", 5.0, 1, 1.0, 0,
                "安徽省合肥市蜀山区黄山路1号");
        check(attest.length == 15 && "1".equals(attest[0]) && "SUCCESS".equals(attest[1]),
                "attendance check-in failed");
        check("安徽省合肥市蜀山区黄山路1号".equals(attest[5]),
                "attendance address mismatch: " + attest[5]);
        check(Math.abs(Double.parseDouble(attest[7])) < 0.5,
                "attendance distance mismatch: " + attest[7]);

        String[] blocked = nativeAttendanceCheckIn(
                31.8206, 117.2272, 30.0, 50.0, "Hefei HQ", "U1001",
                31.8206, 117.2272, 30.0, 1700000001.0, "", 5.0, 1, 0.2, 1, "address");
        check(blocked.length == 15 && "0".equals(blocked[0]) && "REJECTED_INTEGRITY".equals(blocked[1]),
                "integrity rejection mismatch: " + (blocked.length > 1 ? blocked[1] : "empty"));
        System.out.println("JNI smoke test OK");
    }
}