"""
WebRTC Automatic Gain Control (AGC) - Python Implementation

Based on WebRTC AGC algorithm from modules/audio_processing/agc/
Implements both analog and digital AGC with VAD-based adaptation.

Algorithm overview:
  1. Analog AGC: Adjusts microphone gain based on signal level
  2. Digital AGC: Applies digital gain with compression and limiting
  3. VAD integration: Uses voice activity for adaptive behavior

Author: Python port of WebRTC AGC
"""

import numpy as np
from typing import Tuple, Optional
from dataclasses import dataclass, field


# ============================================================================
# Constants (from analog_agc.h and digital_agc.h)
# ============================================================================

RXX_BUFFER_LEN = 10

kMsecSpeechInner = 520
kMsecSpeechOuter = 340
kNormalVadThreshold = 400

kAlphaShortTerm = 6   # 1 >> 6 = 0.0156
kAlphaLongTerm = 10   # 1 >> 10 = 0.000977

# Target level parameters (dBfs)
kAnalogTargetLevel = -22  # dBfs
kTargetLevelDbfs = -3     # Default target level in -dBfs

# Compression gain
kCompressionGaindB = 9  # Default compression gain in dB


# ============================================================================
# VAD for AGC (simplified version)
# ============================================================================

class AgcVad:
    """VAD for AGC adaptation."""

    def __init__(self):
        self.HPstate = 0.0
        self.counter = 0
        self.logRatio = 0.0  # log(P(active)/P(inactive))
        self.meanLongTerm = 0.0
        self.varianceLongTerm = 0.0
        self.stdLongTerm = 0.0
        self.meanShortTerm = 0.0
        self.varianceShortTerm = 0.0
        self.stdShortTerm = 0.0

    def process(self, audio: np.ndarray) -> float:
        """Process audio and return VAD probability (0-1).

        Args:
            audio: Audio samples

        Returns:
            Probability of active speech (0-1)
        """
        # High-pass filter
        filtered = self._high_pass(audio)

        # Compute energy
        energy = np.mean(filtered ** 2)

        # Update statistics
        self._update_statistics(energy)

        # Compute log likelihood ratio
        if self.stdLongTerm > 0 and self.stdShortTerm > 0:
            # Simplified VAD decision based on energy
            z_score = (energy - self.meanShortTerm) / (self.stdShortTerm + 1e-10)

            # Map to probability using sigmoid
            self.logRatio = 1.0 / (1.0 + np.exp(-z_score))

        return self.logRatio

    def _high_pass(self, audio: np.ndarray) -> np.ndarray:
        """Simple high-pass filter."""
        out = np.zeros(len(audio))
        alpha = 0.99

        for i in range(len(audio)):
            self.HPstate = alpha * self.HPstate + audio[i]
            out[i] = audio[i] - self.HPstate

        return out

    def _update_statistics(self, energy: float):
        """Update long-term and short-term statistics."""
        # Short-term (fast adaptation)
        alpha_short = 1.0 / (1 << kAlphaShortTerm)
        self.meanShortTerm = (1 - alpha_short) * self.meanShortTerm + alpha_short * energy
        self.varianceShortTerm = (1 - alpha_short) * self.varianceShortTerm + \
                                 alpha_short * (energy - self.meanShortTerm) ** 2
        self.stdShortTerm = np.sqrt(self.varianceShortTerm)

        # Long-term (slow adaptation)
        alpha_long = 1.0 / (1 << kAlphaLongTerm)
        self.meanLongTerm = (1 - alpha_long) * self.meanLongTerm + alpha_long * energy
        self.varianceLongTerm = (1 - alpha_long) * self.varianceLongTerm + \
                                alpha_long * (energy - self.meanLongTerm) ** 2
        self.stdLongTerm = np.sqrt(self.varianceLongTerm)


# ============================================================================
# Digital AGC
# ============================================================================

