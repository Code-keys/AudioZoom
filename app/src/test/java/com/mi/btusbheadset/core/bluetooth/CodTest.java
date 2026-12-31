package com.mi.btusbheadset.core.bluetooth;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

import org.junit.Test;

public class CodTest {

    @Test
    public void headsetCodMatchesClassicValue() {
        assertEquals(0x240404, Cod.COD_HEADSET);
    }

    @Test
    public void headsetCodIsAudioVideoDevice() {
        assertEquals(0x04, Cod.majorDeviceClass(Cod.COD_HEADSET));
        assertEquals(0x01, Cod.minorDeviceClass(Cod.COD_HEADSET));
        assertTrue(Cod.isAudioDevice(Cod.COD_HEADSET));
    }

    @Test
    public void headphonesCodHasHeadphonesMinorClass() {
        assertEquals(0x240418, Cod.COD_HEADPHONES);
        assertEquals(0x06, Cod.minorDeviceClass(Cod.COD_HEADPHONES));
    }

    @Test
    public void loudspeakerCodHasLoudspeakerMinorClass() {
        assertEquals(0x240414, Cod.COD_LOUDSPEAKER);
        assertEquals(0x05, Cod.minorDeviceClass(Cod.COD_LOUDSPEAKER));
    }

    @Test
    public void serviceClassBitsAreMatched() {
        assertTrue(Cod.hasServiceClass(Cod.COD_HEADSET, Cod.SERVICE_INFORMATION));
        assertTrue(Cod.hasServiceClass(Cod.COD_HEADSET, Cod.SERVICE_OBJECT_TRANSFER));
        assertFalse(Cod.hasServiceClass(Cod.COD_HEADSET, Cod.SERVICE_AUDIO));
    }

    @Test
    public void nonAudioDeviceIsNotAudio() {
        // smartphone COD 0x2C9404 -> major device class 0x04? no: 0x9404 >> 8 & 0x1f = 0x14 (0x14 = phone)
        assertFalse(Cod.isAudioDevice(0x2C9404));
        assertEquals(0x14, Cod.majorDeviceClass(0x2C9404));
    }

    @Test
    public void zeroAndNegativeValuesAreHandled() {
        assertEquals(0, Cod.majorDeviceClass(0));
        assertFalse(Cod.isAudioDevice(0));
        assertFalse(Cod.isAudioDevice(-1 & 0xFF000000));
        assertTrue(Cod.describe(Cod.COD_HEADSET).contains("0x240404"));
    }
}
