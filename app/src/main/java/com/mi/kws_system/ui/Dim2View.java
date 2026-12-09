package com.mi.kws_system.ui;

import android.util.AttributeSet;
import android.util.Log;
import android.view.View;
import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;

public class Dim2View extends View {
    private float W, H;
    private boolean isDim2 = true;

    private static String TAG = "Dim2View";

    // 必须的构造函数 2: 在 XML 中声明时使用
    public Dim2View(Context context, AttributeSet attrs) {
        super(context, attrs);
    }
    public Dim2View(Context context) {
        super(context);
    }

    private float[] flat_data;
    private float MAX_X, MAX_Y;
    private int h, w;
    @Override
    protected void onDraw(Canvas cans){
        super.onDraw(cans);
        if (flat_data != null)
            drawViewImpl(cans);
    }

    public void hotFix2D(float[] data, int ww, int hh)
    {
        Log.d(TAG, "Dim2View: " + getWidth() + " x " + getHeight());

        if (data.length < hh * ww) return;
        flat_data = data;
        h = hh; w = ww;

        W = getWidth(); H = getHeight();
        Log.d(TAG, "Dim2View: hotFix2D data:" + ww + " x " + hh);
        isDim2 = true;
        invalidate();
    }

    public void hotFix1D(float[] data, float mx, float my)
    {
        Log.d(TAG, "Dim2View: " + getWidth() + " x " + getHeight());

        if (data.length < mx) return;
        flat_data = data;
        MAX_Y = my;
        MAX_X = mx;

        W = getWidth(); H = getHeight();
        Log.d(TAG, "Dim2View: hotFix1D data:" + mx + " - " + my);
        isDim2 = false;
        invalidate();
    }

    private void drawViewImpl(Canvas cans)
    {
        draw2DBackGND(cans);
        if (isDim2)
            draw2DArr(cans);
        else
            draw1DArr(cans);
    }

    private void draw2DBackGND(Canvas cans)
    {
        Paint pen = new Paint();
        pen.setColor(Color.GRAY);
        Log.d(TAG, "Dim2View: drawD2ViewImpl cans: " + cans + "," + getWidth() + "*" + getHeight());

        cans.drawText("原点", 10, 10, pen);
        cans.drawText("频率", 10, getHeight() - 10, pen);
        cans.drawText("时间", getWidth()-10,  10, pen);

        pen.setStrokeWidth( 2.0f );
        cans.drawLine(0, 0,  getWidth(), 0, pen); // x-ray
        cans.drawLine(0, 0,  0, getHeight(), pen); // y-ray

        for(int i = 0; i < getWidth(); i+=100)
            for(int j = 0; j < getHeight(); j+=100)
                cans.drawCircle(i, j, 1, pen);
    }

    private void draw1DArr(Canvas cans) {
        Paint pen = new Paint();
        pen.setColor(Color.RED);
        float ratiox = W / (MAX_X);

        for (int i = 0; i < MAX_X; i += 1)
            cans.drawCircle(i * ratiox, H * (flat_data[i] / MAX_Y),3, pen);
    }

    private void draw2DArr(Canvas cans)
    {
        Paint pen = new Paint();
        float ratiox = W / w, ratioy = H / h;

        Log.d(TAG, "draw2DArr: " + h + " x " + w  + ", " + ratioy + " " + ratiox);
        for(int i = 0; i < w; i++)
            for(int j = 0; j < h; j++)
            {
                int x = (int) (ratiox * i), y = (int) (ratioy * j);

                int color = getColorByIntensity( flat_data[ i * h + j ] );

                pen.setColor( color );
                pen.setAlpha((int) (5 + 250 *  flat_data[ i * h + j ]));

                cans.drawCircle(x, y, 2, pen);
            }
    }

    private int[] colorArray = {
            Color.parseColor("#0000FF"),  // 0.0 深蓝
            Color.parseColor("#0033FF"),  // 0.1 蓝
            Color.parseColor("#0066FF"),  // 0.2 浅蓝
            Color.parseColor("#0099FF"),  // 0.3 淡蓝
            Color.parseColor("#00CCFF"),  // 0.4 青蓝
            Color.parseColor("#00FFCC"),  // 0.5 青绿
            Color.parseColor("#33FF99"),  // 0.6 浅绿
            Color.parseColor("#66FF66"),  // 0.7 黄绿
            Color.parseColor("#FFCC00"),  // 0.8 橙黄
            Color.parseColor("#FF0000")   // 1.0 红
    };
    private float[] colorPositions = {0.0f, 0.1f, 0.2f, 0.3f, 0.4f, 0.5f, 0.6f, 0.7f, 0.8f, 1.0f};
    /**
     * 根据热度值计算对应颜色
     */
    private int getColorByIntensity(float intensity) {
        // 匹配热度值所在的颜色区间
        for (int i = 0; i < colorPositions.length - 1; i++) {
            float startPos = colorPositions[i];
            float endPos = colorPositions[i + 1];
            if (intensity >= startPos && intensity <= endPos) {
                // 计算区间内的渐变比例
                float ratio = (intensity - startPos) / (endPos - startPos);
                // 混合两种颜色
                return blendColors(colorArray[i], colorArray[i + 1], ratio);
            }
        }
        // 默认返回最高热度颜色
        return colorArray[colorArray.length - 1];
    }

    /**
     * 混合两种颜色（分解 ARGB 通道计算）
     */
    private int blendColors(int color1, int color2, float ratio) {
        float inverseRatio = 1 - ratio;
        // 分解 ARGB 四个通道
        int a = (int) (Color.alpha(color1) * inverseRatio + Color.alpha(color2) * ratio);
        int r = (int) (Color.red(color1) * inverseRatio + Color.red(color2) * ratio);
        int g = (int) (Color.green(color1) * inverseRatio + Color.green(color2) * ratio);
        int b = (int) (Color.blue(color1) * inverseRatio + Color.blue(color2) * ratio);
        // 合并通道返回新颜色
        return Color.argb(a, r, g, b);
    }
}
