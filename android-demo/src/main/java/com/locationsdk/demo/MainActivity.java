package com.locationsdk.demo;

import android.Manifest;
import android.app.Activity;
import android.content.pm.PackageManager;
import android.graphics.Typeface;
import android.location.Location;
import android.location.LocationListener;
import android.location.LocationManager;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.text.InputType;
import android.view.View;
import android.view.WindowInsets;
import android.widget.Button;
import android.widget.CheckBox;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import android.widget.Toast;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Date;
import java.util.List;
import java.util.Locale;

/**
 * Minimal attendance check-in demo: acquires a real Android location, calls the
 * shared C++ LocationSDK AttendanceService through JNI, and appends a plain-text
 * record (time, user id, geographic address) to app-private storage.
 */
public class MainActivity extends Activity {
    private static final int REQUEST_LOCATION = 1001;
    private static final long LOCATION_TIMEOUT_MS = 20000L;

    private LocationManager locationManager;
    private final Handler handler = new Handler(Looper.getMainLooper());
    private LocationListener activeListener;
    private boolean locating;
    private Location lastLocation;

    private EditText officeLatField;
    private EditText officeLonField;
    private EditText radiusField;
    private EditText officeNameField;
    private EditText userIdField;
    private CheckBox useCurrentAsOffice;
    private TextView statusView;
    private File attendanceFile;

