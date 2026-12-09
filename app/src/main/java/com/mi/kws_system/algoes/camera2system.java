package com.mi.kws_system.algoes;

import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.ImageFormat;
import android.hardware.camera2.CameraAccessException;
import android.hardware.camera2.CameraCaptureSession;
import android.hardware.camera2.CameraDevice;
import android.hardware.camera2.CaptureRequest;
import android.hardware.camera2.CaptureResult;
import android.hardware.camera2.TotalCaptureResult;
import android.media.Image;
import android.media.ImageReader;
import android.util.Log;

import androidx.annotation.NonNull;

import java.nio.ByteBuffer;

public class camera2system {
    private CameraDevice mCameraDevice;
    private CameraCaptureSession mCaptureSession;
    private ImageReader mImageReader;
/*
* if (format == ImageFormat.YUV_420_888) {
    // YUV 格式有多个 plane
    Image.Plane[] planes = image.getPlanes();

    // Y 分量 (亮度)
    ByteBuffer yBuffer = planes[0].getBuffer();
    byte[] yData = new byte[yBuffer.remaining()];
    yBuffer.get(yData);

    // U 分量 (色度)
    ByteBuffer uBuffer = planes[1].getBuffer();
    byte[] uData = new byte[uBuffer.remaining()];
    uBuffer.get(uData);

    // V 分量 (色度)
    ByteBuffer vBuffer = planes[2].getBuffer();
    byte[] vData = new byte[vBuffer.remaining()];
    vBuffer.get(vData);

    // 所有数据都是 uint8 格式
}
* */
    private void initializeCamera() {
        // 创建 ImageReader 用于获取照片数据
        mImageReader = ImageReader.newInstance(1920, 1080, ImageFormat.JPEG, /*YUV_420_888 RAW_SENSOR*/1);
        mImageReader.setOnImageAvailableListener(
                new ImageReader.OnImageAvailableListener() {
                    @Override
                    public void onImageAvailable(ImageReader reader) {
                        Image image = reader.acquireLatestImage();
                        if (image != null) {
                            // 获取图像数据
                            ByteBuffer buffer = image.getPlanes()[0].getBuffer();
                            byte[] data = new byte[buffer.remaining()];
                            buffer.get(data);

                            // 转换为 Bitmap
                            Bitmap bitmap = BitmapFactory.decodeByteArray(data, 0, data.length);

                            //
                            float ImageRGB[] = getBitmapDataAsFloat(bitmap);

                            face_det_system.fd_infer(ImageRGB, bitmap.getHeight(), bitmap.getWidth(), 3);

                            // 获取图像元数据
                            processImageMetadata(image);

                            image.close();
                        }
                    }
                }, null);
    }

    private void takePicture() {
        if (mCameraDevice == null) return;

        try {
            final CaptureRequest.Builder captureBuilder =
                    mCameraDevice.createCaptureRequest(CameraDevice.TEMPLATE_STILL_CAPTURE);
            captureBuilder.addTarget(mImageReader.getSurface());
//            captureBuilder.set(CaptureRequest.JPEG_ORIENTATION, getOrientation());

            // 执行拍照
            mCaptureSession.capture(captureBuilder.build(),
                    new CameraCaptureSession.CaptureCallback() {
                        @Override
                        public void onCaptureCompleted(@NonNull CameraCaptureSession session,
                                                       @NonNull CaptureRequest request,
                                                       @NonNull TotalCaptureResult result) {
                            // 获取完整的照片元数据
                            processCaptureResult(result);
                        }
                    }, null);
        } catch (CameraAccessException e) {
            e.printStackTrace();
        }
    }

    private void processImageMetadata(Image image) {
        // 获取图像格式、时间戳等信息
        int format = image.getFormat();
        long timestamp = image.getTimestamp();
        int width = image.getWidth();
        int height = image.getHeight();

        Log.d("CameraMetadata", "Image format: " + format);
        Log.d("CameraMetadata", "Image size: " + width + "x" + height);
        Log.d("CameraMetadata", "Timestamp: " + timestamp);
    }

