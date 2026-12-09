"""
WebRTC Voice Activity Detection (VAD) - Python Implementation

Based on WebRTC VAD algorithm from common_audio/vad/
Implements GMM-based voice activity detection with multiple frequency bands.

Algorithm overview:
  1. Filterbank analysis (6 frequency bands)
  2. Gaussian Mixture Model (GMM) probability calculation
  3. Likelihood Ratio Test (LRT) for speech/noise decision
  4. Hangover logic for smooth decisions

Author: Python port of WebRTC VAD
"""

import numpy as np
from typing import Tuple, Optional
from enum import IntEnum


# ============================================================================
# Constants (from vad_core.c)
# ============================================================================

kNumChannels = 6       # Number of frequency bands
kNumGaussians = 2      # Number of Gaussians per channel in GMM
kTableSize = kNumChannels * kNumGaussians  # 12
kMinEnergy = 10        # Minimum energy required to trigger audio signal

# Spectrum Weighting
kSpectrumWeight = np.array([6, 8, 10, 12, 14, 16], dtype=np.float64)

# GMM model parameters (Q7 fixed-point converted to float)
kNoiseDataWeights = np.array([34, 62, 72, 66, 53, 25, 94, 66, 56, 62, 75, 103], dtype=np.float64) / 128.0
kSpeechDataWeights = np.array([48, 82, 45, 87, 50, 47, 80, 46, 83, 41, 78, 81], dtype=np.float64) / 128.0

kNoiseDataMeans = np.array([6738, 4892, 7065, 6715, 6771, 3369, 7646, 3863, 7820, 7266, 5020, 4362], dtype=np.float64) / 128.0
kSpeechDataMeans = np.array([8306, 10085, 10078, 11823, 11843, 6309, 9473, 9571, 10879, 7581, 8180, 7483], dtype=np.float64) / 128.0

kNoiseDataStds = np.array([378, 1064, 493, 582, 688, 593, 474, 697, 475, 688, 421, 455], dtype=np.float64) / 128.0
kSpeechDataStds = np.array([555, 505, 567, 524, 585, 1231, 509, 828, 492, 1540, 1079, 850], dtype=np.float64) / 128.0

# Constants for GMM probability calculation
kMaxSpeechFrames = 6    # Maximum consecutive speech frames
kMinStd = 384.0 / 128.0 # Minimum standard deviation

# Constants for mode settings
kNoiseUpdateConst = 655.0 / 32768.0    # Q15
kSpeechUpdateConst = 6554.0 / 32768.0  # Q15
kBackEta = 154.0 / 256.0               # Q8

# Minimum difference between the two models (Q5)
kMinimumDifference = np.array([544, 544, 576, 576, 576, 576], dtype=np.float64) / 32.0

# Upper limit of mean value for speech model (Q7)
kMaximumSpeech = np.array([11392, 11392, 11520, 11520, 11520, 11520], dtype=np.float64) / 128.0

# Minimum value for mean value
kMinimumMean = np.array([640, 768], dtype=np.float64) / 128.0

# Upper limit of mean value for noise model (Q7)
kMaximumNoise = np.array([9216, 9088, 8960, 8832, 8704, 8576], dtype=np.float64) / 128.0


class VADMode(IntEnum):
    """VAD aggressiveness mode."""
    QUALITY = 0        # High quality, more speech detected
    LOW_BITRATE = 1    # Low bitrate
    AGGRESSIVE = 2     # Aggressive
    VERY_AGGRESSIVE = 3  # Very aggressive


# Thresholds for different frame lengths (10ms, 20ms, 30ms) and modes
kOverHangMax1 = {
    0: [8, 4, 3], 1: [8, 4, 3], 2: [6, 3, 2], 3: [6, 3, 2]
}
kOverHangMax2 = {
    0: [14, 7, 5], 1: [14, 7, 5], 2: [9, 5, 3], 3: [9, 5, 3]
}
kLocalThreshold = {
    0: [24, 21, 24], 1: [37, 32, 37], 2: [82, 78, 82], 3: [94, 94, 94]
}
kGlobalThreshold = {
    0: [57, 48, 57], 1: [100, 80, 100], 2: [285, 260, 285], 3: [1100, 1050, 1100]
}


# ============================================================================
# GMM Probability calculation
# ============================================================================