class DigitalAgc:
    """Digital AGC with compression and limiting."""

    def __init__(self, agc_mode: int = 0):
        self.capacitorSlow = 0.0
        self.capacitorFast = 0.0
        self.gain = 1.0
        self.gatePrevious = 0
        self.agcMode = agc_mode

        # VAD for nearend and farend
        self.vadNearend = AgcVad()
        self.vadFarend = AgcVad()

        # Gain table (will be calculated)
        self.gainTable = np.zeros(32)

        # Initialize gain table
        self._calculate_gain_table(kCompressionGaindB, kTargetLevelDbfs)

    def _calculate_gain_table(self, compression_gain_db: float,
                               target_level_dbfs: float):
        """Calculate gain table for compression."""
        # Simplified gain table calculation
        # In WebRTC, this is more complex with limiter support
        for i in range(32):
            # Map index to input level (0-1)
            input_level = i / 31.0

            # Apply compression curve
            if input_level > 0:
                input_db = 20 * np.log10(input_level + 1e-10)

                # Target level with compression
                output_db = target_level_dbfs + compression_gain_db * \
                           (1 - np.exp(-input_level * 3))

                # Convert back to linear gain
                self.gainTable[i] = 10 ** (output_db / 20) / (input_level + 1e-10)
            else:
                self.gainTable[i] = 1.0

    def process(self, in_near: np.ndarray, sample_rate: int,
                low_level_signal: bool = False) -> np.ndarray:
        """Process audio with digital AGC.

        Args:
            in_near: Input audio samples
            sample_rate: Sampling frequency
            low_level_signal: Flag for low level signal

        Returns:
            Output audio samples
        """
        # Compute frame energy
        energy = np.mean(in_near.astype(np.float64) ** 2)

        # Update capacitors (envelope followers)
        self._update_capacitors(energy)

        # Get target gain
        target_gain = self._get_target_gain()

        # Smooth gain changes
        self._smooth_gain(target_gain)

        # Apply gain
        output = in_near.astype(np.float64) * self.gain

        # Apply limiter if enabled
        output = self._apply_limiter(output)

        return output.astype(np.int16)

    def _update_capacitors(self, energy: float):
        """Update fast and slow envelope followers."""
        # Fast capacitor (attack)
        attack_coeff = 0.9
        release_coeff = 0.99

        if energy > self.capacitorFast:
            self.capacitorFast = attack_coeff * self.capacitorFast + (1 - attack_coeff) * energy
        else:
            self.capacitorFast = release_coeff * self.capacitorFast + (1 - release_coeff) * energy

        # Slow capacitor (release)
        slow_coeff = 0.999
        self.capacitorSlow = slow_coeff * self.capacitorSlow + (1 - slow_coeff) * energy

    def _get_target_gain(self) -> float:
        """Calculate target gain based on signal level."""
        # Reference level
        ref_level = 0.01  # -40 dB

        if self.capacitorSlow > 0:
            # Compute desired gain to reach target level
            current_level = np.sqrt(self.capacitorSlow)
            target_gain = ref_level / (current_level + 1e-10)

            # Limit gain range
            target_gain = np.clip(target_gain, 0.1, 10.0)
        else:
            target_gain = 1.0

        return target_gain

    def _smooth_gain(self, target_gain: float):
        """Smooth gain changes to avoid artifacts."""
        # Attack/release smoothing
        if target_gain < self.gain:
            # Gain reduction (attack) - fast
            attack_rate = 0.3
            self.gain = attack_rate * target_gain + (1 - attack_rate) * self.gain
        else:
            # Gain increase (release) - slow
            release_rate = 0.01
            self.gain = release_rate * target_gain + (1 - release_rate) * self.gain

    def _apply_limiter(self, audio: np.ndarray) -> np.ndarray:
        """Apply soft limiter to prevent clipping."""
        # Soft clipping using tanh
        max_val = 32767.0
        normalized = audio / max_val
        limited = np.tanh(normalized * 1.2) * max_val

        return limited


# ============================================================================
# Analog AGC
# ============================================================================

