package com.mi.btusbheadset.core.bluetooth;

/**
 * Bluetooth Class of Device (COD) helpers.
 *
 * <p>COD layout, Bluetooth Core Spec Vol 3 Part C 3.2.6:
 * <pre>
 *   bits 23..13  major service classes
 *   bits 12..8   major device class
 *   bits  7..2   minor device class
 * </pre>
 * The iPhone only offers a "headset"-like connection when the remote device
 * reports an Audio/Video major class, so the app has to override the default
 * phone COD before it becomes discoverable.
 */
public final class Cod {

    // Major service classes
    public static final int SERVICE_OBJECT_TRANSFER = 1 << 18; // 0x040000
    public static final int SERVICE_AUDIO = 1 << 19;           // 0x080000
    public static final int SERVICE_TELEPHONY = 1 << 20;       // 0x100000
    public static final int SERVICE_INFORMATION = 1 << 21;     // 0x200000

    // Major device class
    public static final int MAJOR_DEVICE_MASK = 0x1F << 8;
    public static final int MAJOR_DEVICE_AUDIO_VIDEO = 0x04 << 8; // 0x000400

    // Minor device class (only meaningful for Audio/Video major class)
    public static final int MINOR_DEVICE_MASK = 0x3F << 2;
    public static final int MINOR_AUDIO_WEARABLE_HEADSET = 0x01 << 2; // 0x04
    public static final int MINOR_AUDIO_LOUDSPEAKER = 0x05 << 2;      // 0x14
    public static final int MINOR_AUDIO_HEADPHONES = 0x06 << 2;       // 0x18

    /** Classic wearable headset COD, same value most Bluetooth headsets use (0x240404). */
    public static final int COD_HEADSET = SERVICE_INFORMATION | SERVICE_OBJECT_TRANSFER
            | MAJOR_DEVICE_AUDIO_VIDEO | MINOR_AUDIO_WEARABLE_HEADSET;

    /** Headphone COD (0x240418) - iOS shows a headphone icon. */
    public static final int COD_HEADPHONES = SERVICE_INFORMATION | SERVICE_OBJECT_TRANSFER
            | MAJOR_DEVICE_AUDIO_VIDEO | MINOR_AUDIO_HEADPHONES;

    /** Loudspeaker COD (0x240414). */
    public static final int COD_LOUDSPEAKER = SERVICE_INFORMATION | SERVICE_OBJECT_TRANSFER
            | MAJOR_DEVICE_AUDIO_VIDEO | MINOR_AUDIO_LOUDSPEAKER;

    private Cod() {
    }

    public static int majorDeviceClass(int cod) {
        return (cod & MAJOR_DEVICE_MASK) >> 8;
    }

    public static int minorDeviceClass(int cod) {
        return (cod & MINOR_DEVICE_MASK) >> 2;
    }

    public static boolean hasServiceClass(int cod, int serviceClass) {
        return (cod & serviceClass) == serviceClass;
    }

    public static boolean isAudioDevice(int cod) {
        return (cod & MAJOR_DEVICE_MASK) == MAJOR_DEVICE_AUDIO_VIDEO;
    }

    public static String describe(int cod) {
        String minor;
        if (isAudioDevice(cod)) {
            switch (cod & MINOR_DEVICE_MASK) {
                case MINOR_AUDIO_WEARABLE_HEADSET:
                    minor = "wearable headset";
                    break;
                case MINOR_AUDIO_LOUDSPEAKER:
                    minor = "loudspeaker";
                    break;
                case MINOR_AUDIO_HEADPHONES:
                    minor = "headphones";
                    break;
                default:
                    minor = "audio minor=" + minorDeviceClass(cod);
                    break;
            }
        } else {
            minor = "minor=" + minorDeviceClass(cod);
        }
        return "0x" + Integer.toHexString(cod) + " (major=" + majorDeviceClass(cod)
                + ", " + minor + ")";
    }
}
