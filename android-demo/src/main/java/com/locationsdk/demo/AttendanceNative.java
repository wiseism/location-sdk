package com.locationsdk.demo;

/** JNI bridge to the C++ AttendanceService in the shared LocationSDK core. */
final class AttendanceNative {
    static {
        System.loadLibrary("location_sdk_jni");
    }

    private AttendanceNative() {}

    static native String nativeCheckIn(
            double officeLat,
            double officeLon,
            double officeAlt,
            double radiusM,
            String officeName,
            String userId,
            double lat,
            double lon,
            double alt,
            double timestampS,
            String timestampText,
            double accuracyM,
            int source,
            double trust,
            int integrityFlags,
            String addressText);
}