package com.locationsdk.demo;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.RectF;
import android.graphics.Typeface;
import android.view.MotionEvent;
import android.view.View;

/**
 * Large circular attendance punch button inspired by DingTalk/Feishu/WeCom:
 * white clock disc inside a translucent ring, with a rotating locating arc.
 */
public class PunchButtonView extends View {
    public enum State { IDLE, LOCATING, SUCCESS, FAILED }

    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final RectF arcRect = new RectF();
    private State state = State.IDLE;
    private String timeText = "09:41";
    private String hintText = "点击打卡";
    private float phase;
    private boolean animating;

    private final Runnable animator = new Runnable() {
        @Override
        public void run() {
            if (!animating) {
                return;
            }
            phase = (phase + 5f) % 360f;
            invalidate();
            postDelayed(this, 16L);
        }
    };

    public PunchButtonView(Context context) {
        super(context);
        setClickable(true);
        setFocusable(true);
        setContentDescription("打卡按钮");
    }

    public void setTimeText(String text) {
        if (text == null) {
            return;
        }
        if (!text.equals(timeText)) {
            timeText = text;
            invalidate();
        }
    }

    public void setState(State newState, String hint) {
        state = newState;
        hintText = hint == null ? "" : hint;
        boolean shouldAnimate = newState == State.LOCATING;
        if (shouldAnimate && !animating) {
            animating = true;
            removeCallbacks(animator);
            post(animator);
        } else if (!shouldAnimate) {
            animating = false;
            removeCallbacks(animator);
        }
        setContentDescription("打卡按钮，" + timeText + "，" + hintText);
        invalidate();
    }

    public State getState() {
        return state;
    }

    @Override
    protected void onDetachedFromWindow() {
        animating = false;
        removeCallbacks(animator);
        super.onDetachedFromWindow();
    }

    @Override
    protected void onDraw(Canvas canvas) {
        super.onDraw(canvas);
        final float width = getWidth();
        final float height = getHeight();
        if (width <= 0f || height <= 0f) {
            return;
        }
        final float cx = width / 2f;
        final float cy = height / 2f;
        final float size = Math.min(width, height);
        final float outerRadius = size * 0.47f;

        // Soft shadow and translucent outer halo.
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(0x143366CC);
        canvas.drawCircle(cx, cy + UiKit.dp(getContext(), 6), size * 0.43f, paint);
        paint.setColor(0x1A2E7BFF);
        canvas.drawCircle(cx, cy + UiKit.dp(getContext(), 2), size * 0.44f, paint);
        paint.setColor(0x22FFFFFF);
        canvas.drawCircle(cx, cy, outerRadius, paint);

        // Translucent ring.
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeCap(Paint.Cap.ROUND);
        paint.setStrokeWidth(UiKit.dp(getContext(), 4));
        paint.setColor(0x66FFFFFF);
        canvas.drawCircle(cx, cy, outerRadius - UiKit.dp(getContext(), 2), paint);

        if (state == State.LOCATING) {
            paint.setColor(0xFFFFFFFF);
            paint.setStrokeWidth(UiKit.dp(getContext(), 4));
            final float arcRadius = outerRadius - UiKit.dp(getContext(), 2);
            arcRect.set(cx - arcRadius, cy - arcRadius, cx + arcRadius, cy + arcRadius);
            canvas.drawArc(arcRect, phase, 74f, false, paint);
        }

        // White clock disc.
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(Color.WHITE);
        final float discRadius = size * 0.385f;
        canvas.drawCircle(cx, cy, discRadius, paint);

        if (state == State.SUCCESS) {
            paint.setStyle(Paint.Style.STROKE);
            paint.setStrokeWidth(UiKit.dp(getContext(), 3));
            paint.setColor(0x5500B42A);
            canvas.drawCircle(cx, cy, discRadius - UiKit.dp(getContext(), 4), paint);
        } else if (state == State.FAILED) {
            paint.setStyle(Paint.Style.STROKE);
            paint.setStrokeWidth(UiKit.dp(getContext(), 3));
            paint.setColor(0x44F53F3F);
            canvas.drawCircle(cx, cy, discRadius - UiKit.dp(getContext(), 4), paint);
        }

        // Clock time.
        paint.setStyle(Paint.Style.FILL);
        paint.setTextAlign(Paint.Align.CENTER);
        paint.setTypeface(Typeface.create("sans-serif-medium", Typeface.NORMAL));
        paint.setTextSize(UiKit.spx(getContext(), 31));
        if (state == State.SUCCESS) {
            paint.setColor(UiKit.COLOR_SUCCESS);
        } else if (state == State.FAILED) {
            paint.setColor(UiKit.COLOR_DANGER);
        } else {
            paint.setColor(UiKit.COLOR_PRIMARY);
        }
        Paint.FontMetrics timeMetrics = paint.getFontMetrics();
        final float timeCenterY = cy - UiKit.dp(getContext(), 5);
        canvas.drawText(timeText, cx,
                timeCenterY - (timeMetrics.ascent + timeMetrics.descent) / 2f, paint);

        // Hint text.
        paint.setTypeface(Typeface.create("sans-serif", Typeface.NORMAL));
        paint.setTextSize(UiKit.spx(getContext(), 12));
        if (state == State.SUCCESS) {
            paint.setColor(UiKit.COLOR_SUCCESS);
        } else if (state == State.FAILED) {
            paint.setColor(UiKit.COLOR_DANGER);
        } else if (state == State.LOCATING) {
            paint.setColor(UiKit.COLOR_PRIMARY);
        } else {
            paint.setColor(UiKit.COLOR_TEXT_SECONDARY);
        }
        Paint.FontMetrics hintMetrics = paint.getFontMetrics();
        final float hintCenterY = cy + UiKit.dp(getContext(), 26);
        canvas.drawText(hintText, cx,
                hintCenterY - (hintMetrics.ascent + hintMetrics.descent) / 2f, paint);
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        if (!isEnabled()) {
            return false;
        }
        final int action = event.getActionMasked();
        if (action == MotionEvent.ACTION_DOWN) {
            setPressed(true);
            animate().scaleX(0.95f).scaleY(0.95f).setDuration(80L).start();
            return true;
        }
        if (action == MotionEvent.ACTION_UP) {
            setPressed(false);
            animate().scaleX(1f).scaleY(1f).setDuration(100L).start();
            performClick();
            return true;
        }
        if (action == MotionEvent.ACTION_CANCEL) {
            setPressed(false);
            animate().scaleX(1f).scaleY(1f).setDuration(100L).start();
            return true;
        }
        return super.onTouchEvent(event);
    }

    @Override
    public boolean performClick() {
        super.performClick();
        return true;
    }
}