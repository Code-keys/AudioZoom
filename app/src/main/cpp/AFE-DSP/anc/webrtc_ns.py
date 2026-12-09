"""
WebRTC Noise Suppression (NS) - Python Implementation

Based on WebRTC NS algorithm from modules/audio_processing/ns/
Implements spectral subtraction and Wiener filtering for noise reduction.

Algorithm overview:
  1. STFT (Short-Time Fourier Transform) analysis
  2. Noise estimation (quantile-based or minimum statistics)
  3. Speech/noise classification using features
  4. Spectral gain calculation (Wiener filter)
  5. Synthesis with overlap-add

Author: Python port of WebRTC NS (serves as ANC module)
"""

import numpy as np
from typing import Tuple, Optional
from enum import IntEnum


# ============================================================================
# Constants (from defines.h)
# ============================================================================

BLOCKL_MAX = 160           # Max processing block length
ANAL_BLOCKL_MAX = 256      # Max analysis block length
HALF_ANAL_BLOCKL = 129     # Half max analysis block length + 1

QUANTILE = 0.25            # Quantile for noise estimation
SIMULT = 3                 # Number of simultaneous noise estimates

# Processing flow (2 = new method with speech/noise classification)
PROCESS_FLOW = 2

# Smoothing and adaptation parameters
SMOOTH = 0.75              # Filter smoothing
DD_PR_SNR = 0.98           # DD update of prior SNR
LRT_TAVG = 0.50            # tavg parameter for LRT
SPECT_FL_TAVG = 0.30       # tavg parameter for spectral flatness
SPECT_DIFF_TAVG = 0.30     # tavg parameter for spectral difference
PRIOR_UPDATE = 0.10        # update parameter of prior model
NOISE_UPDATE = 0.90        # update parameter for noise
SPEECH_UPDATE = 0.99       # update parameter when likely speech

# Feature thresholds
LRT_FEATURE_THR = 0.5      # LRT feature threshold
SF_FEATURE_THR = 0.5       # Spectral Flatness threshold
SD_FEATURE_THR = 0.5       # Spectral Difference threshold

# Probability thresholds
PROB_RANGE = 0.20          # Probability threshold for noise state
GAMMA_PAUSE = 0.05         # Update for conservative noise estimate

# Gain calculation
B_LIM = 0.5                # Threshold in final energy gain factor


# ============================================================================
# NS Modes
# ============================================================================

class NSMode(IntEnum):
    """Noise suppression aggressiveness."""
    MILD = 0        # 6 dB suppression
    MEDIUM = 1      # 10 dB suppression
    AGGRESSIVE = 2  # 15 dB suppression