class AnalogAgc:
    """Analog AGC for microphone gain control."""

    def __init__(self, sample_rate: int = 16000):
        self.fs = sample_rate
        self.compressionGaindB = kCompressionGaindB
        self.targetLevelDbfs = kTargetLevelDbfs
        self.agcMode = 0  # 0=adaptive analog, 1=adaptive digital, 2=fixed digital
        self.limiterEnable = True

        # Target level parameters
        self.analogTargetLevel = 0
        self.startUpperLimit = 0
        self.startLowerLimit = 0
        self.upperPrimaryLimit = 0
        self.lowerPrimaryLimit = 0
        self.upperSecondaryLimit = 0
        self.lowerSecondaryLimit = 0

        # State variables
        self.Rxx160w32 = 0.0
        self.Rxx16_LPw32 = 0.0
        self.Rxx160_LPw32 = 0.0
        self.Rxx16_LPw32Max = 0.0
        self.Rxx16_vectorw32 = np.zeros(RXX_BUFFER_LEN)
        self.Rxx16pos = 0

        # Envelope
        self.env = np.zeros((2, 10))
        self.envSum = 0

        # VAD
        self.vadMic = AgcVad()
        self.vadThreshold = kNormalVadThreshold

        # Microphone level
        self.micRef = 0
        self.gainTableIdx = 0
        self.micGainIdx = 0
        self.micVol = 255  # Initial volume (0-255)
        self.maxLevel = 255
        self.maxAnalog = 255
        self.minLevel = 0

        # State
        self.initFlag = False
        self.firstCall = True
        self.msZero = 0
        self.activeSpeech = 0
        self.muteGuardMs = 0

        # Digital AGC
        self.digitalAgc = DigitalAgc(agc_mode=0)

        # Initialize
        self._init()

    def _init(self):
        """Initialize AGC."""
        # Set target level limits (simplified)
        self.analogTargetLevel = 846805 * RXX_BUFFER_LEN  # -22 dBfs
        self.startUpperLimit = 1066064 * RXX_BUFFER_LEN   # -21 dBfs
        self.startLowerLimit = 672641 * RXX_BUFFER_LEN    # -23 dBfs
        self.upperPrimaryLimit = 1342095 * RXX_BUFFER_LEN  # -20 dBfs
        self.lowerPrimaryLimit = 534298 * RXX_BUFFER_LEN   # -24 dBfs
        self.upperSecondaryLimit = 2677832 * RXX_BUFFER_LEN  # -17 dBfs
        self.lowerSecondaryLimit = 267783 * RXX_BUFFER_LEN   # -27 dBfs

        self.initFlag = True

    def process(self, in_near: np.ndarray, sample_rate: int,
                ms_in_snd_card_buf: int = 0) -> Tuple[np.ndarray, int]:
        """Process audio with analog AGC.

        Args:
            in_near: Input audio samples
            sample_rate: Sampling frequency
            ms_in_snd_card_buf: System delay in ms

        Returns:
            (output_audio, mic_level)
        """
        if not self.initFlag:
            self._init()

        # Process with VAD
        vad_level = self.vadMic.process(in_near)

        # Compute frame energy
        frame_energy = np.mean(in_near.astype(np.float64) ** 2)

        # Update energy estimates
        self._update_energy_estimates(frame_energy)

        # Adjust microphone level
        self._adjust_mic_level(frame_energy, vad_level)

        # Apply digital AGC
        output = self.digitalAgc.process(in_near, sample_rate)

        return output, self.micVol

    def _update_energy_estimates(self, energy: float):
        """Update energy estimates for AGC adaptation."""
        # Update Rxx16 vector (subframe energies)
        self.Rxx16_vectorw32[self.Rxx16pos] = energy
        self.Rxx16pos = (self.Rxx16pos + 1) % RXX_BUFFER_LEN

        # Low-pass filter
        alpha = 0.9
        self.Rxx16_LPw32 = alpha * self.Rxx16_LPw32 + (1 - alpha) * energy

        # Update max
        self.Rxx16_LPw32Max = max(self.Rxx16_LPw32Max * 0.99, self.Rxx16_LPw32)

        # Frame energy (average of subframes)
        self.Rxx160w32 = np.mean(self.Rxx16_vectorw32)

        # Low-pass filter frame energy
        self.Rxx160_LPw32 = alpha * self.Rxx160_LPw32 + (1 - alpha) * self.Rxx160w32

    def _adjust_mic_level(self, energy: float, vad_level: float):
        """Adjust microphone level based on energy and VAD."""
        # Only adjust during speech
        if vad_level < 0.5:
            return

        # Check if level is too low or too high
        if self.Rxx160_LPw32 < self.lowerPrimaryLimit:
            # Level too low, increase gain
            if self.micVol < self.maxLevel:
                self.micVol = min(self.micVol + 1, self.maxLevel)
                self._apply_mic_gain()

        elif self.Rxx160_LPw32 > self.upperPrimaryLimit:
            # Level too high, decrease gain
            if self.micVol > self.minLevel:
                self.micVol = max(self.micVol - 1, self.minLevel)
                self._apply_mic_gain()

    def _apply_mic_gain(self):
        """Apply microphone gain change."""
        # In real implementation, this would adjust hardware gain
        # For simulation, we just update the gain index
        self.micGainIdx = self.micVol

    def set_config(self, compression_gain_db: int = None,
                   target_level_dbfs: int = None,
                   limiter_enable: bool = None):
        """Set AGC configuration.

        Args:
            compression_gain_db: Compression gain in dB
            target_level_dbfs: Target level in -dBfs
            limiter_enable: Enable/disable limiter
        """
        if compression_gain_db is not None:
            self.compressionGaindB = compression_gain_db
            self.digitalAgc._calculate_gain_table(
                compression_gain_db, self.targetLevelDbfs)

        if target_level_dbfs is not None:
            self.targetLevelDbfs = target_level_dbfs
            self.digitalAgc._calculate_gain_table(
                self.compressionGaindB, target_level_dbfs)

        if limiter_enable is not None:
            self.limiterEnable = limiter_enable

    def get_analog_level(self) -> Tuple[int, int]:
        """Get current analog level.

        Returns:
            (microphone_level, max_level)
        """
        return self.micVol, self.maxLevel

    def set_analog_level(self, level: int):
        """Set analog microphone level.

        Args:
            level: Microphone level (0-255)
        """
        self.micVol = np.clip(level, 0, 255)
        self._apply_mic_gain()