def gaussian_probability(input_val: float, mean: float, std: float) -> Tuple[float, float]:
    """Calculate Gaussian probability.

    For a normal distribution:
        P(x) = 1/s * exp(-(x-m)^2 / (2*s^2))

    Args:
        input_val: Input value (Q4 -> float)
        mean: Mean of Gaussian (Q7 -> float)
        std: Standard deviation (Q7 -> float)

    Returns:
        (probability, delta) where delta is used for model updates
    """
    if std < kMinStd:
        std = kMinStd

    inv_std = 1.0 / std
    inv_std2 = inv_std * inv_std

    # delta = (x - m) / s^2 (Q11 -> float)
    delta = (input_val - mean) * inv_std2

    # exponent = (x - m)^2 / (2 * s^2)
    exponent = delta * (input_val - mean) / 2.0

    # Calculate exp(-exponent) with overflow protection
    if exponent < 22.0:  # kCompVar equivalent
        exp_value = np.exp(-exponent)
    else:
        exp_value = 0.0

    probability = inv_std * exp_value
    return probability, delta


# ============================================================================
# Filterbank for frequency band analysis
# ============================================================================

class VADFilterbank:
    """Filterbank for splitting audio into frequency bands."""

    def __init__(self):
        # All-pass filter coefficients for downsampling
        self.downsampling_filter_states = np.zeros(4)
        self.hp_filter_state = np.zeros(4)
        self.state_48_to_8 = np.zeros(6)

    def all_pass(self, data: np.ndarray, data_hp: np.ndarray,
                 filter_state: np.ndarray) -> np.ndarray:
        """All-pass filter for downsampling."""
        tmp32 = np.zeros(len(data), dtype=np.float64)
        length = len(data)

        for i in range(length):
            tmp32[i] = 0.4 * (data[i] - filter_state[0]) + 0.4 * filter_state[1]
            filter_state[1] = filter_state[0]
            filter_state[0] = data[i]
            data_hp[i] = data[i] - tmp32[i]

        return tmp32

    def high_pass(self, data: np.ndarray, filter_state: np.ndarray) -> np.ndarray:
        """High-pass filter to remove DC component."""
        # 2nd order high-pass IIR filter
        # Coefficients from WebRTC
        out = np.zeros(len(data))

        for i in range(len(data)):
            x = data[i]
            # First section
            y1 = 0.99 * filter_state[0] + x - filter_state[1]
            filter_state[1] = filter_state[0]
            filter_state[0] = x

            # Second section
            y2 = 0.98 * filter_state[2] + y1 - filter_state[3]
            filter_state[3] = filter_state[2]
            filter_state[2] = y1

            out[i] = y2

        return out

    def compute_energy(self, data: np.ndarray) -> float:
        """Compute energy of signal."""
        return np.sum(data ** 2)


# ============================================================================
# Main VAD implementation
# ============================================================================

