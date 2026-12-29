package com.locationsdk.demo;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.DashPathEffect;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;
import android.view.View;

/**
 * Lightweight vector "map" illustration for the attendance page: roads, blocks,
 * office circle of radius x meters, office marker and the current user dot.
 */
public class MiniMapView extends View {
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final RectF rect = new RectF();
    private final Path path = new Path();

    private double officeLat = 31.8206;
    private double officeLon = 117.2272;
    private double radiusM = 50.0;
    private boolean hasUser;
    private double userLat;
    private double userLon;

    public MiniMapView(Context context) {
        super(context);
    }

    public void setData(double officeLat, double officeLon, double radiusM,
            boolean hasUser, double userLat, double userLon) {
        this.officeLat = officeLat;
        this.officeLon = officeLon;
        this.radiusM = radiusM;
        this.hasUser = hasUser;
        this.userLat = userLat;
        this.userLon = userLon;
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
        final Context ctx = getContext();
        final float corner = UiKit.dp(ctx, 5);

        // Cartographic blocks.
        paint.setStyle(Paint.Style.FILL);
        paint.setPathEffect(null);
        paint.setColor(0xFFD9E7FF);
        drawBlock(canvas, w * 0.04f, h * 0.08f, w * 0.28f, h * 0.34f, corner, paint);
        drawBlock(canvas, w * 0.60f, h * 0.58f, w * 0.94f, h * 0.90f, corner, paint);
        drawBlock(canvas, w * 0.08f, h * 0.62f, w * 0.30f, h * 0.90f, corner, paint);
        paint.setColor(0xFFD6F1E0);
        drawBlock(canvas, w * 0.62f, h * 0.08f, w * 0.92f, h * 0.32f, corner, paint);
        paint.setColor(0xFFCDE5FF);
        drawBlock(canvas, w * 0.34f, h * 0.06f, w * 0.54f, h * 0.22f, corner, paint);

        // Main roads (white with soft casing) and a diagonal avenue.
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeCap(Paint.Cap.BUTT);
        paint.setColor(0xFFD5E2F4);
        paint.setStrokeWidth(UiKit.dp(ctx, 11));
        canvas.drawLine(0f, h * 0.46f, w, h * 0.46f, paint);
        canvas.drawLine(w * 0.44f, 0f, w * 0.44f, h, paint);
        path.reset();
        path.moveTo(0f, h * 0.92f);
        path.lineTo(w, h * 0.18f);
        canvas.drawPath(path, paint);
        paint.setColor(0xFFFFFFFF);
        paint.setStrokeWidth(UiKit.dp(ctx, 7));
        canvas.drawLine(0f, h * 0.46f, w, h * 0.46f, paint);
        canvas.drawLine(w * 0.44f, 0f, w * 0.44f, h, paint);
        canvas.drawPath(path, paint);

        // Secondary lanes.
        paint.setColor(0xFFF7FAFF);
        paint.setStrokeWidth(UiKit.dp(ctx, 3));
        canvas.drawLine(0f, h * 0.78f, w, h * 0.78f, paint);
        canvas.drawLine(w * 0.74f, 0f, w * 0.74f, h, paint);

        // Office geofence circle (radius x meters).
        final float cx = w * 0.42f;
        final float cy = h * 0.50f;
        final float circleRadius = Math.min(w, h) * 0.25f;
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(0x1A1677FF);
        canvas.drawCircle(cx, cy, circleRadius, paint);
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(UiKit.dp(ctx, 1.5f));
        paint.setColor(0x661677FF);
        canvas.drawCircle(cx, cy, circleRadius, paint);

        // Office marker.
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(0x22000000);
        canvas.drawCircle(cx, cy + UiKit.dp(ctx, 2), UiKit.dp(ctx, 11), paint);
        paint.setColor(0xFFFFFFFF);
        canvas.drawCircle(cx, cy, UiKit.dp(ctx, 11), paint);
        paint.setColor(UiKit.COLOR_PRIMARY);
        canvas.drawCircle(cx, cy, UiKit.dp(ctx, 7.5f), paint);
        paint.setColor(0xFFFFFFFF);
        canvas.drawCircle(cx, cy, UiKit.dp(ctx, 2.5f), paint);

        if (!hasUser) {
            return;
        }

        // Approximate local ENU offset for visualization only.
        final double dLat = userLat - officeLat;
        final double dLon = userLon - officeLon;
        final double northM = dLat * 111320.0;
        final double eastM = dLon * 111320.0 * Math.cos(Math.toRadians(officeLat));
        final double distance = Math.hypot(eastM, northM);
        final boolean inside = distance <= radiusM;
        final double safeRadius = radiusM > 0.0 ? radiusM : 50.0;

        float dxPx = (float) (eastM / safeRadius * circleRadius);
        float dyPx = (float) (-northM / safeRadius * circleRadius);
        final float maxPx = Math.min(w, h) * 0.38f;
        final float lengthPx = (float) Math.hypot(dxPx, dyPx);
        if (lengthPx > maxPx && lengthPx > 0f) {
            final float scale = maxPx / lengthPx;
            dxPx *= scale;
            dyPx *= scale;
        }
        final float userX = cx + dxPx;
        final float userY = cy + dyPx;

        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(UiKit.dp(ctx, 1.5f));
        paint.setColor(inside ? 0x881677FF : 0xAAFF7D00);
        paint.setPathEffect(new DashPathEffect(new float[]{
                UiKit.dp(ctx, 4), UiKit.dp(ctx, 4)}, 0f));
        canvas.drawLine(cx, cy, userX, userY, paint);
        paint.setPathEffect(null);

        final int dotColor = inside ? UiKit.COLOR_SUCCESS : UiKit.COLOR_WARNING;
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(inside ? 0x3300B42A : 0x33FF7D00);
        canvas.drawCircle(userX, userY, UiKit.dp(ctx, 15), paint);
        paint.setColor(0xFFFFFFFF);
        canvas.drawCircle(userX, userY, UiKit.dp(ctx, 10), paint);
        paint.setColor(dotColor);
        canvas.drawCircle(userX, userY, UiKit.dp(ctx, 7), paint);
    }

    private static void drawBlock(Canvas canvas, float left, float top, float right, float bottom,
            float radius, Paint paint) {
        rect.set(left, top, right, bottom);
        canvas.drawRoundRect(rect, radius, radius, paint);
    }
}