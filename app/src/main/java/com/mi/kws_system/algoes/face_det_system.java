package com.mi.kws_system.algoes;

public class face_det_system {
    public static boolean fd_inited;
    public static native int fd_init(String s);
    public static native int fd_infer(float[] img, int h, int w, int c);

    public static native int kws_init(String s);
}