class WebRtcVad:
    """WebRTC Voice Activity Detection."""

    def __init__(self):
        # State
        self.vad = 0
        self.frame_counter = 0
        self.over_hang = 0
        self.num_of_speech = 0

        # GMM model parameters (float version)
        self.noise_means = kNoiseDataMeans.copy()
        self.speech_means = kSpeechDataMeans.copy()
        self.noise_stds = kNoiseDataStds.copy()
        self.speech_stds = kSpeechDataStds.copy()

        # Filter states
        self.filterbank = VADFilterbank()

        # Mode settings
        self.mode = VADMode.QUALITY

        # Age vector and low value vector for median calculation
        self.index_vector = np.zeros(16 * kNumChannels, dtype=np.int32)
        self.low_value_vector = np.zeros(16 * kNumChannels, dtype=np.float64)
        self.mean_value = np.zeros(kNumChannels, dtype=np.float64)

        # Upper and lower state for energy calculation
        self.upper_state = np.zeros(5)
        self.lower_state = np.zeros(5)

        # Initialize
        self._init_core()

    def _init_core(self):
        """Initialize VAD core."""
        self.vad = 0
        self.frame_counter = 0
        self.over_hang = 0
        self.num_of_speech = 0

        # Reset GMM models
        self.noise_means = kNoiseDataMeans.copy()
        self.speech_means = kSpeechDataMeans.copy()
        self.noise_stds = kNoiseDataStds.copy()
        self.speech_stds = kSpeechDataStds.copy()

        # Reset filter states
        self.filterbank = VADFilterbank()

        # Reset median calculation
        self.index_vector[:] = 0
        self.low_value_vector[:] = 0
        self.mean_value[:] = 0

        # Set default mode
        self.set_mode(VADMode.QUALITY)

    def set_mode(self, mode: int) -> bool:
        """Set VAD aggressiveness mode.

        Args:
            mode: 0=Quality, 1=Low bitrate, 2=Aggressive, 3=Very aggressive

        Returns:
            True if successful
        """
        if mode < 0 or mode > 3:
            return False

        self.mode = mode

        # Set thresholds based on mode (using 20ms frame index=1)
        self.over_hang_max_1 = kOverHangMax1[mode][1]
        self.over_hang_max_2 = kOverHangMax2[mode][1]
        self.individual_threshold = kLocalThreshold[mode][1]
        self.total_threshold = kGlobalThreshold[mode][1]

        return True

    def process(self, audio_frame: np.ndarray, sample_rate: int) -> int:
        """Calculate VAD decision for audio frame.

        Args:
            audio_frame: Audio samples (10ms, 20ms, or 30ms frame)
            sample_rate: Sampling frequency (8000, 16000, or 32000 Hz)

        Returns:
            0 = non-active (noise), 1 = active (speech), -1 = error
        """
        frame_length = len(audio_frame)

        # Validate rate and frame length
        if not self._valid_rate_and_frame_length(sample_rate, frame_length):
            return -1

        # Convert to float
        audio = audio_frame.astype(np.float64)

        # High-pass filter
        audio = self.filterbank.high_pass(audio, self.filterbank.hp_filter_state)

        # Downsample to 8kHz if needed
        if sample_rate == 16000:
            audio = self._downsample_16k_to_8k(audio)
        elif sample_rate == 32000:
            audio = self._downsample_32k_to_8k(audio)

        # Now work with 8kHz signal
        frame_length_8k = len(audio)

        # Compute sub-band energies using filterbank
        features = self._compute_features(audio)

        # Total energy
        total_power = np.sum(audio ** 2)

        # GMM probability calculation and VAD decision
        vad_flag = self._gmm_probability(features, total_power, frame_length_8k)

        return vad_flag

    def _valid_rate_and_frame_length(self, rate: int, frame_length: int) -> bool:
        """Check valid rate and frame length combinations."""
        valid_combinations = {
            8000: [80, 160, 240],
            16000: [160, 320, 480],
            32000: [320, 640, 960]
        }

        if rate not in valid_combinations:
            return False

        return frame_length in valid_combinations[rate]

    def _downsample_16k_to_8k(self, audio: np.ndarray) -> np.ndarray:
        """Downsample from 16kHz to 8kHz."""
        length = len(audio)
        out_length = length // 2
        output = np.zeros(out_length)

        # Simple 2:1 downsampling with low-pass filter
        for i in range(out_length):
            output[i] = (audio[2 * i] + audio[2 * i + 1]) / 2.0

        return output

    def _downsample_32k_to_8k(self, audio: np.ndarray) -> np.ndarray:
        """Downsample from 32kHz to 8kHz."""
        length = len(audio)
        out_length = length // 4
        output = np.zeros(out_length)

        # Simple 4:1 downsampling with low-pass filter
        for i in range(out_length):
            output[i] = np.mean(audio[4 * i:4 * i + 4])

        return output

    def _compute_features(self, audio: np.ndarray) -> np.ndarray:
        """Compute features for GMM (log energy in 6 frequency bands)."""
        # Use FFT to compute frequency band energies
        n_fft = 256
        n_bands = kNumChannels

        # Pad audio to n_fft
        if len(audio) < n_fft:
            audio_padded = np.zeros(n_fft)
            audio_padded[:len(audio)] = audio
        else:
            audio_padded = audio[:n_fft]

        # Apply window
        windowed = audio_padded * np.hanning(n_fft)

        # FFT
        spectrum = np.abs(np.fft.rfft(windowed)) ** 2

        # Define frequency band boundaries (in FFT bins)
        # 6 bands covering 0-4kHz at 8kHz sample rate
        band_boundaries = np.linspace(0, len(spectrum), n_bands + 1).astype(int)

        features = np.zeros(n_bands)
        for i in range(n_bands):
            band_energy = np.sum(spectrum[band_boundaries[i]:band_boundaries[i + 1]])
            # Log energy (with floor)
            features[i] = np.log10(band_energy + 1e-10) * 10  # Scale to reasonable range

        return features

    def _gmm_probability(self, features: np.ndarray, total_power: float,
                         frame_length: int) -> int:
        """Calculate GMM probability and make VAD decision."""
        if total_power <= kMinEnergy:
            return 0

        # Get thresholds based on frame length
        if frame_length == 80:
            idx = 0
        elif frame_length == 160:
            idx = 1
        else:
            idx = 2

        overhead1 = self.over_hang_max_1
        overhead2 = self.over_hang_max_2
        individual_test = self.individual_threshold
        total_test = self.total_threshold

        # Calculate log likelihood ratios for each channel
        sum_log_likelihood_ratios = 0.0
        channel_gaussian_probs = []

        for channel in range(kNumChannels):
            h0_test = 0.0
            h1_test = 0.0

            for k in range(kNumGaussians):
                gaussian_idx = channel + k * kNumChannels

                # Probability under H0 (noise)
                prob_n, delta_n = gaussian_probability(
                    features[channel],
                    self.noise_means[gaussian_idx],
                    self.noise_stds[gaussian_idx]
                )
                h0_test += kNoiseDataWeights[gaussian_idx] * prob_n

                # Probability under H1 (speech)
                prob_s, delta_s = gaussian_probability(
                    features[channel],
                    self.speech_means[gaussian_idx],
                    self.speech_stds[gaussian_idx]
                )
                h1_test += kSpeechDataWeights[gaussian_idx] * prob_s

                channel_gaussian_probs.append((delta_n, delta_s, gaussian_idx))

            # Log likelihood ratio for this channel
            if h0_test > 0 and h1_test > 0:
                log_lrt = np.log(h1_test / h0_test)
            else:
                log_lrt = 0.0

            # Weight by spectrum weight
            sum_log_likelihood_ratios += kSpectrumWeight[channel] * log_lrt

        # Global test
        if sum_log_likelihood_ratios > total_test:
            vad_flag = 1
        else:
            # Individual channel tests
            individual_sum = 0
            for channel in range(kNumChannels):
                if features[channel] > individual_test:
                    individual_sum += 1

            if individual_sum > kNumChannels // 2:
                vad_flag = 1
            else:
                vad_flag = 0

        # Hangover logic
        if vad_flag == 1:
            self.num_of_speech += 1
            if self.num_of_speech > kMaxSpeechFrames:
                self.over_hang = overhead2
            else:
                self.over_hang = overhead1

            self.vad = 1
        else:
            if self.over_hang > 0:
                self.over_hang -= 1
                vad_flag = 1  # Still in hangover
            else:
                self.num_of_speech = 0
                self.vad = 0

        # Update GMM models
        self._update_models(features, channel_gaussian_probs)

        return self.vad

    def _update_models(self, features: np.ndarray, gaussian_probs: list):
        """Update GMM model parameters."""
        for channel in range(kNumChannels):
            for k in range(kNumGaussians):
                gaussian_idx = channel + k * kNumChannels

                if gaussian_idx < len(gaussian_probs):
                    delta_n, delta_s, _ = gaussian_probs[gaussian_idx]

                    # Update noise model
                    if self.vad == 0:
                        # Update noise means and stds
                        update_const = kNoiseUpdateConst
                        self.noise_means[gaussian_idx] += update_const * delta_n * 0.01

                        # Clip to valid range
                        self.noise_means[gaussian_idx] = np.clip(
                            self.noise_means[gaussian_idx],
                            kMinimumMean[k],
                            kMaximumNoise[channel]
                        )

                    # Update speech model
                    if self.vad == 1:
                        update_const = kSpeechUpdateConst
                        self.speech_means[gaussian_idx] += update_const * delta_s * 0.01

                        # Clip to valid range
                        self.speech_means[gaussian_idx] = np.clip(
                            self.speech_means[gaussian_idx],
                            kMinimumMean[k],
                            kMaximumSpeech[channel]
                        )

                    # Ensure minimum difference between models
                    diff = self.speech_means[gaussian_idx] - self.noise_means[gaussian_idx]
                    min_diff = kMinimumDifference[channel]
                    if diff < min_diff:
                        # Adjust means to maintain minimum difference
                        mid = (self.speech_means[gaussian_idx] + self.noise_means[gaussian_idx]) / 2
                        self.speech_means[gaussian_idx] = mid + min_diff / 2
                        self.noise_means[gaussian_idx] = mid - min_diff / 2


