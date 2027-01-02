package com.locationsdk.demo;

import android.Manifest;
import android.app.Activity;
import android.content.Context;
import android.content.pm.PackageManager;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Typeface;
import android.location.Location;
import android.location.LocationListener;
import android.location.LocationManager;
import android.net.ConnectivityManager;
import android.net.Network;
import android.net.NetworkCapabilities;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.text.InputType;
import android.text.TextUtils;
import android.view.Gravity;
import android.view.View;
import android.view.WindowInsets;
import android.view.inputmethod.InputMethodManager;
import android.widget.CheckBox;
import android.widget.EditText;
import android.widget.FrameLayout;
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
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;

/**
 * Attendance demo UI inspired by DingTalk / Feishu / WeCom attendance pages:
 * blue gradient header with a large clock punch button, geofence map card,
 * distance meter, record cards and a collapsible settings panel.
 */
public class MainActivity extends Activity {
    private static final int REQUEST_LOCATION = 1001;
    private static final long LOCATION_TIMEOUT_MS = 20000L;
    private static final long ADDRESS_TIMEOUT_MS = 4000L;
    private static final int MAX_VISIBLE_RECORDS = 5;

    private LocationManager locationManager;
    private final Handler handler = new Handler(Looper.getMainLooper());
    private LocationListener activeListener;
    private boolean locating;
    private int punchSequence;
    private Location lastLocation;
    private String lastAddressText;
    private boolean lastAddressResolved;

    private FrameLayout rootView;
    private View statusBarScrim;
    private ScrollView scrollView;
    private LinearLayout headerView;
    private TextView headerSubtitle;
    private TextView settingsToggle;
    private PunchButtonView punchButton;
    private TextView punchStatusPill;

    private TextView officeNameLabel;
    private TextView officeAddressLabel;
    private TextView officeStatusBadge;
    private TextView mapRadiusChip;
    private TextView mapDistanceChip;
    private MiniMapView miniMap;
    private TextView distanceValue;
    private TextView distanceBadge;
    private DistanceBarView distanceBar;
    private TextView currentAddressView;
    private TextView fillOfficeButton;

    private LinearLayout recordsContainer;
    private TextView recordCountLabel;
    private TextView rawLogView;

