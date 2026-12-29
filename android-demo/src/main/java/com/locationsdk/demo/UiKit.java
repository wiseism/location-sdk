package com.locationsdk.demo;

import android.content.Context;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.StateListDrawable;
import android.os.Build;
import android.util.TypedValue;
import android.view.View;

/** Small dependency-free styling helpers for the attendance demo UI. */
final class UiKit {
    static final int COLOR_PRIMARY = 0xFF1677FF;
    static final int COLOR_PRIMARY_DARK = 0xFF0958D9;
    static final int COLOR_BG = 0xFFF2F5F9;
    static final int COLOR_CARD = 0xFFF7F8FA;
    static final int COLOR_TEXT = 0xFF1D2129;
    static final int COLOR_TEXT_SECONDARY = 0xFF6B7785;
    static final int COLOR_TEXT_TERTIARY = 0xFFC9CDD4;
    static final int COLOR_DIVIDER = 0xFFE5E6EB;
    static final int COLOR_SUCCESS = 0xFF00B42A;
    static final int COLOR_WARNING = 0xFFFF7D00;
    static final int COLOR_DANGER = 0xFFF53F3F;
    static final int COLOR_WHITE = 0xFFFFFFFF;

    private UiKit() {}

    static int dp(Context context, float value) {
        return Math.round(TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_DIP, value,
                context.getResources().getDisplayMetrics()));
    }

    static float spx(Context context, float value) {
        return TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_SP, value,
                context.getResources().getDisplayMetrics());
    }

    static GradientDrawable rounded(Context context, int color, float radiusDp) {
        GradientDrawable drawable = new GradientDrawable();
        drawable.setColor(color);
        drawable.setCornerRadius(dp(context, radiusDp));
        return drawable;
    }

    static GradientDrawable roundedCorners(Context context, int color, float topLeftDp,
            float topRightDp, float bottomRightDp, float bottomLeftDp) {
        GradientDrawable drawable = new GradientDrawable();
        drawable.setColor(color);
        drawable.setCornerRadii(new float[]{
                dp(context, topLeftDp), dp(context, topLeftDp),
                dp(context, topRightDp), dp(context, topRightDp),
                dp(context, bottomRightDp), dp(context, bottomRightDp),
                dp(context, bottomLeftDp), dp(context, bottomLeftDp)
        });
        return drawable;
    }

    static GradientDrawable roundedStroke(Context context, int fillColor, int strokeColor,
            float radiusDp, float strokeDp) {
        GradientDrawable drawable = rounded(context, fillColor, radiusDp);
        drawable.setStroke(dp(context, strokeDp), strokeColor);
        return drawable;
    }

    static GradientDrawable gradient(Context context, int startColor, int endColor, float radiusDp) {
        GradientDrawable drawable = new GradientDrawable(
                GradientDrawable.Orientation.TL_BR, new int[]{startColor, endColor});
        if (radiusDp > 0f) {
            drawable.setCornerRadius(dp(context, radiusDp));
        }
        return drawable;
    }

    static StateListDrawable stateRounded(Context context, int normalColor, int pressedColor,
            float radiusDp) {
        StateListDrawable drawable = new StateListDrawable();
        drawable.addState(new int[]{android.R.attr.state_pressed},
                rounded(context, pressedColor, radiusDp));
        drawable.addState(new int[]{}, rounded(context, normalColor, radiusDp));
        return drawable;
    }

    static void elevation(View view, Context context, float dp) {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.LOLLIPOP) {
            view.setElevation(dp(context, dp));
        }
    }

    static void clipRound(View view) {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.LOLLIPOP) {
            view.setClipToOutline(true);
        }
    }
}