# ============================================================================
# Convenience wrapper
# ============================================================================

class VAD:
    """Simple VAD wrapper for easy use."""

    def __init__(self, mode: int = 0):
        self.vad = WebRtcVad()
        self.vad.set_mode(mode)

    def is_speech(self, audio: np.ndarray, sample_rate: int) -> bool:
        """Check if audio frame contains speech.

        Args:
            audio: Audio samples (int16 or float)
            sample_rate: Sampling frequency

        Returns:
            True if speech detected
        """
        if audio.dtype != np.float64:
            audio = audio.astype(np.float64)

        result = self.vad.process(audio, sample_rate)
        return result == 1

    def process_stream(self, audio: np.ndarray, sample_rate: int,
                       frame_ms: int = 20) -> np.ndarray:
        """Process audio stream and return VAD decisions.

        Args:
            audio: Full audio signal
            sample_rate: Sampling frequency
            frame_ms: Frame length in milliseconds

        Returns:
            Array of VAD decisions (0 or 1) for each frame
        """
        frame_length = int(sample_rate * frame_ms / 1000)
        n_frames = len(audio) // frame_length

        decisions = np.zeros(n_frames, dtype=np.int32)

        for i in range(n_frames):
            start = i * frame_length
            end = start + frame_length
            frame = audio[start:end]

            if self.is_speech(frame, sample_rate):
                decisions[i] = 1

        return decisions