# ============================================================================
# Unified AGC wrapper
# ============================================================================

class WebRtcAgc:
    """Unified WebRTC AGC wrapper."""

    def __init__(self, sample_rate: int = 16000):
        self.sample_rate = sample_rate
        self.analog_agc = AnalogAgc(sample_rate)
        self.digital_agc = DigitalAgc()

        # Configuration
        self.compression_gain_db = kCompressionGaindB
        self.target_level_dbfs = kTargetLevelDbfs
        self.limiter_enable = True

    def process(self, audio: np.ndarray, sample_rate: int = None,
                ms_in_snd_card_buf: int = 0) -> np.ndarray:
        """Process audio with AGC.

        Args:
            audio: Input audio samples
            sample_rate: Sampling frequency (defaults to init rate)
            ms_in_snd_card_buf: System delay in ms

        Returns:
            Processed audio samples
        """
        if sample_rate is None:
            sample_rate = self.sample_rate

        # Process with analog AGC (includes digital AGC)
        output, mic_level = self.analog_agc.process(
            audio, sample_rate, ms_in_snd_card_buf)

        return output

    def process_stream(self, audio: np.ndarray, sample_rate: int = None,
                       frame_ms: int = 10) -> np.ndarray:
        """Process audio stream with AGC.

        Args:
            audio: Full audio signal
            sample_rate: Sampling frequency
            frame_ms: Frame length in milliseconds

        Returns:
            Processed audio signal
        """
        if sample_rate is None:
            sample_rate = self.sample_rate

        frame_length = int(sample_rate * frame_ms / 1000)
        n_frames = len(audio) // frame_length

        output = np.zeros(n_frames * frame_length, dtype=np.int16)

        for i in range(n_frames):
            start = i * frame_length
            end = start + frame_length
            frame = audio[start:end]

            processed = self.process(frame, sample_rate)
            output[start:end] = processed

        return output

    def set_config(self, compression_gain_db: int = 9,
                   target_level_dbfs: int = 3,
                   limiter_enable: bool = True):
        """Set AGC configuration.

        Args:
            compression_gain_db: Compression gain in dB (default 9)
            target_level_dbfs: Target level in -dBfs (default 3)
            limiter_enable: Enable/disable limiter
        """
        self.compression_gain_db = compression_gain_db
        self.target_level_dbfs = target_level_dbfs
        self.limiter_enable = limiter_enable

        self.analog_agc.set_config(
            compression_gain_db, target_level_dbfs, limiter_enable)

    def get_level(self) -> int:
        """Get current AGC level."""
        mic_level, _ = self.analog_agc.get_analog_level()
        return mic_level

    def set_level(self, level: int):
        """Set AGC level."""
        self.analog_agc.set_analog_level(level)