class NoiseSuppression:
    """WebRTC Noise Suppression implementation."""

    def __init__(self, sample_rate: int = 16000):
        self.fs = sample_rate

        # Frame parameters
        if sample_rate == 8000:
            self.blockLen = 80        # 10ms processing block
            self.anaLen = 128         # Analysis window length
        elif sample_rate == 16000:
            self.blockLen = 160       # 10ms processing block
            self.anaLen = 256         # Analysis window length
        else:
            raise ValueError(f"Unsupported sample rate: {sample_rate}")

        self.blockLen10ms = self.blockLen
        self.windShift = self.blockLen
        self.outLen = self.blockLen
        self.magnLen = self.anaLen // 2 + 1

        # Window (sqrt-hanning)
        self.window = np.sqrt(np.hanning(self.anaLen))

        # Buffers
        self.dataBuf = np.zeros(self.anaLen)
        self.syntBuf = np.zeros(self.anaLen)
        self.outBuf = np.zeros(3 * self.blockLen)

        # Noise estimation parameters
        self.density = np.zeros(SIMULT * self.magnLen)
        self.lquantile = np.zeros(SIMULT * self.magnLen)
        self.quantile = np.zeros(self.magnLen)
        self.counter = np.zeros(SIMULT, dtype=np.int32)
        self.updates = 0

        # Wiener filter parameters
        self.smooth = np.zeros(self.magnLen)
        self.overdrive = 1.0
        self.denoiseBound = 0.01

        # Speech/noise classification parameters
        self.blockInd = 0
        self.noisePrev = np.zeros(self.magnLen)
        self.magnPrev = np.zeros(self.magnLen)
        self.logLrtTimeAvg = np.zeros(self.magnLen)
        self.priorSpeechProb = 0.5

        # Feature data
        self.featureData = np.zeros(7)

        # Conservative noise estimate
        self.magnAvgPause = np.zeros(self.magnLen)

        # Signal energy
        self.signalEnergy = 0.0
        self.sumMagn = 0.0

        # Initial noise estimate
        self.whiteNoiseLevel = 0.01
        self.initMagnEst = np.ones(self.magnLen) * 0.01

        # Speech probability for high band
        self.speechProbHB = np.zeros(self.magnLen)

        # Aggressiveness mode
        self.aggrMode = NSMode.MEDIUM

        # Initialize
        self._init()

    def _init(self):
        """Initialize NS instance."""
        # Reset buffers
        self.dataBuf[:] = 0
        self.syntBuf[:] = 0
        self.outBuf[:] = 0

        # Initialize noise estimate
        self.noisePrev[:] = self.whiteNoiseLevel
        self.magnPrev[:] = 0
        self.logLrtTimeAvg[:] = 0

        # Initialize quantile noise estimate
        self.density[:] = 0
        self.lquantile[:] = 0
        self.quantile[:] = self.whiteNoiseLevel

        # Set mode
        self.set_mode(NSMode.MEDIUM)

    def set_mode(self, mode: int) -> bool:
        """Set noise suppression aggressiveness.

        Args:
            mode: 0=Mild (6dB), 1=Medium (10dB), 2=Aggressive (15dB)

        Returns:
            True if successful
        """
        if mode < 0 or mode > 2:
            return False

        self.aggrMode = mode

        # Set overdrive based on mode
        overdrive_map = {0: 1.0, 1: 2.0, 2: 4.0}
        self.overdrive = overdrive_map[mode]

        # Set denoise bound
        denoise_map = {0: 0.25, 1: 0.1, 2: 0.05}
        self.denoiseBound = denoise_map[mode]

        return True

    def process(self, in_frame: np.ndarray) -> np.ndarray:
        """Process one frame of audio.

        Args:
            in_frame: Input audio frame (blockLen samples)

        Returns:
            Output audio frame (blockLen samples)
        """
        # Ensure correct length
        if len(in_frame) != self.blockLen:
            # Pad or truncate
            if len(in_frame) < self.blockLen:
                in_frame = np.pad(in_frame, (0, self.blockLen - len(in_frame)))
            else:
                in_frame = in_frame[:self.blockLen]

        # Convert to float
        in_frame = in_frame.astype(np.float64)

        # Update data buffer (overlap)
        self.dataBuf[:self.anaLen - self.blockLen] = self.dataBuf[self.blockLen:]
        self.dataBuf[self.anaLen - self.blockLen:] = in_frame

        # Apply window
        windowed = self.dataBuf * self.window

        # FFT
        spectrum = np.fft.rfft(windowed)
        magn = np.abs(spectrum)
        phase = np.angle(spectrum)

        # Update signal energy
        self.signalEnergy = np.sum(magn ** 2)
        self.sumMagn = np.sum(magn)

        # Noise estimation
        self._noise_estimation(magn)

        # Speech/noise classification
        speech_prob = self._speech_noise_classification(magn)

        # Calculate spectral gain
        gain = self._calculate_gain(magn, speech_prob)

        # Apply gain
        enhanced_spectrum = magn * gain * np.exp(1j * phase)

        # IFFT
        enhanced_windowed = np.fft.irfft(enhanced_spectrum, n=self.anaLen)

        # Overlap-add
        self.outBuf[:self.anaLen] += enhanced_windowed

        # Extract output
        output = self.outBuf[:self.blockLen].copy()

        # Update buffers
        self.outBuf[:self.anaLen - self.blockLen] = self.outBuf[self.blockLen:self.anaLen]
        self.outBuf[self.anaLen - self.blockLen:] = 0

        # Store magnitude for next frame
        self.magnPrev = magn.copy()

        return output.astype(np.int16)

    def _noise_estimation(self, magn: np.ndarray):
        """Estimate noise spectrum."""
        # Quantile-based noise estimation
        self.updates += 1

        if self.updates < SIMULT * self.magnLen:
            # Initialization phase
            for k in range(self.magnLen):
                self.quantile[k] = magn[k] * 0.5
        else:
            # Update quantile estimate
            gamma = 0.99
            for k in range(self.magnLen):
                if magn[k] < self.quantile[k]:
                    self.quantile[k] = gamma * self.quantile[k] + (1 - gamma) * magn[k]
                else:
                    self.quantile[k] = 0.999 * self.quantile[k]

        # Smooth noise estimate
        alpha = 0.95
        self.noisePrev = alpha * self.noisePrev + (1 - alpha) * self.quantile

    def _speech_noise_classification(self, magn: np.ndarray) -> np.ndarray:
        """Classify speech and noise using features."""
        # Compute features
        self._compute_features(magn)

        # LRT (Likelihood Ratio Test)
        log_lrt = self._compute_lrt(magn)

        # Update time-averaged LRT
        self.logLrtTimeAvg = LRT_TAVG * self.logLrtTimeAvg + (1 - LRT_TAVG) * log_lrt

        # Speech probability from LRT
        speech_prob = 1.0 / (1.0 + np.exp(-self.logLrtTimeAvg))

        # Combine with prior
        self.priorSpeechProb = PRIOR_UPDATE * self.priorSpeechProb + \
                               (1 - PRIOR_UPDATE) * speech_prob

        # Final speech probability
        speech_prob = 0.5 * speech_prob + 0.5 * self.priorSpeechProb

        return speech_prob

    def _compute_features(self, magn: np.ndarray):
        """Compute features for speech/noise classification."""
        # Spectral flatness
        log_magn = np.log(magn + 1e-10)
        self.featureData[0] = np.exp(np.mean(log_magn)) / (np.mean(magn) + 1e-10)

        # Spectral difference
        if np.sum(self.magnPrev) > 0:
            self.featureData[1] = np.sum((magn - self.magnPrev) ** 2) / \
                                  (np.sum(self.magnPrev ** 2) + 1e-10)
        else:
            self.featureData[1] = 0

        # Signal energy
        self.featureData[2] = self.signalEnergy

        # Sum of magnitudes
        self.featureData[3] = self.sumMagn

    def _compute_lrt(self, magn: np.ndarray) -> np.ndarray:
        """Compute Log Likelihood Ratio for each frequency bin."""
        log_lrt = np.zeros(self.magnLen)

        for k in range(self.magnLen):
            # SNR estimate
            noise_pow = self.noisePrev[k] ** 2 + 1e-10
            signal_pow = magn[k] ** 2

            # Prior SNR (decision-directed)
            prior_snr = DD_PR_SNR * (self.magnPrev[k] ** 2 / noise_pow) + \
                        (1 - DD_PR_SNR) * max(signal_pow / noise_pow - 1, 0)

            # Posterior SNR
            posterior_snr = signal_pow / noise_pow

            # LRT
            log_lrt[k] = 0.5 * prior_snr * posterior_snr / (1 + prior_snr)

        return log_lrt

    def _calculate_gain(self, magn: np.ndarray,
                        speech_prob: np.ndarray) -> np.ndarray:
        """Calculate spectral gain using Wiener filter."""
        gain = np.zeros(self.magnLen)

        for k in range(self.magnLen):
            noise_pow = self.noisePrev[k] ** 2 + 1e-10
            signal_pow = magn[k] ** 2

            # Wiener filter
            wiener_gain = max(signal_pow - noise_pow, 0) / (signal_pow + 1e-10)

            # Apply speech probability
            gain[k] = speech_prob[k] * 1.0 + (1 - speech_prob[k]) * wiener_gain

            # Apply denoise bound
            gain[k] = max(gain[k], self.denoiseBound)

            # Apply overdrive
            gain[k] = gain[k] ** (1.0 / self.overdrive)

        # Smooth gain
        self.smooth = SMOOTH * self.smooth + (1 - SMOOTH) * gain

        return self.smooth

    def process_stream(self, audio: np.ndarray) -> np.ndarray:
        """Process audio stream with noise suppression.

        Args:
            audio: Full audio signal

        Returns:
            Processed audio signal
        """
        n_frames = len(audio) // self.blockLen
        output = np.zeros(n_frames * self.blockLen, dtype=np.int16)

        for i in range(n_frames):
            start = i * self.blockLen
            end = start + self.blockLen
            frame = audio[start:end]

            output[start:end] = self.process(frame)

        return output


