package com.locationsdk.demo;

import android.content.Context;
import android.content.pm.PackageInfo;
import android.location.Location;
import android.os.Build;
import android.provider.Settings;

import java.io.File;

/**
 * Client-side P0 device integrity checks for attendance.
 *
 * Flags mirror location_sdk::AttendanceIntegrityFlag / ls_attendance_integrity_flag in core.
 * The result bitmask is passed through JNI to AttendanceService so the core rejects untrusted
 * punches and still writes an auditable record with integrity=<flag>.
 */
final class IntegrityChecker {
    static final int FLAG_NONE = 0;
    static final int FLAG_MOCK_LOCATION = 1;
    static final int FLAG_DEVELOPER_OPTIONS = 1 << 1;
    static final int FLAG_USB_DEBUGGING = 1 << 2;
    static final int FLAG_EMULATOR = 1 << 3;
    static final int FLAG_ROOTED = 1 << 4;
    static final int FLAG_VIRTUAL_LOCATION_APP = 1 << 5;

    private static final String[] ROOT_PATHS = new String[]{
            "/system/app/Superuser.apk",
            "/sbin/su",
            "/system/bin/su",
            "/system/xbin/su",
            "/data/local/xbin/su",
            "/data/local/bin/su",
            "/system/sd/xbin/su",
            "/system/bin/failsafe/su",
            "/data/local/su",
            "/su/bin/su"
    };

    // Known virtual-location / mock-GPS packages; matched via <queries> in AndroidManifest.
    private static final String[] VIRTUAL_LOCATION_PACKAGES = new String[]{
            "com.lexa.fakegps",
            "com.incorporateapps.fakegps.fre",
            "com.blogspot.newapphorizons.fakegps",
            "ru.gavrikov.mocklocations",
            "com.fake.gps.location",
            "com.location.mock.fake.gps"
    };

    private IntegrityChecker() {}

    static final class Report {
        final int flags;
        final String detail;

        Report(int flags, String detail) {
            this.flags = flags;
            this.detail = detail;
        }

        boolean blocked() {
            return flags != FLAG_NONE;
        }
    }

    static Report inspect(Context context, Location location) {
        int flags = FLAG_NONE;
        StringBuilder detail = new StringBuilder();
        if (isMockLocation(location)) {
            flags |= FLAG_MOCK_LOCATION;
            append(detail, "mock_location");
        }
        if (isEmulator()) {
            flags |= FLAG_EMULATOR;
            append(detail, "emulator");
        }
        if (isRooted()) {
            flags |= FLAG_ROOTED;
            append(detail, "rooted");
        }
        if (context != null) {
            if (isEnabled(context, Settings.Global.DEVELOPMENT_SETTINGS_ENABLED)) {
                flags |= FLAG_DEVELOPER_OPTIONS;
                append(detail, "developer_options");
            }
            if (isEnabled(context, Settings.Global.ADB_ENABLED)) {
                flags |= FLAG_USB_DEBUGGING;
                append(detail, "usb_debugging");
            }
            String app = findVirtualLocationApp(context);
            if (app != null) {
                flags |= FLAG_VIRTUAL_LOCATION_APP;
                append(detail, "virtual_location_app:" + app);
            }
            if (isMockSettingEnabled(context)) {
                flags |= FLAG_MOCK_LOCATION;
                append(detail, "allow_mock_location");
            }
        }
        return new Report(flags, detail.length() == 0 ? "ok" : detail.toString());
    }

    @SuppressWarnings("deprecation")
    private static boolean isMockLocation(Location location) {
        if (location == null) {
            return false;
        }
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            return location.isMock();
        }
        return location.isFromMockProvider();
    }

    private static boolean isMockSettingEnabled(Context context) {
        try {
            return Settings.Secure.getInt(context.getContentResolver(),
                    Settings.Secure.ALLOW_MOCK_LOCATION, 0) != 0;
        } catch (Throwable ignored) {
            return false;
        }
    }

    private static boolean isEnabled(Context context, String key) {
        try {
            return Settings.Global.getInt(context.getContentResolver(), key, 0) != 0;
        } catch (Throwable ignored) {
            return false;
        }
    }

    private static boolean isEmulator() {
        String fingerprint = Build.FINGERPRINT == null ? "" : Build.FINGERPRINT.toLowerCase();
        String model = Build.MODEL == null ? "" : Build.MODEL.toLowerCase();
        String hardware = Build.HARDWARE == null ? "" : Build.HARDWARE.toLowerCase();
        String product = Build.PRODUCT == null ? "" : Build.PRODUCT.toLowerCase();
        return fingerprint.startsWith("generic")
                || fingerprint.contains("emulator")
                || model.contains("emulator")
                || model.contains("android sdk built for")
                || hardware.contains("goldfish")
                || hardware.contains("ranchu")
                || product.contains("sdk")
                || product.contains("emulator")
                || product.contains("vbox86p");
    }

    private static boolean isRooted() {
        String tags = Build.TAGS == null ? "" : Build.TAGS;
        if (tags.contains("test-keys")) {
            return true;
        }
        for (String path : ROOT_PATHS) {
            try {
                if (new File(path).exists()) {
                    return true;
                }
            } catch (Throwable ignored) {
                // ignore inaccessible paths
            }
        }
        return false;
    }

    private static String findVirtualLocationApp(Context context) {
        for (String pkg : VIRTUAL_LOCATION_PACKAGES) {
            try {
                PackageInfo info = context.getPackageManager().getPackageInfo(pkg, 0);
                if (info != null) {
                    return pkg;
                }
            } catch (Throwable ignored) {
                // not installed / not visible
            }
        }
        return null;
    }

    private static void append(StringBuilder builder, String token) {
        if (builder.length() > 0) {
            builder.append(',');
        }
        builder.append(token);
    }
}