    private final Runnable timeoutRunnable = new Runnable() {
        @Override
        public void run() {
            if (!locating) {
                return;
            }
            locating = false;
            stopLocationUpdates();
            Location fallback = bestLastKnownLocation();
            if (fallback != null) {
                handleLocation(fallback, "定位超时，使用系统最近一次定位");
            } else {
                setStatus("定位超时：请确认系统定位已开启，并到开阔处重试。");
            }
        }
    };

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        locationManager = (LocationManager) getSystemService(LOCATION_SERVICE);
        attendanceFile = new File(getFilesDir(), "attendance.log");
        buildUi();
        setStatus("填写办公地点与半径 x 米、用户编号，点击“定位并打卡”。\n"
                + "首次使用需授予定位权限；打卡记录以纯文本追加到应用私有文件 attendance.log。");
    }

    @Override
    protected void onDestroy() {
        locating = false;
        stopLocationUpdates();
        handler.removeCallbacksAndMessages(null);
        super.onDestroy();
    }

    private void buildUi() {
        final ScrollView scroll = new ScrollView(this);
        scroll.setFillViewport(true);
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.KITKAT_WATCH) {
            scroll.setFitsSystemWindows(true);
            scroll.setOnApplyWindowInsetsListener(new View.OnApplyWindowInsetsListener() {
                @Override
                public WindowInsets onApplyWindowInsets(View v, WindowInsets insets) {
                    v.setPadding(0, insets.getSystemWindowInsetTop(), 0,
                            insets.getSystemWindowInsetBottom());
                    return insets;
                }
            });
        }

        LinearLayout root = new LinearLayout(this);
        root.setOrientation(LinearLayout.VERTICAL);
        int pad = (int) (16 * getResources().getDisplayMetrics().density);
        root.setPadding(pad, pad, pad, pad);
        scroll.addView(root);

        TextView intro = new TextView(this);
        intro.setText("LocationSDK 考勤打卡测试\n办公地点 x 米范围内打卡成功，记录纯文本：时间、用户编号、定位地理地址");
        intro.setPadding(0, 0, 0, pad / 2);
        root.addView(intro);

        officeLatField = addField(root, "办公地点纬度（WGS-84）", "31.8206", true);
        officeLonField = addField(root, "办公地点经度（WGS-84）", "117.2272", true);
        radiusField = addField(root, "打卡范围 x（米）", "50", true);
        officeNameField = addField(root, "办公地点名称（可选）", "Hefei HQ", false);
        userIdField = addField(root, "用户编号", "U1001", false);

        useCurrentAsOffice = new CheckBox(this);
        useCurrentAsOffice.setText("以本次定位作为办公地点（方便测试范围内成功）");
        root.addView(useCurrentAsOffice);

        Button punchButton = new Button(this);
        punchButton.setText("定位并打卡");
        punchButton.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                startLocateAndPunch();
            }
        });
        root.addView(punchButton);

        Button fillOfficeButton = new Button(this);
        fillOfficeButton.setText("把上次定位填入办公地点");
        fillOfficeButton.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                fillOfficeFromLastLocation();
            }
        });
        root.addView(fillOfficeButton);

        TextView logTitle = new TextView(this);
        logTitle.setText("打卡结果与纯文本记录");
        logTitle.setPadding(0, pad / 2, 0, pad / 4);
        root.addView(logTitle);

        statusView = new TextView(this);
        statusView.setTextIsSelectable(true);
        statusView.setTypeface(Typeface.MONOSPACE);
        statusView.setTextSize(12);
        statusView.setPadding(pad / 2, pad / 2, pad / 2, pad / 2);
        root.addView(statusView, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));

        setContentView(scroll);
    }

    private EditText addField(LinearLayout parent, String label, String defaultValue, boolean numeric) {
        TextView labelView = new TextView(this);
        labelView.setText(label);
        parent.addView(labelView);
        EditText field = new EditText(this);
        field.setText(defaultValue);
        field.setSingleLine(true);
        if (numeric) {
            field.setInputType(InputType.TYPE_CLASS_NUMBER
                    | InputType.TYPE_NUMBER_FLAG_DECIMAL
                    | InputType.TYPE_NUMBER_FLAG_SIGNED);
        }
        parent.addView(field, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));
        return field;
    }

    private boolean hasLocationPermission() {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.M) {
            return true;
        }
        return checkSelfPermission(Manifest.permission.ACCESS_FINE_LOCATION)
                == PackageManager.PERMISSION_GRANTED
                || checkSelfPermission(Manifest.permission.ACCESS_COARSE_LOCATION)
                == PackageManager.PERMISSION_GRANTED;
    }

    private void startLocateAndPunch() {
        if (!hasLocationPermission()) {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.M) {
                requestPermissions(new String[]{
                        Manifest.permission.ACCESS_FINE_LOCATION,
                        Manifest.permission.ACCESS_COARSE_LOCATION
                }, REQUEST_LOCATION);
            }
            return;
        }
        if (!validateInputs()) {
            return;
        }
        locateAndPunch();
    }

    private boolean validateInputs() {
        if (userIdField.getText().toString().trim().isEmpty()) {
            setStatus("请输入用户编号。");
            return false;
        }
        Double radius = parseDouble(radiusField);
        if (radius == null || radius <= 0.0) {
            setStatus("打卡范围 x（米）必须为正数。");
            return false;
        }
        if (!useCurrentAsOffice.isChecked()) {
            Double lat = parseDouble(officeLatField);
            Double lon = parseDouble(officeLonField);
            if (lat == null || lon == null || lat < -90.0 || lat > 90.0 || lon < -180.0 || lon > 180.0) {
                setStatus("办公地点经纬度不合法。");
                return false;
            }
        }
        return true;
    }

    private static Double parseDouble(EditText field) {
        try {
            double value = Double.parseDouble(field.getText().toString().trim());
            if (Double.isNaN(value) || Double.isInfinite(value)) {
                return null;
            }
            return value;
        } catch (NumberFormatException e) {
            return null;
        }
    }

    private void locateAndPunch() {
        if (locationManager == null) {
            setStatus("系统定位服务不可用。");
            return;
        }
        List<String> providers = new ArrayList<>();
        try {
            if (locationManager.isProviderEnabled(LocationManager.GPS_PROVIDER)) {
                providers.add(LocationManager.GPS_PROVIDER);
            }
            if (locationManager.isProviderEnabled(LocationManager.NETWORK_PROVIDER)) {
                providers.add(LocationManager.NETWORK_PROVIDER);
            }
        } catch (RuntimeException e) {
            setStatus("检查定位服务失败：" + e);
            return;
        }
        if (providers.isEmpty()) {
            setStatus("系统定位服务未开启：请打开 GPS/网络定位后重试。");
            return;
        }

        locating = true;
        setStatus("正在获取系统定位（最多等待 " + (LOCATION_TIMEOUT_MS / 1000) + " 秒）...");
        stopLocationUpdates();
        activeListener = new LocationListener() {
            @Override
            public void onLocationChanged(Location location) {
                if (!locating) {
                    return;
                }
                locating = false;
                stopLocationUpdates();
                handleLocation(location, "系统实时定位");
            }

            @Override
            public void onStatusChanged(String provider, int status, Bundle extras) {}

            @Override
            public void onProviderEnabled(String provider) {}

            @Override
            public void onProviderDisabled(String provider) {}
        };

        try {
            for (String provider : providers) {
                locationManager.requestLocationUpdates(provider, 0L, 0f, activeListener,
                        Looper.getMainLooper());
            }
        } catch (SecurityException e) {
            locating = false;
            stopLocationUpdates();
            setStatus("缺少定位权限：" + e.getMessage());
            return;
        } catch (RuntimeException e) {
            locating = false;
            stopLocationUpdates();
            setStatus("请求定位失败：" + e);
            return;
        }
        handler.postDelayed(timeoutRunnable, LOCATION_TIMEOUT_MS);
    }

    private void stopLocationUpdates() {
        handler.removeCallbacks(timeoutRunnable);
        if (locationManager != null && activeListener != null) {
            try {
                locationManager.removeUpdates(activeListener);
            } catch (SecurityException ignored) {
            } catch (RuntimeException ignored) {
            }
        }
        activeListener = null;
    }

    private Location bestLastKnownLocation() {
        if (locationManager == null) {
            return null;
        }
        Location best = null;
        String[] names = new String[]{LocationManager.GPS_PROVIDER, LocationManager.NETWORK_PROVIDER};
        for (String name : names) {
            try {
                Location candidate = locationManager.getLastKnownLocation(name);
                if (candidate == null) {
                    continue;
                }
                if (best == null || candidate.getTime() > best.getTime()) {
                    best = candidate;
                }
            } catch (SecurityException ignored) {
            } catch (RuntimeException ignored) {
            }
        }
        return best;
    }

    private void fillOfficeFromLastLocation() {
        if (lastLocation == null) {
            setStatus("还没有定位结果：请先点击“定位并打卡”获取一次定位。");
            return;
        }
        officeLatField.setText(String.format(Locale.US, "%.6f", lastLocation.getLatitude()));
        officeLonField.setText(String.format(Locale.US, "%.6f", lastLocation.getLongitude()));
        useCurrentAsOffice.setChecked(false);
        setStatus("已把上次定位坐标填入办公地点，可再次点击“定位并打卡”验证范围内成功。");
    }

    private void handleLocation(Location location, String sourceLabel) {
        lastLocation = location;
        Double radius = parseDouble(radiusField);
        String userId = userIdField.getText().toString().trim();
        if (radius == null || radius <= 0.0 || userId.isEmpty()) {
            setStatus("输入不合法，无法打卡。");
            return;
        }

        double officeLat;
        double officeLon;
        double officeAlt;
        if (useCurrentAsOffice.isChecked()) {
            officeLat = location.getLatitude();
            officeLon = location.getLongitude();
            officeAlt = location.hasAltitude() ? location.getAltitude() : 0.0;
            officeLatField.setText(String.format(Locale.US, "%.6f", officeLat));
            officeLonField.setText(String.format(Locale.US, "%.6f", officeLon));
        } else {
            Double lat = parseDouble(officeLatField);
            Double lon = parseDouble(officeLonField);
            if (lat == null || lon == null) {
                setStatus("办公地点经纬度不合法。");
                return;
            }
            officeLat = lat;
            officeLon = lon;
            officeAlt = 0.0;
        }

        double accuracy = location.hasAccuracy() ? (double) location.getAccuracy() : 50.0;
        long timeMs = location.getTime() > 0L ? location.getTime() : System.currentTimeMillis();
        double timestampS = timeMs / 1000.0;
        String timestampText = new SimpleDateFormat("yyyy-MM-dd'T'HH:mm:ssXXX", Locale.US)
                .format(new Date(timeMs));
        String provider = location.getProvider() == null ? "unknown" : location.getProvider();
        int source = 0;
        if (LocationManager.GPS_PROVIDER.equals(provider)) {
            source = 1;
        } else if (LocationManager.NETWORK_PROVIDER.equals(provider)) {
            source = 2;
        }
        double altitude = location.hasAltitude() ? location.getAltitude() : 0.0;
        String officeName = officeNameField.getText().toString().trim();

        String record;
        try {
            record = AttendanceNative.nativeCheckIn(
                    officeLat, officeLon, officeAlt, radius, officeName, userId,
                    location.getLatitude(), location.getLongitude(), altitude,
                    timestampS, timestampText, accuracy, source, 1.0);
        } catch (Throwable t) {
            setStatus("调用定位 SDK 失败：" + t);
            return;
        }
        if (record == null) {
            setStatus("调用定位 SDK 未返回结果。");
            return;
        }

        String appendError = appendRecord(record);
        boolean success = record.contains("\tresult=SUCCESS\t");
        Toast.makeText(this, success ? "打卡成功" : "打卡未成功", Toast.LENGTH_SHORT).show();

        StringBuilder out = new StringBuilder();
        out.append("定位方式: ").append(sourceLabel).append(" (").append(provider).append(")\n");
        out.append(String.format(Locale.US, "当前坐标: %.6f, %.6f，精度 %.2f m\n",
                location.getLatitude(), location.getLongitude(), accuracy));
        out.append(String.format(Locale.US, "办公地点: %.6f, %.6f，范围 x=%.2f m\n",
                officeLat, officeLon, radius));
        out.append("打卡结果: ").append(success ? "打卡成功" : "未成功").append("\n");
        out.append("记录行: ").append(record).append("\n");

        if (appendError != null) {
            out.append("写入日志失败: ").append(appendError).append("\n");
        } else {
            out.append("纯文本记录文件: ").append(attendanceFile.getAbsolutePath()).append("\n");
            out.append("---- attendance.log ----\n").append(readLog());
        }
        setStatus(out.toString());
    }

    private String appendRecord(String record) {
        FileOutputStream stream = null;
        try {
            stream = new FileOutputStream(attendanceFile, true);
            stream.write(record.getBytes(StandardCharsets.UTF_8));
            stream.write('\n');
            stream.flush();
            return null;
        } catch (IOException e) {
            return e.toString();
        } finally {
            if (stream != null) {
                try {
                    stream.close();
                } catch (IOException ignored) {
                }
            }
        }
    }

    private String readLog() {
        if (!attendanceFile.exists()) {
            return "(暂无记录)\n";
        }
        FileInputStream input = null;
        try {
            input = new FileInputStream(attendanceFile);
            ByteArrayOutputStream buffer = new ByteArrayOutputStream();
            byte[] chunk = new byte[4096];
            int read;
            while ((read = input.read(chunk)) != -1) {
                buffer.write(chunk, 0, read);
            }
            return new String(buffer.toByteArray(), StandardCharsets.UTF_8);
        } catch (IOException e) {
            return "(读取记录失败: " + e + ")\n";
        } finally {
            if (input != null) {
                try {
                    input.close();
                } catch (IOException ignored) {
                }
            }
        }
    }

    private void setStatus(String text) {
        if (statusView != null) {
            statusView.setText(text);
        }
    }

    @Override
    public void onRequestPermissionsResult(int requestCode, String[] permissions, int[] grantResults) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults);
        if (requestCode != REQUEST_LOCATION) {
            return;
        }
        if (hasLocationPermission()) {
            startLocateAndPunch();
        } else {
            setStatus("未授予定位权限：请在系统设置中允许本应用使用位置信息后重试。");
        }
    }
}