# ============================================================================
# ANC (Active Noise Cancellation) - Enhanced NS wrapper
# ============================================================================

class WebRtcANC:
    """Active Noise Cancellation based on WebRTC NS.

    This module provides noise cancellation/suppression functionality
    similar to what's used in headphones and communication systems.
    """

    def __init__(self, sample_rate: int = 16000):
        self.sample_rate = sample_rate
        self.ns = NoiseSuppression(sample_rate)

        # Additional ANC-specific parameters
        self.noise_estimate = None
        self.adaptation_rate = 0.1

    def set_mode(self, mode: int):
        """Set ANC aggressiveness.

        Args:
            mode: 0=Mild, 1=Medium, 2=Aggressive
        """
        self.ns.set_mode(mode)

    def process(self, audio: np.ndarray) -> np.ndarray:
        """Process audio for noise cancellation.

        Args:
            audio: Input audio samples

        Returns:
            Noise-cancelled audio
        """
        return self.ns.process(audio)

    def process_stream(self, audio: np.ndarray) -> np.ndarray:
        """Process audio stream.

        Args:
            audio: Full audio signal

        Returns:
            Processed audio signal
        """
        return self.ns.process_stream(audio)

    def estimate_noise(self, audio: np.ndarray) -> np.ndarray:
        """Estimate noise spectrum from audio.

        Args:
            audio: Audio samples (should contain noise)

        Returns:
            Noise spectrum estimate
        """
        # Use NS internal noise estimate
        return self.ns.noisePrev.copy()

    def get_snr_estimate(self) -> float:
        """Get current SNR estimate.

        Returns:
            Estimated SNR in dB
        """
        signal_pow = self.ns.signalEnergy
        noise_pow = np.sum(self.ns.noisePrev ** 2) + 1e-10

        snr_db = 10 * np.log10(signal_pow / noise_pow + 1e-10)
        return snr_db


# ============================================================================
# Convenience functions
# ============================================================================

def denoise_audio(audio: np.ndarray, sample_rate: int = 16000,
                  mode: int = 1) -> np.ndarray:
    """Simple audio denoising function.

    Args:
        audio: Input audio samples (int16)
        sample_rate: Sampling frequency
        mode: 0=Mild, 1=Medium, 2=Aggressive

    Returns:
        Denoised audio
    """
    anc = WebRtcANC(sample_rate)
    anc.set_mode(mode)
    return anc.process_stream(audio)