    private void processCaptureResult(TotalCaptureResult result) {
        // 获取曝光、ISO、焦距等相机参数
        Integer iso = result.get(CaptureResult.SENSOR_SENSITIVITY);
        Long exposureTime = result.get(CaptureResult.SENSOR_EXPOSURE_TIME);
        Float aperture = result.get(CaptureResult.LENS_APERTURE);
        Float focalLength = result.get(CaptureResult.LENS_FOCAL_LENGTH);

        Log.d("CameraMetadata", "ISO: " + iso);
        Log.d("CameraMetadata", "Exposure Time: " + exposureTime + " ns");
        Log.d("CameraMetadata", "Aperture: f/" + aperture);
        Log.d("CameraMetadata", "Focal Length: " + focalLength + " mm");
    }


    /**
     * 获取 Bitmap 数据并转换为不同的颜色空间
     */
    public static float[] getBitmapDataAsFloat(Bitmap bitmap) {
        int width = bitmap.getWidth();
        int height = bitmap.getHeight();
        int[] pixels = new int[width * height];
        bitmap.getPixels(pixels, 0, width, 0, 0, width, height);

        float[] floatData = new float[pixels.length * 3]; // RGB 三个通道

        for (int i = 0; i < pixels.length; i++) {
            int pixel = pixels[i];
            // 转换为 0-1 范围的浮点数
            floatData[i * 3] = ((pixel >> 16) & 0xFF) / 255.0f; // R
            floatData[i * 3 + 1] = ((pixel >> 8) & 0xFF) / 255.0f; // G
            floatData[i * 3 + 2] = (pixel & 0xFF) / 255.0f; // B
        }

        return floatData;
    }

    /**
     * 获取灰度数据
     */
    public static byte[] getGrayscaleData(Bitmap bitmap) {
        int width = bitmap.getWidth();
        int height = bitmap.getHeight();
        int[] pixels = new int[width * height];
        bitmap.getPixels(pixels, 0, width, 0, 0, width, height);

        byte[] grayscale = new byte[pixels.length];

        for (int i = 0; i < pixels.length; i++) {
            int pixel = pixels[i];
            int r = (pixel >> 16) & 0xFF;
            int g = (pixel >> 8) & 0xFF;
            int b = pixel & 0xFF;
            // 使用亮度公式计算灰度值
            grayscale[i] = (byte) (0.299 * r + 0.587 * g + 0.114 * b);
        }

        return grayscale;
    }



    /**
     * 将 signed byte 转换为 uint8 (0-255)
     */
    public static int byteToUint8(byte b) {
        return b & 0xFF;
    }

    /**
     * 批量转换 byte 数组为 uint8 数组
     */
    public static int[] bytesToUint8Array(byte[] byteArray) {
        int[] uint8Array = new int[byteArray.length];
        for (int i = 0; i < byteArray.length; i++) {
            uint8Array[i] = byteToUint8(byteArray[i]);
        }
        return uint8Array;
    }

    /**
     * 分析图像数据统计信息
     */
    public static void analyzeImageData(byte[] imageData) {
        int min = 255, max = 0;
        long sum = 0;

        for (byte b : imageData) {
            int value = b & 0xFF;
            if (value < min) min = value;
            if (value > max) max = value;
            sum += value;
        }

        double average = (double) sum / imageData.length;

        Log.d("ImageAnalysis",
                "Min: " + min + ", Max: " + max + ", Avg: " + average +
                        ", Size: " + imageData.length + " bytes");
    }

    /**
     * 保存 uint8 数据为灰度图（用于调试）
     */
    public static Bitmap createGrayBitmapFromUint8(int[] uint8Data, int width, int height) {
        Bitmap bitmap = Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888);

        for (int y = 0; y < height; y++) {
            for (int x = 0; x < width; x++) {
                int index = y * width + x;
                if (index < uint8Data.length) {
                    int gray = uint8Data[index];
                    int color = 0xFF000000 | (gray << 16) | (gray << 8) | gray;
                    bitmap.setPixel(x, y, color);
                }
            }
        }

        return bitmap;
    }
}
