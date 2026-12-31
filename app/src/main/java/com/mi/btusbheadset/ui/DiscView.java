package com.mi.btusbheadset.ui;

import android.animation.ValueAnimator;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.RadialGradient;
import android.graphics.Shader;
import android.util.AttributeSet;
import android.view.View;
import android.view.animation.LinearInterpolator;

/**
 * 网易云音乐式的「唱片」视图：播放时顺时针慢速转动，停止时停在当前角度。
 */
public class DiscView extends View {

    private static final long ROTATION_PERIOD_MS = 12000L;

    private final Paint mPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint mGroovePaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private float mAngle;
    private ValueAnimator mAnimator;

    public DiscView(Context context) {
        this(context, null);
    }

    public DiscView(Context context, AttributeSet attrs) {
        super(context, attrs);
        mGroovePaint.setStyle(Paint.Style.STROKE);
        mGroovePaint.setStrokeWidth(dp(1f));
        mGroovePaint.setColor(0x1AFFFFFF);
    }

    /** 播放状态变化时调用。 */
    public void setPlaying(boolean playing) {
        if (playing == (mAnimator != null && mAnimator.isRunning())) {
            return;
        }
        if (playing) {
            start();
        } else {
            stop();
        }
    }

    private void start() {
        stop();
        mAnimator = ValueAnimator.ofFloat(mAngle, mAngle + 360f);
        mAnimator.setDuration(ROTATION_PERIOD_MS);
        mAnimator.setInterpolator(new LinearInterpolator());
        mAnimator.setRepeatCount(ValueAnimator.INFINITE);
        mAnimator.addUpdateListener(new ValueAnimator.AnimatorUpdateListener() {
            @Override
            public void onAnimationUpdate(ValueAnimator animation) {
                mAngle = (float) animation.getAnimatedValue();
                invalidate();
            }
        });
        mAnimator.start();
    }

    private void stop() {
        if (mAnimator != null) {
            mAnimator.cancel();
            mAnimator = null;
        }
    }

    @Override
    protected void onDetachedFromWindow() {
        stop();
        super.onDetachedFromWindow();
    }

    @Override
    protected void onDraw(Canvas canvas) {
        float w = getWidth();
        float h = getHeight();
        float cx = w / 2f;
        float cy = h / 2f;
        float radius = Math.min(w, h) / 2f - dp(2f);

        // 黑胶盘面
        mPaint.setShader(new RadialGradient(cx, cy, radius,
                new int[]{0xFF3A3A40, 0xFF1B1B1F, 0xFF0F0F12},
                new float[]{0f, 0.65f, 1f}, Shader.TileMode.CLAMP));
        canvas.drawCircle(cx, cy, radius, mPaint);
        mPaint.setShader(null);

        // 纹路
        for (int i = 1; i <= 5; i++) {
            canvas.drawCircle(cx, cy, radius * (0.42f + i * 0.1f), mGroovePaint);
        }

        // 旋转的高光刻痕，让转动可见
        canvas.save();
        canvas.rotate(mAngle, cx, cy);
        mPaint.setColor(0x33FFFFFF);
        mPaint.setStyle(Paint.Style.STROKE);
        mPaint.setStrokeWidth(dp(1.5f));
        canvas.drawArc(cx - radius * 0.75f, cy - radius * 0.75f, cx + radius * 0.75f,
                cy + radius * 0.75f, 0f, 44f, false, mPaint);
        mPaint.setStyle(Paint.Style.FILL);
        canvas.restore();

        // 中心红色标签
        mPaint.setColor(Color.parseColor("#FF2442"));
        canvas.drawCircle(cx, cy, radius * 0.34f, mPaint);
        mPaint.setColor(0x33000000);
        canvas.drawCircle(cx, cy, radius * 0.34f, mGroovePaint);
        mPaint.setColor(0xFFFFD5DC);
        canvas.drawCircle(cx, cy, radius * 0.07f, mPaint);
    }

    private float dp(float value) {
        return value * getResources().getDisplayMetrics().density;
    }
}