    private LinearLayout settingsSection;
    private EditText officeNameField;
    private EditText officeLatField;
    private EditText officeLonField;
    private EditText radiusField;
    private EditText userIdField;
    private CheckBox useCurrentAsOffice;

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
                handleLocation(fallback, "系统最近定位（超时回退）");
            } else {
                punchButton.setState(PunchButtonView.State.IDLE, "点击重试");
                setPill("定位超时，请检查定位服务后重试");
                toast("定位超时，请开启系统定位并到开阔处重试");
            }
        }
    };

    private final Runnable clockRunnable = new Runnable() {
        @Override
        public void run() {
            updateClock();
            handler.postDelayed(this, 1000L);
        }
    };

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        configureWindow();
        locationManager = (LocationManager) getSystemService(LOCATION_SERVICE);
        attendanceFile = new File(getFilesDir(), "attendance.log");
        buildUi();
        updateClock();
        updateHeaderInfo();
        updateOfficeCard();
        refreshRecords();
        punchButton.setState(PunchButtonView.State.IDLE, "点击打卡");
        setPill("点击按钮开始定位打卡");
    }

    @Override
    protected void onResume() {
        super.onResume();
        handler.removeCallbacks(clockRunnable);
        updateClock();
        handler.post(clockRunnable);
    }

    @Override
    protected void onPause() {
        handler.removeCallbacks(clockRunnable);
        super.onPause();
    }

    @Override
    protected void onDestroy() {
        locating = false;
        ++punchSequence;
        stopLocationUpdates();
        handler.removeCallbacksAndMessages(null);
        super.onDestroy();
    }

    private void configureWindow() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.LOLLIPOP) {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.M) {
                getWindow().setStatusBarColor(Color.TRANSPARENT);
                getWindow().getDecorView().setSystemUiVisibility(
                        View.SYSTEM_UI_FLAG_LAYOUT_STABLE | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN);
            } else {
                getWindow().setStatusBarColor(0xFF0E6BFF);
            }
            getWindow().setNavigationBarColor(UiKit.COLOR_BG);
        }
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            int flags = View.SYSTEM_UI_FLAG_LAYOUT_STABLE | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                    | View.SYSTEM_UI_FLAG_LIGHT_NAVIGATION_BAR;
            getWindow().getDecorView().setSystemUiVisibility(flags);
        }
    }

    private int dp(float value) {
        return UiKit.dp(this, value);
    }

    private TextView makeText(String text, float sizeSp, int color, boolean medium) {
        TextView view = new TextView(this);
        view.setText(text);
        view.setTextSize(sizeSp);
        view.setTextColor(color);
        if (medium) {
            view.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        }
        view.setIncludeFontPadding(false);
        return view;
    }

    private TextView makePill(String text, float sizeSp, int textColor, int bgColor) {
        TextView view = makeText(text, sizeSp, textColor, true);
        view.setGravity(Gravity.CENTER);
        view.setPadding(dp(10), dp(4), dp(10), dp(4));
        view.setBackground(UiKit.rounded(this, bgColor, 12));
        return view;
    }

    private TextView makeButton(String text, int normalColor, int pressedColor, int textColor) {
        TextView button = makeText(text, 14, textColor, true);
        button.setGravity(Gravity.CENTER);
        button.setPadding(dp(14), dp(11), dp(14), dp(11));
        button.setBackground(UiKit.stateRounded(this, normalColor, pressedColor, 12));
        button.setClickable(true);
        button.setFocusable(true);
        return button;
    }

    private void buildUi() {
        rootView = new FrameLayout(this);
        rootView.setBackgroundColor(UiKit.COLOR_BG);

        scrollView = new ScrollView(this);
        scrollView.setBackgroundColor(UiKit.COLOR_BG);
        scrollView.setFillViewport(true);
        scrollView.setClipChildren(false);
        rootView.addView(scrollView, new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT));

        statusBarScrim = new View(this);
        statusBarScrim.setBackgroundColor(0xFF0B5FFF);
        statusBarScrim.setVisibility(View.GONE);
        rootView.addView(statusBarScrim, new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT, 0, Gravity.TOP));

        LinearLayout page = new LinearLayout(this);
        page.setOrientation(LinearLayout.VERTICAL);
        page.setClipChildren(false);
        page.setClipToPadding(false);
        scrollView.addView(page);

        // ---------------------------------------------------------------
        // Blue gradient header + big punch button
        // ---------------------------------------------------------------
        headerView = new LinearLayout(this);
        headerView.setOrientation(LinearLayout.VERTICAL);
        headerView.setBackground(UiKit.gradient(this, 0xFF0B5FFF, 0xFF5AB6FF, 0f));
        headerView.setPadding(dp(20), dp(12), dp(20), dp(56));

        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.M) {
            rootView.setOnApplyWindowInsetsListener(new View.OnApplyWindowInsetsListener() {
                @Override
                public WindowInsets onApplyWindowInsets(View v, WindowInsets insets) {
                    int top = insets.getSystemWindowInsetTop();
                    int bottom = insets.getSystemWindowInsetBottom();
                    headerView.setPadding(dp(20), dp(12) + top, dp(20), dp(56));
                    scrollView.setPadding(0, 0, 0, bottom);
                    FrameLayout.LayoutParams scrimLp =
                            (FrameLayout.LayoutParams) statusBarScrim.getLayoutParams();
                    if (top > 0) {
                        scrimLp.height = top;
                        statusBarScrim.setLayoutParams(scrimLp);
                        statusBarScrim.setVisibility(View.VISIBLE);
                    } else {
                        statusBarScrim.setVisibility(View.GONE);
                    }
                    return insets;
                }
            });
        }

        LinearLayout topRow = new LinearLayout(this);
        topRow.setOrientation(LinearLayout.HORIZONTAL);
        topRow.setGravity(Gravity.CENTER_VERTICAL);

        TextView title = makeText("考勤打卡", 22, UiKit.COLOR_WHITE, true);
        topRow.addView(title, new LinearLayout.LayoutParams(0,
                LinearLayout.LayoutParams.WRAP_CONTENT, 1f));

        settingsToggle = makeText("设置", 13, UiKit.COLOR_WHITE, true);
        settingsToggle.setGravity(Gravity.CENTER);
        settingsToggle.setPadding(dp(14), dp(7), dp(14), dp(7));
        settingsToggle.setBackground(UiKit.stateRounded(this, 0x33FFFFFF, 0x55FFFFFF, 16));
        settingsToggle.setClickable(true);
        settingsToggle.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                toggleSettings();
            }
        });
        topRow.addView(settingsToggle);
        headerView.addView(topRow);

        headerSubtitle = makeText("", 12, 0xD9FFFFFF, false);
        headerSubtitle.setPadding(0, dp(4), 0, 0);
        headerView.addView(headerSubtitle);

        punchButton = new PunchButtonView(this);
        LinearLayout.LayoutParams punchLp = new LinearLayout.LayoutParams(dp(212), dp(212));
        punchLp.gravity = Gravity.CENTER_HORIZONTAL;
        punchLp.topMargin = dp(8);
        punchButton.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                startPunch();
            }
        });
        headerView.addView(punchButton, punchLp);

        punchStatusPill = makeText("点击按钮开始定位打卡", 12, UiKit.COLOR_WHITE, true);
        punchStatusPill.setGravity(Gravity.CENTER);
        punchStatusPill.setPadding(dp(14), dp(7), dp(14), dp(7));
        punchStatusPill.setBackground(UiKit.rounded(this, 0x2EFFFFFF, 15));
        LinearLayout.LayoutParams pillLp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.WRAP_CONTENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        pillLp.gravity = Gravity.CENTER_HORIZONTAL;
        pillLp.topMargin = dp(2);
        headerView.addView(punchStatusPill, pillLp);

        page.addView(headerView, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));

        // ---------------------------------------------------------------
        // White content sheet overlapping the header
        // ---------------------------------------------------------------
        LinearLayout sheet = new LinearLayout(this);
        sheet.setOrientation(LinearLayout.VERTICAL);
        sheet.setBackground(UiKit.roundedCorners(this, UiKit.COLOR_WHITE, 26, 26, 0, 0));
        sheet.setPadding(dp(20), dp(20), dp(20), dp(28));
        LinearLayout.LayoutParams sheetLp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        sheetLp.topMargin = -dp(28);
        page.addView(sheet, sheetLp);

        // Office card
        LinearLayout officeCard = new LinearLayout(this);
        officeCard.setOrientation(LinearLayout.VERTICAL);
        officeCard.setBackground(UiKit.rounded(this, UiKit.COLOR_CARD, 18));
        officeCard.setPadding(dp(16), dp(16), dp(16), dp(14));
        UiKit.elevation(officeCard, this, 1.5f);
        sheet.addView(officeCard, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));

        LinearLayout officeTopRow = new LinearLayout(this);
        officeTopRow.setOrientation(LinearLayout.HORIZONTAL);
        officeTopRow.setGravity(Gravity.CENTER_VERTICAL);
        TextView officeCaption = makeText("办公地点", 12, UiKit.COLOR_TEXT_SECONDARY, false);
        officeTopRow.addView(officeCaption, new LinearLayout.LayoutParams(0,
                LinearLayout.LayoutParams.WRAP_CONTENT, 1f));
        officeStatusBadge = makePill("待定位", 11, UiKit.COLOR_PRIMARY, 0xFFE8F3FF);
        officeTopRow.addView(officeStatusBadge);
        officeCard.addView(officeTopRow);

        officeNameLabel = makeText("未命名办公地点", 18, UiKit.COLOR_TEXT, true);
        officeNameLabel.setPadding(0, dp(4), 0, 0);
        officeCard.addView(officeNameLabel);

        officeAddressLabel = makeText("31.820600, 117.227200", 12,
                UiKit.COLOR_TEXT_SECONDARY, false);
        officeAddressLabel.setPadding(0, dp(3), 0, 0);
        officeCard.addView(officeAddressLabel);

        // Map illustration
        FrameLayout mapFrame = new FrameLayout(this);
        mapFrame.setBackground(UiKit.rounded(this, 0xFFEDF4FF, 14));
        UiKit.clipRound(mapFrame);
        LinearLayout.LayoutParams mapLp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, dp(150));
        mapLp.topMargin = dp(12);
        officeCard.addView(mapFrame, mapLp);

        miniMap = new MiniMapView(this);
        mapFrame.addView(miniMap, new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT));

        TextView mapCaption = makeText("定位示意", 10, UiKit.COLOR_TEXT_SECONDARY, true);
        mapCaption.setPadding(dp(8), dp(4), dp(8), dp(4));
        mapCaption.setBackground(UiKit.rounded(this, 0xE6FFFFFF, 10));
        FrameLayout.LayoutParams mapCaptionLp = new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.WRAP_CONTENT, FrameLayout.LayoutParams.WRAP_CONTENT,
                Gravity.TOP | Gravity.START);
        mapCaptionLp.setMargins(dp(10), dp(10), 0, 0);
        mapFrame.addView(mapCaption, mapCaptionLp);

        mapRadiusChip = makeText("范围 50m", 10, UiKit.COLOR_TEXT, true);
        mapRadiusChip.setPadding(dp(8), dp(4), dp(8), dp(4));
        mapRadiusChip.setBackground(UiKit.rounded(this, 0xE6FFFFFF, 10));
        FrameLayout.LayoutParams radiusChipLp = new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.WRAP_CONTENT, FrameLayout.LayoutParams.WRAP_CONTENT,
                Gravity.TOP | Gravity.END);
        radiusChipLp.setMargins(0, dp(10), dp(10), 0);
        mapFrame.addView(mapRadiusChip, radiusChipLp);

        mapDistanceChip = makeText("距办公点 --", 10, UiKit.COLOR_TEXT_SECONDARY, true);
        mapDistanceChip.setPadding(dp(8), dp(4), dp(8), dp(4));
        mapDistanceChip.setBackground(UiKit.rounded(this, 0xE6FFFFFF, 10));
        FrameLayout.LayoutParams distanceChipLp = new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.WRAP_CONTENT, FrameLayout.LayoutParams.WRAP_CONTENT,
                Gravity.BOTTOM | Gravity.END);
        distanceChipLp.setMargins(0, 0, dp(10), dp(10));
        mapFrame.addView(mapDistanceChip, distanceChipLp);

        // Distance summary + meter
        LinearLayout distanceRow = new LinearLayout(this);
        distanceRow.setOrientation(LinearLayout.HORIZONTAL);
        distanceRow.setGravity(Gravity.CENTER_VERTICAL);
        LinearLayout.LayoutParams distanceRowLp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        distanceRowLp.topMargin = dp(12);
        officeCard.addView(distanceRow, distanceRowLp);

        LinearLayout distanceLeft = new LinearLayout(this);
        distanceLeft.setOrientation(LinearLayout.VERTICAL);
        TextView distanceTitle = makeText("当前距办公点", 11, UiKit.COLOR_TEXT_SECONDARY, false);
        distanceLeft.addView(distanceTitle);
        distanceValue = makeText("-- m", 22, UiKit.COLOR_TEXT, true);
        distanceValue.setPadding(0, dp(2), 0, 0);
        distanceLeft.addView(distanceValue);
        distanceRow.addView(distanceLeft, new LinearLayout.LayoutParams(0,
                LinearLayout.LayoutParams.WRAP_CONTENT, 1f));

        distanceBadge = makePill("等待定位", 12, UiKit.COLOR_TEXT_SECONDARY, 0xFFEEF0F4);
        distanceRow.addView(distanceBadge);

        distanceBar = new DistanceBarView(this);
        LinearLayout.LayoutParams barLp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, dp(8));
        barLp.topMargin = dp(8);
        officeCard.addView(distanceBar, barLp);

        currentAddressView = makeText("定位地址：等待定位", 11,
                UiKit.COLOR_TEXT_SECONDARY, false);
        currentAddressView.setPadding(0, dp(7), 0, 0);
        currentAddressView.setMaxLines(2);
        currentAddressView.setEllipsize(TextUtils.TruncateAt.END);
        officeCard.addView(currentAddressView);

        LinearLayout officeActionRow = new LinearLayout(this);
        officeActionRow.setOrientation(LinearLayout.HORIZONTAL);
        officeActionRow.setGravity(Gravity.CENTER_VERTICAL);
        LinearLayout.LayoutParams actionRowLp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        actionRowLp.topMargin = dp(8);
        officeCard.addView(officeActionRow, actionRowLp);

        fillOfficeButton = makeText("将上次定位设为办公地点", 12, UiKit.COLOR_PRIMARY, true);
        fillOfficeButton.setPadding(dp(2), dp(6), dp(2), dp(6));
        fillOfficeButton.setClickable(true);
        fillOfficeButton.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                fillOfficeFromLastLocation();
            }
        });
        officeActionRow.addView(fillOfficeButton, new LinearLayout.LayoutParams(0,
                LinearLayout.LayoutParams.WRAP_CONTENT, 1f));

        TextView editRangeLink = makeText("修改范围 x", 12, UiKit.COLOR_PRIMARY, true);
        editRangeLink.setPadding(dp(2), dp(6), dp(2), dp(6));
        editRangeLink.setClickable(true);
        editRangeLink.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                openSettings();
            }
        });
        officeActionRow.addView(editRangeLink);

        // Records section
        LinearLayout recordsHeader = new LinearLayout(this);
        recordsHeader.setOrientation(LinearLayout.HORIZONTAL);
        recordsHeader.setGravity(Gravity.CENTER_VERTICAL);
        LinearLayout.LayoutParams recordsHeaderLp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        recordsHeaderLp.topMargin = dp(20);
        sheet.addView(recordsHeader, recordsHeaderLp);

        TextView recordsTitle = makeText("打卡记录", 16, UiKit.COLOR_TEXT, true);
        recordsHeader.addView(recordsTitle, new LinearLayout.LayoutParams(0,
                LinearLayout.LayoutParams.WRAP_CONTENT, 1f));
        recordCountLabel = makeText("0 条", 12, UiKit.COLOR_TEXT_SECONDARY, false);
        recordsHeader.addView(recordCountLabel);

        recordsContainer = new LinearLayout(this);
        recordsContainer.setOrientation(LinearLayout.VERTICAL);
        sheet.addView(recordsContainer, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));

        TextView rawTitle = makeText("纯文本记录 · attendance.log", 12,
                UiKit.COLOR_TEXT_SECONDARY, true);
        rawTitle.setPadding(0, dp(14), 0, dp(6));
        sheet.addView(rawTitle);

        rawLogView = makeText("(暂无记录)", 10, UiKit.COLOR_TEXT_SECONDARY, false);
        rawLogView.setTypeface(Typeface.MONOSPACE);
        rawLogView.setTextIsSelectable(true);
        rawLogView.setLineSpacing(dp(2), 1f);
        rawLogView.setPadding(dp(12), dp(10), dp(12), dp(10));
        rawLogView.setBackground(UiKit.rounded(this, UiKit.COLOR_CARD, 12));
        sheet.addView(rawLogView, new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT));

        // Collapsible settings section
        settingsSection = new LinearLayout(this);
        settingsSection.setOrientation(LinearLayout.VERTICAL);
        settingsSection.setBackground(UiKit.rounded(this, UiKit.COLOR_CARD, 16));
        settingsSection.setPadding(dp(16), dp(14), dp(16), dp(14));
        settingsSection.setVisibility(View.GONE);
        LinearLayout.LayoutParams settingsLp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        settingsLp.topMargin = dp(16);
        sheet.addView(settingsSection, settingsLp);

        LinearLayout settingsHeader = new LinearLayout(this);
        settingsHeader.setOrientation(LinearLayout.HORIZONTAL);
        settingsHeader.setGravity(Gravity.CENTER_VERTICAL);
        TextView settingsTitle = makeText("考勤设置", 15, UiKit.COLOR_TEXT, true);
        settingsHeader.addView(settingsTitle, new LinearLayout.LayoutParams(0,
                LinearLayout.LayoutParams.WRAP_CONTENT, 1f));
        TextView collapseLink = makeText("收起", 12, UiKit.COLOR_PRIMARY, true);
        collapseLink.setPadding(dp(6), dp(4), dp(2), dp(4));
        collapseLink.setClickable(true);
        collapseLink.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                closeSettings();
            }
        });
        settingsHeader.addView(collapseLink);
        settingsSection.addView(settingsHeader);

        TextView settingsDesc = makeText(
                "办公地点 x 米范围内打卡成功；半径 x 为配置项，修改后点击保存生效。",
                11, UiKit.COLOR_TEXT_SECONDARY, false);
        settingsDesc.setPadding(0, dp(4), 0, dp(8));
        settingsSection.addView(settingsDesc);

        officeNameField = addSettingRow(settingsSection, "办公名称", "Hefei HQ", false);
        officeLatField = addSettingRow(settingsSection, "办公纬度", "31.8206", true);
        officeLonField = addSettingRow(settingsSection, "办公经度", "117.2272", true);
        radiusField = addSettingRow(settingsSection, "范围 x(米)", "50", true);
        userIdField = addSettingRow(settingsSection, "用户编号", "U1001", false);

        useCurrentAsOffice = new CheckBox(this);
        useCurrentAsOffice.setText("以本次定位作为办公地点（测试范围内成功）");
        useCurrentAsOffice.setTextSize(12);
        useCurrentAsOffice.setTextColor(UiKit.COLOR_TEXT);
        useCurrentAsOffice.setPadding(0, dp(4), 0, dp(4));
        settingsSection.addView(useCurrentAsOffice);

        TextView saveButton = makeButton("保存设置", UiKit.COLOR_PRIMARY,
                UiKit.COLOR_PRIMARY_DARK, UiKit.COLOR_WHITE);
        saveButton.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View v) {
                saveSettings();
            }
        });
        LinearLayout.LayoutParams saveLp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, dp(46));
        saveLp.topMargin = dp(10);
        settingsSection.addView(saveButton, saveLp);

        TextView footer = makeText("LocationSDK · 考勤打卡 · 纯文本记录 attendance.log",
                10, UiKit.COLOR_TEXT_TERTIARY, false);
        footer.setGravity(Gravity.CENTER);
        footer.setPadding(0, dp(18), 0, 0);
        sheet.addView(footer);

        setContentView(rootView);
    }

    private EditText addSettingRow(LinearLayout parent, String label, String value, boolean numeric) {
        LinearLayout row = new LinearLayout(this);
        row.setOrientation(LinearLayout.HORIZONTAL);
        row.setGravity(Gravity.CENTER_VERTICAL);
        LinearLayout.LayoutParams rowLp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        rowLp.topMargin = dp(8);

        TextView labelView = makeText(label, 13, UiKit.COLOR_TEXT_SECONDARY, false);
        row.addView(labelView, new LinearLayout.LayoutParams(dp(84),
                LinearLayout.LayoutParams.WRAP_CONTENT));

        EditText field = new EditText(this);
        field.setText(value);
        field.setSingleLine(true);
        field.setTextSize(14);
        field.setTextColor(UiKit.COLOR_TEXT);
        field.setPadding(dp(10), 0, dp(10), 0);
        field.setBackground(UiKit.roundedStroke(this, UiKit.COLOR_WHITE,
                UiKit.COLOR_DIVIDER, 10, 1));
        if (numeric) {
            field.setInputType(InputType.TYPE_CLASS_NUMBER
                    | InputType.TYPE_NUMBER_FLAG_DECIMAL
                    | InputType.TYPE_NUMBER_FLAG_SIGNED);
        }
        row.addView(field, new LinearLayout.LayoutParams(0, dp(42), 1f));
        parent.addView(row, rowLp);
        return field;
    }

    private void updateClock() {
        if (punchButton != null) {
            punchButton.setTimeText(new SimpleDateFormat("HH:mm", Locale.getDefault())
                    .format(new Date()));
        }
    }

    private void updateHeaderInfo() {
        if (headerSubtitle == null) {
            return;
        }
        String userId = userIdField == null ? "U1001" : userIdField.getText().toString().trim();
        if (userId.isEmpty()) {
            userId = "未设置用户";
        }
        String officeName = officeNameField == null
                ? "未命名办公地点" : officeNameField.getText().toString().trim();
        if (officeName.isEmpty()) {
            officeName = "未命名办公地点";
        }
        String dateText = new SimpleDateFormat("M月d日 EEEE", Locale.CHINA)
                .format(new Date());
        headerSubtitle.setText(dateText + "  ·  " + userId + "  ·  " + officeName);
    }

    private void setPill(String text) {
        if (punchStatusPill != null) {
            punchStatusPill.setText(text);
        }
    }

    private void styleBadge(TextView view, String text, int textColor, int bgColor) {
        view.setText(text);
        view.setTextColor(textColor);
        view.setBackground(UiKit.rounded(this, bgColor, 12));
    }

    private void updateOfficeCard() {
        if (officeNameLabel == null) {
            return;
        }
        String name = officeNameField.getText().toString().trim();
        if (name.isEmpty()) {
            name = "未命名办公地点";
        }
        Double latObj = parseDouble(officeLatField);
        Double lonObj = parseDouble(officeLonField);
        Double radiusObj = parseDouble(radiusField);
        officeNameLabel.setText(name);
        if (currentAddressView != null) {
            if (lastLocation == null) {
                currentAddressView.setText("定位地址：等待定位");
            } else if (lastAddressText == null) {
                currentAddressView.setText("定位地址：正在解析地址…");
            } else if (lastAddressResolved) {
                currentAddressView.setText("定位地址：" + lastAddressText);
            } else {
                currentAddressView.setText("定位地址：暂未解析到街道地址（坐标 " + lastAddressText + "）");
            }
        }

        if (latObj == null || lonObj == null || radiusObj == null || radiusObj <= 0.0) {
            officeAddressLabel.setText("请检查办公地点与范围设置");
            mapRadiusChip.setText("范围 --");
            distanceValue.setText("-- m");
            distanceBar.clear();
            styleBadge(distanceBadge, "待设置", UiKit.COLOR_TEXT_SECONDARY, 0xFFEEF0F4);
            styleBadge(officeStatusBadge, "待设置", UiKit.COLOR_TEXT_SECONDARY, 0xFFEEF0F4);
            mapDistanceChip.setText("距办公点 --");
            mapDistanceChip.setTextColor(UiKit.COLOR_TEXT_SECONDARY);
            fillOfficeButton.setAlpha(lastLocation == null ? 0.4f : 1f);
            return;
        }

        final double officeLat = latObj;
        final double officeLon = lonObj;
        final double radius = radiusObj;
        officeAddressLabel.setText(String.format(Locale.US, "%.6f, %.6f", officeLat, officeLon));
        mapRadiusChip.setText("范围 " + formatMeters(radius));
        fillOfficeButton.setAlpha(lastLocation == null ? 0.4f : 1f);

        if (lastLocation == null) {
            miniMap.setData(officeLat, officeLon, radius, false, 0.0, 0.0);
            distanceValue.setText("-- m");
            distanceBar.clear();
            styleBadge(distanceBadge, "等待定位", UiKit.COLOR_TEXT_SECONDARY, 0xFFEEF0F4);
            styleBadge(officeStatusBadge, "待定位", UiKit.COLOR_PRIMARY, 0xFFE8F3FF);
            mapDistanceChip.setText("距办公点 --");
            mapDistanceChip.setTextColor(UiKit.COLOR_TEXT_SECONDARY);
            return;
        }

        final double userLat = lastLocation.getLatitude();
        final double userLon = lastLocation.getLongitude();
        final double distance = haversineMeters(officeLat, officeLon, userLat, userLon);
        final boolean inside = distance <= radius;
        miniMap.setData(officeLat, officeLon, radius, true, userLat, userLon);
        distanceValue.setText(formatMeters(distance));
        distanceValue.setTextColor(inside ? UiKit.COLOR_SUCCESS : UiKit.COLOR_WARNING);
        distanceBar.setState(distance, radius);
        if (inside) {
            styleBadge(distanceBadge, "可打卡", UiKit.COLOR_SUCCESS, 0xFFE8FFEA);
            styleBadge(officeStatusBadge, "范围内", UiKit.COLOR_SUCCESS, 0xFFE8FFEA);
            mapDistanceChip.setText(formatMeters(distance) + " · 范围内");
            mapDistanceChip.setTextColor(UiKit.COLOR_SUCCESS);
        } else {
            styleBadge(distanceBadge, "超出范围", UiKit.COLOR_WARNING, 0xFFFFF3E8);
            styleBadge(officeStatusBadge, "范围外", UiKit.COLOR_WARNING, 0xFFFFF3E8);
            mapDistanceChip.setText(formatMeters(distance) + " · 范围外");
            mapDistanceChip.setTextColor(UiKit.COLOR_WARNING);
        }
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

    private void startPunch() {
        if (locating) {
            return;
        }
        if (!validateInputs()) {
            openSettings();
            return;
        }
        if (!hasLocationPermission()) {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.M) {
                requestPermissions(new String[]{
                        Manifest.permission.ACCESS_FINE_LOCATION,
                        Manifest.permission.ACCESS_COARSE_LOCATION
                }, REQUEST_LOCATION);
            }
            return;
        }
        locateAndPunch();
    }

    private boolean validateInputs() {
        if (userIdField.getText().toString().trim().isEmpty()) {
            toast("请输入用户编号");
            return false;
        }
        Double radius = parseDouble(radiusField);
        if (radius == null || radius <= 0.0) {
            toast("打卡范围 x（米）必须为正数");
            return false;
        }
        Double lat = parseDouble(officeLatField);
        Double lon = parseDouble(officeLonField);
        if (lat == null || lon == null || lat < -90.0 || lat > 90.0
                || lon < -180.0 || lon > 180.0) {
            toast("办公地点经纬度不合法");
            return false;
        }
        return true;
    }

    private static Double parseDouble(EditText field) {
        if (field == null) {
            return null;
        }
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
            punchButton.setState(PunchButtonView.State.FAILED, "定位不可用");
            setPill("系统定位服务不可用");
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
            setPill("检查定位服务失败");
            toast("检查定位服务失败：" + e);
            return;
        }
        if (providers.isEmpty()) {
            punchButton.setState(PunchButtonView.State.FAILED, "未开启定位");
            setPill("请打开系统 GPS/网络定位后重试");
            toast("系统定位服务未开启");
            return;
        }

        locating = true;
        punchButton.setState(PunchButtonView.State.LOCATING, "定位中…");
        setPill("正在获取系统定位…");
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
            punchButton.setState(PunchButtonView.State.FAILED, "缺少权限");
            setPill("缺少定位权限，请授权后重试");
            return;
        } catch (RuntimeException e) {
            locating = false;
            stopLocationUpdates();
            punchButton.setState(PunchButtonView.State.FAILED, "定位失败");
            setPill("请求定位失败，请重试");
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

    /**
     * Maps the Android provider to the SDK PositionSource enum:
     * 1=GNSS, 2=Wi-Fi, 3=Cell, 6=Fused, 0=Unknown. The network provider does
     * not expose a public Wi-Fi/cell breakdown, so prefer OEM extras when
     * present and otherwise use the active network transport as a heuristic;
     * fall back to Fused instead of claiming Wi-Fi.
     */
    private int resolvePositionSource(Location location, String provider) {
        if (LocationManager.GPS_PROVIDER.equals(provider)) {
            return 1;
        }
        if (LocationManager.NETWORK_PROVIDER.equals(provider)) {
            Bundle extras = location.getExtras();
            if (extras != null) {
                String networkType = extras.getString("networkLocationType");
                if (networkType != null) {
                    String lower = networkType.toLowerCase(Locale.US);
                    if (lower.contains("wifi") || lower.contains("wlan")) {
                        return 2;
                    }
                    if (lower.contains("cell") || lower.contains("gsm") || lower.contains("cdma")
                            || lower.contains("lte") || lower.contains("nr")
                            || lower.contains("mobile")) {
                        return 3;
                    }
                }
            }
            int transportSource = activeNetworkSource();
            return transportSource != 0 ? transportSource : 6;
        }
        if ("fused".equals(provider)) {
            return 6;
        }
        return 0;
    }

    /** Returns 2 for Wi-Fi, 3 for cellular (4G/5G), or 0 when unknown. */
    private int activeNetworkSource() {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.M) {
            return 0;
        }
        try {
            ConnectivityManager manager =
                    (ConnectivityManager) getSystemService(Context.CONNECTIVITY_SERVICE);
            if (manager == null) {
                return 0;
            }
            Network network = manager.getActiveNetwork();
            if (network == null) {
                return 0;
            }
            NetworkCapabilities capabilities = manager.getNetworkCapabilities(network);
            if (capabilities == null) {
                return 0;
            }
            if (capabilities.hasTransport(NetworkCapabilities.TRANSPORT_WIFI)) {
                return 2;
            }
            if (capabilities.hasTransport(NetworkCapabilities.TRANSPORT_CELLULAR)) {
                return 3;
            }
        } catch (RuntimeException ignored) {
            // Missing permission or a vendor ConnectivityManager quirk: use Fused fallback.
        }
        return 0;
    }

    private void fillOfficeFromLastLocation() {
        if (lastLocation == null) {
            toast("请先点击打卡按钮获取一次定位");
            return;
        }
        officeLatField.setText(String.format(Locale.US, "%.6f", lastLocation.getLatitude()));
        officeLonField.setText(String.format(Locale.US, "%.6f", lastLocation.getLongitude()));
        if (useCurrentAsOffice != null) {
            useCurrentAsOffice.setChecked(false);
        }
        updateHeaderInfo();
        updateOfficeCard();
        punchButton.setState(PunchButtonView.State.IDLE, "点击打卡");
        setPill("已更新办公地点，点击按钮打卡");
        toast("已把上次定位设为办公地点");
    }

    private void handleLocation(final Location location, String sourceLabel) {
        lastLocation = location;
        lastAddressText = null;
        lastAddressResolved = false;
        Double radiusObj = parseDouble(radiusField);
        if (radiusObj == null || radiusObj <= 0.0) {
            punchButton.setState(PunchButtonView.State.FAILED, "设置错误");
            setPill("考勤设置不合法");
            return;
        }
        final double radius = radiusObj;
        final String userId = userIdField.getText().toString().trim();
        if (userId.isEmpty()) {
            punchButton.setState(PunchButtonView.State.FAILED, "缺少用户");
            setPill("请输入用户编号");
            return;
        }

        double officeLat;
        double officeLon;
        double officeAlt;
        if (useCurrentAsOffice != null && useCurrentAsOffice.isChecked()) {
            officeLat = location.getLatitude();
            officeLon = location.getLongitude();
            officeAlt = location.hasAltitude() ? location.getAltitude() : 0.0;
            officeLatField.setText(String.format(Locale.US, "%.6f", officeLat));
            officeLonField.setText(String.format(Locale.US, "%.6f", officeLon));
        } else {
            Double latObj = parseDouble(officeLatField);
            Double lonObj = parseDouble(officeLonField);
            if (latObj == null || lonObj == null) {
                punchButton.setState(PunchButtonView.State.FAILED, "设置错误");
                setPill("办公地点经纬度不合法");
                return;
            }
            officeLat = latObj;
            officeLon = lonObj;
            officeAlt = 0.0;
        }

        double altitude = location.hasAltitude() ? location.getAltitude() : 0.0;
        String officeName = officeNameField.getText().toString().trim();

        final int seq = ++punchSequence;
        final double finalOfficeLat = officeLat;
        final double finalOfficeLon = officeLon;
        final double finalOfficeAlt = officeAlt;
        final double finalRadius = radius;
        final String finalUserId = userId;
        final String finalOfficeName = officeName;

        locating = true;
        punchButton.setState(PunchButtonView.State.LOCATING, "解析地址…");
        setPill("已获取定位，正在解析位置地址…");
        updateHeaderInfo();
        updateOfficeCard();

        AddressResolver.resolve(getApplicationContext(), location.getLatitude(),
                location.getLongitude(), new AddressResolver.Callback() {
                    @Override
                    public void onResult(String address, boolean resolved) {
                        executePunch(seq, location, address, resolved, finalOfficeLat,
                                finalOfficeLon, finalOfficeAlt, finalRadius, finalUserId,
                                finalOfficeName);
                    }
                });
        handler.postDelayed(new Runnable() {
            @Override
            public void run() {
                executePunch(seq, location, null, false, finalOfficeLat, finalOfficeLon,
                        finalOfficeAlt, finalRadius, finalUserId, finalOfficeName);
            }
        }, ADDRESS_TIMEOUT_MS);
    }

    private void executePunch(int seq, Location location, String address, boolean resolved,
            double officeLat, double officeLon, double officeAlt, double radius, String userId,
            String officeName) {
        if (seq != punchSequence) {
            return;
        }
        ++punchSequence;
        locating = false;
        lastAddressResolved = resolved && !TextUtils.isEmpty(address);
        lastAddressText = lastAddressResolved ? address
                : String.format(Locale.US, "%.6f,%.6f",
                        location.getLatitude(), location.getLongitude());

        double accuracy = location.hasAccuracy() ? (double) location.getAccuracy() : 50.0;
        long timeMs = location.getTime() > 0L ? location.getTime() : System.currentTimeMillis();
        double timestampS = timeMs / 1000.0;
        String timestampText = new SimpleDateFormat("yyyy-MM-dd'T'HH:mm:ssXXX", Locale.US)
                .format(new Date(timeMs));
        String provider = location.getProvider() == null ? "unknown" : location.getProvider();
        int source = resolvePositionSource(location, provider);
        double altitude = location.hasAltitude() ? location.getAltitude() : 0.0;
        int integrityFlags = IntegrityChecker.inspect(this, location).flags;

        String record;
        try {
            record = AttendanceNative.nativeCheckIn(
                    officeLat, officeLon, officeAlt, radius, officeName, userId,
                    location.getLatitude(), location.getLongitude(), altitude,
                    timestampS, timestampText, accuracy, source, 1.0, integrityFlags,
                    lastAddressResolved ? lastAddressText : "");
        } catch (Throwable t) {
            punchButton.setState(PunchButtonView.State.FAILED, "调用失败");
            setPill("调用定位 SDK 失败");
            toast("调用定位 SDK 失败：" + t);
            return;
        }
        if (record == null) {
            punchButton.setState(PunchButtonView.State.FAILED, "无结果");
            setPill("定位 SDK 未返回结果");
            return;
        }

        String appendError = appendRecord(record);
        Map<String, String> fields = parseRecord(record);
        String status = valueOrDefault(fields.get("result"), "UNKNOWN");
        String shortTime = extractShortTime(record, timestampText);
        boolean success = "SUCCESS".equals(status);

        updateHeaderInfo();
        updateOfficeCard();
        refreshRecords();

        if (appendError != null) {
            toast("记录写入失败：" + appendError);
        }
        if (success) {
            punchButton.setState(PunchButtonView.State.SUCCESS, "打卡成功");
            setPill("✓ 打卡成功 · " + shortTime);
            toast("打卡成功");
        } else if ("OUTSIDE".equals(status)) {
            punchButton.setState(PunchButtonView.State.FAILED, "不在范围");
            setPill("不在办公地点范围内 · " + shortTime);
            toast("不在办公地点范围内");
        } else if ("INVALID_MEASUREMENT".equals(status)) {
            punchButton.setState(PunchButtonView.State.FAILED, "定位无效");
            setPill("定位质量不足，未打卡成功");
            toast("定位精度不足，未打卡成功");
        } else if ("REJECTED_INTEGRITY".equals(status)) {
            String reason = valueOrDefault(fields.get("integrity"), "untrusted_environment");
            punchButton.setState(PunchButtonView.State.FAILED, "环境风险");
            setPill("检测到风险环境（" + reason + "），已拒绝打卡");
            toast("设备环境异常，已拒绝打卡：" + reason);
        } else {
            punchButton.setState(PunchButtonView.State.FAILED, "未打卡");
            setPill("打卡结果：" + status);
        }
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

    private String readLogContent() {
        if (attendanceFile == null || !attendanceFile.exists()) {
            return "";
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
            return "";
        } finally {
            if (input != null) {
                try {
                    input.close();
                } catch (IOException ignored) {
                }
            }
        }
    }

    private void refreshRecords() {
        if (recordsContainer == null) {
            return;
        }
        String content = readLogContent();
        List<String> records = new ArrayList<>();
        String[] lines = content.split("\n");
        for (String line : lines) {
            if (line != null && !line.trim().isEmpty()) {
                records.add(line);
            }
        }
        recordCountLabel.setText(records.size() + " 条");
        recordsContainer.removeAllViews();

        if (records.isEmpty()) {
            TextView empty = makeText("暂无打卡记录\n点击上方时钟按钮开始第一次打卡",
                    12, UiKit.COLOR_TEXT_SECONDARY, false);
            empty.setGravity(Gravity.CENTER);
            empty.setPadding(dp(12), dp(18), dp(12), dp(18));
            empty.setBackground(UiKit.rounded(this, UiKit.COLOR_CARD, 14));
            LinearLayout.LayoutParams emptyLp = new LinearLayout.LayoutParams(
                    LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
            emptyLp.topMargin = dp(8);
            recordsContainer.addView(empty, emptyLp);
            rawLogView.setText("(暂无记录)");
            return;
        }

        int start = Math.max(0, records.size() - MAX_VISIBLE_RECORDS);
        for (int i = records.size() - 1; i >= start; --i) {
            addRecordCard(records.get(i));
        }

        StringBuilder raw = new StringBuilder();
        int rawStart = Math.max(0, records.size() - 4);
        for (int i = rawStart; i < records.size(); ++i) {
            if (raw.length() > 0) {
                raw.append('\n');
            }
            raw.append(records.get(i));
        }
        rawLogView.setText(raw.toString());
    }

    private void addRecordCard(String line) {
        Map<String, String> fields = parseRecord(line);
        String result = valueOrDefault(fields.get("result"), "UNKNOWN");
        String time = valueOrDefault(fields.get("time"), "unknown");
        String userId = valueOrDefault(fields.get("user_id"), "unknown");
        String address = valueOrDefault(fields.get("address"), "--");
        String office = valueOrDefault(fields.get("office"), "");
        String distance = valueOrDefault(fields.get("distance_m"), "--");
        String radius = valueOrDefault(fields.get("radius_m"), "--");

        int accentColor;
        String icon;
        String statusLabel;
        if ("SUCCESS".equals(result)) {
            accentColor = UiKit.COLOR_SUCCESS;
            icon = "✓";
            statusLabel = "打卡成功";
        } else if ("OUTSIDE".equals(result)) {
            accentColor = UiKit.COLOR_WARNING;
            icon = "!";
            statusLabel = "不在范围";
        } else if ("INVALID_MEASUREMENT".equals(result)) {
            accentColor = UiKit.COLOR_DANGER;
            icon = "!";
            statusLabel = "定位无效";
        } else if ("REJECTED_INTEGRITY".equals(result)) {
            accentColor = UiKit.COLOR_DANGER;
            icon = "!";
            statusLabel = "环境风险";
        } else {
            accentColor = UiKit.COLOR_TEXT_SECONDARY;
            icon = "i";
            statusLabel = result;
        }

        LinearLayout card = new LinearLayout(this);
        card.setOrientation(LinearLayout.HORIZONTAL);
        card.setGravity(Gravity.CENTER_VERTICAL);
        card.setBackground(UiKit.rounded(this, UiKit.COLOR_CARD, 14));
        card.setPadding(dp(12), dp(12), dp(12), dp(12));
        LinearLayout.LayoutParams cardLp = new LinearLayout.LayoutParams(
                LinearLayout.LayoutParams.MATCH_PARENT, LinearLayout.LayoutParams.WRAP_CONTENT);
        cardLp.topMargin = dp(8);

        TextView iconView = makeText(icon, 14, UiKit.COLOR_WHITE, true);
        iconView.setGravity(Gravity.CENTER);
        iconView.setBackground(UiKit.rounded(this, accentColor, 15));
        card.addView(iconView, new LinearLayout.LayoutParams(dp(30), dp(30)));

        LinearLayout middle = new LinearLayout(this);
        middle.setOrientation(LinearLayout.VERTICAL);
        LinearLayout.LayoutParams middleLp = new LinearLayout.LayoutParams(0,
                LinearLayout.LayoutParams.WRAP_CONTENT, 1f);
        middleLp.leftMargin = dp(10);
        middleLp.rightMargin = dp(8);
        card.addView(middle, middleLp);

        TextView timeView = makeText(time.replace('T', ' '), 13, UiKit.COLOR_TEXT, true);
        timeView.setSingleLine(true);
        timeView.setEllipsize(TextUtils.TruncateAt.END);
        middle.addView(timeView);

        TextView userView = makeText("用户 " + userId + " · "
                + (office.isEmpty() ? "办公地点" : office), 11,
                UiKit.COLOR_TEXT_SECONDARY, false);
        userView.setSingleLine(true);
        userView.setEllipsize(TextUtils.TruncateAt.END);
        userView.setPadding(0, dp(3), 0, 0);
        middle.addView(userView);

        TextView addressView = makeText(
                (AddressResolver.looksLikeCoordinates(address) ? "坐标 " : "地址 ") + address,
                10, UiKit.COLOR_TEXT_SECONDARY, false);
        addressView.setSingleLine(true);
        addressView.setEllipsize(TextUtils.TruncateAt.END);
        addressView.setPadding(0, dp(2), 0, 0);
        middle.addView(addressView);

        LinearLayout right = new LinearLayout(this);
        right.setOrientation(LinearLayout.VERTICAL);
        right.setGravity(Gravity.END);
        TextView statusView = makeText(statusLabel, 12, accentColor, true);
        statusView.setGravity(Gravity.END);
        right.addView(statusView);
        TextView distanceView = makeText("距办公点 " + distance + "m", 10,
                UiKit.COLOR_TEXT_SECONDARY, false);
        distanceView.setGravity(Gravity.END);
        distanceView.setPadding(0, dp(3), 0, 0);
        right.addView(distanceView);
        TextView radiusView = makeText("范围 " + radius + "m", 10,
                UiKit.COLOR_TEXT_SECONDARY, false);
        radiusView.setGravity(Gravity.END);
        radiusView.setPadding(0, dp(1), 0, 0);
        right.addView(radiusView);
        card.addView(right);

        recordsContainer.addView(card, cardLp);
    }

    private static Map<String, String> parseRecord(String line) {
        Map<String, String> fields = new LinkedHashMap<>();
        if (line == null) {
            return fields;
        }
        String[] parts = line.split("\t");
        for (String part : parts) {
            int index = part.indexOf('=');
            if (index > 0) {
                fields.put(part.substring(0, index), part.substring(index + 1));
            }
        }
        return fields;
    }

    private static String valueOrDefault(String value, String fallback) {
        return value == null ? fallback : value;
    }

    private static String extractShortTime(String record, String fallbackTimestamp) {
        Map<String, String> fields = parseRecord(record);
        String time = fields.get("time");
        if (time == null || time.isEmpty()) {
            time = fallbackTimestamp;
        }
        if (time != null) {
            int tIndex = time.indexOf('T');
            if (tIndex >= 0 && time.length() >= tIndex + 6) {
                return time.substring(tIndex + 1, tIndex + 6);
            }
        }
        return new SimpleDateFormat("HH:mm", Locale.getDefault()).format(new Date());
    }

    private static double haversineMeters(double lat1, double lon1, double lat2, double lon2) {
        final double earthRadius = 6371000.0;
        double dLat = Math.toRadians(lat2 - lat1);
        double dLon = Math.toRadians(lon2 - lon1);
        double a = Math.sin(dLat / 2.0) * Math.sin(dLat / 2.0)
                + Math.cos(Math.toRadians(lat1)) * Math.cos(Math.toRadians(lat2))
                * Math.sin(dLon / 2.0) * Math.sin(dLon / 2.0);
        double c = 2.0 * Math.atan2(Math.sqrt(a), Math.sqrt(Math.max(0.0, 1.0 - a)));
        return earthRadius * c;
    }

    private static String formatMeters(double value) {
        if (Double.isNaN(value) || Double.isInfinite(value)) {
            return "--";
        }
        if (value < 100.0) {
            return String.format(Locale.US, "%.1f m", value);
        }
        return String.format(Locale.US, "%.0f m", value);
    }

    private void toggleSettings() {
        if (settingsSection.getVisibility() == View.VISIBLE) {
            closeSettings();
        } else {
            openSettings();
        }
    }

    private void openSettings() {
        settingsSection.setVisibility(View.VISIBLE);
        settingsToggle.setText("收起");
        hideKeyboard();
        scrollView.post(new Runnable() {
            @Override
            public void run() {
                scrollView.fullScroll(View.FOCUS_DOWN);
            }
        });
    }

    private void closeSettings() {
        if (settingsSection == null || settingsSection.getVisibility() != View.VISIBLE) {
            return;
        }
        hideKeyboard();
        settingsSection.setVisibility(View.GONE);
        settingsToggle.setText("设置");
        updateHeaderInfo();
        updateOfficeCard();
    }

    private void saveSettings() {
        if (!validateInputs()) {
            return;
        }
        hideKeyboard();
        settingsSection.setVisibility(View.GONE);
        settingsToggle.setText("设置");
        updateHeaderInfo();
        updateOfficeCard();
        toast("考勤设置已保存");
    }

    private void hideKeyboard() {
        InputMethodManager imm = (InputMethodManager) getSystemService(Context.INPUT_METHOD_SERVICE);
        if (imm != null && getCurrentFocus() != null) {
            imm.hideSoftInputFromWindow(getCurrentFocus().getWindowToken(), 0);
        }
    }

    private void toast(String message) {
        Toast.makeText(this, message, Toast.LENGTH_SHORT).show();
    }

    @Override
    public void onRequestPermissionsResult(int requestCode, String[] permissions, int[] grantResults) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults);
        if (requestCode != REQUEST_LOCATION) {
            return;
        }
        if (hasLocationPermission()) {
            if (validateInputs()) {
                locateAndPunch();
            }
        } else {
            punchButton.setState(PunchButtonView.State.IDLE, "点击打卡");
            setPill("未授予定位权限，请在系统设置中开启");
            toast("未授予定位权限，无法打卡");
        }
    }

    /** Slim rounded distance meter: fill proportion = distance / radius x. */
    private static class DistanceBarView extends View {
        private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
        private boolean active;
        private boolean over;
        private float fraction;

        DistanceBarView(Context context) {
            super(context);
        }

        void setState(double distance, double radius) {
            active = true;
            over = distance > radius;
            double ratio = radius > 0.0 ? distance / radius : 1.0;
            fraction = (float) Math.max(0.0, Math.min(1.0, ratio));
            if (fraction < 0.04f) {
                fraction = 0.04f;
            }
            invalidate();
        }

        void clear() {
            active = false;
            over = false;
            fraction = 0f;
            invalidate();
        }

        @Override
        protected void onDraw(Canvas canvas) {
            super.onDraw(canvas);
            final float w = getWidth();
            final float h = getHeight();
            if (w <= 0f || h <= 0f) {
                return;
            }
            final float r = h / 2f;
            paint.setStyle(Paint.Style.FILL);
            paint.setColor(0xFFE8EBF0);
            canvas.drawRoundRect(0f, 0f, w, h, r, r, paint);
            if (!active || fraction <= 0f) {
                return;
            }
            paint.setColor(over ? UiKit.COLOR_WARNING : UiKit.COLOR_PRIMARY);
            float fillWidth = Math.max(h, w * fraction);
            if (fillWidth > w) {
                fillWidth = w;
            }
            canvas.drawRoundRect(0f, 0f, fillWidth, h, r, r, paint);
        }
    }
}