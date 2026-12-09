"""
WebRTC Acoustic Echo Cancellation (AEC) - Python Implementation

Based on the WebRTC AEC algorithm from modules/audio_processing/aec/
(stable r5300). Implements the Frequency Domain Adaptive Filter (FDAF)
with partitioned blocks, Non-Linear Processing (NLP), and comfort noise.

Algorithm overview:
  1. Partitioned Block Frequency Domain Adaptive Filter (PBFDAF)
  2. Coherence-based NLP for residual echo suppression
  3. Comfort noise generation
  4. Power spectrum smoothing and noise estimation

Author: Python port of WebRTC AEC
"""

import numpy as np
from collections import deque
from typing import Optional, Tuple
import struct
import wave


# ============================================================================
# Constants (from aec_core.h and aec_core_internal.h)
# ============================================================================

FRAME_LEN = 80          # Frame length (10ms at 8kHz, 5ms at 16kHz)
PART_LEN = 64           # Length of partition
PART_LEN1 = PART_LEN + 1   # Unique FFT coefficients
PART_LEN2 = PART_LEN * 2   # Length of partition * 2

# Number of partitions for normal/extended filter mode
kNormalNumPartitions = 12
kExtendedNumPartitions = 32

# Buffer size (samples) - 1 second of audio at 16 kHz
kBufSizePartitions = 250

# NLP target suppression levels: log{0.001, 0.00001, 0.00000001}
kTargetSupp = [-6.9, -11.5, -18.4]

# Min overdrive for normal/extended filter mode
kExtendedMinOverDrive = [3.0, 6.0, 15.0]
kNormalMinOverDrive = [1.0, 2.0, 5.0]

# Smoothing coefficients [mult-1][2]
kExtendedSmoothingCoefficients = [[0.9, 0.1], [0.92, 0.08]]
kNormalSmoothingCoefficients = [[0.9, 0.1], [0.93, 0.07]]

# Extended filter adaptation parameters
kExtendedMu = 0.4
kExtendedErrorThreshold = 1.0e-6

# Number of partitions forming the NLP's "preferred" bands
kPrefBandSize = 24

# Weight curve for NLP (from Matlab: weightCurve = [0 ; 0.3*sqrt(linspace(0,1,64))' + 0.1])
WebRtcAec_weightCurve = np.array([
    0.0000, 0.1000, 0.1378, 0.1535, 0.1655, 0.1756, 0.1845, 0.1926,
    0.2000, 0.2069, 0.2134, 0.2195, 0.2254, 0.2309, 0.2363, 0.2414,
    0.2464, 0.2512, 0.2558, 0.2604, 0.2648, 0.2690, 0.2732, 0.2773,
    0.2813, 0.2852, 0.2890, 0.2927, 0.2964, 0.3000, 0.3035, 0.3070,
    0.3104, 0.3138, 0.3171, 0.3204, 0.3236, 0.3268, 0.3299, 0.3330,
    0.3360, 0.3390, 0.3420, 0.3449, 0.3478, 0.3507, 0.3535, 0.3563,
    0.3591, 0.3619, 0.3646, 0.3673, 0.3699, 0.3726, 0.3752, 0.3777,
    0.3803, 0.3828, 0.3854, 0.3878, 0.3903, 0.3928, 0.3952, 0.3976,
    0.4000
], dtype=np.float32)

# Overdrive curve (from Matlab: overDriveCurve = [sqrt(linspace(0,1,65))' + 1])
WebRtcAec_overDriveCurve = np.array([
    1.0000, 1.1250, 1.1768, 1.2165, 1.2500, 1.2795, 1.3062, 1.3307,
    1.3536, 1.3750, 1.3953, 1.4146, 1.4330, 1.4507, 1.4677, 1.4841,
    1.5000, 1.5154, 1.5303, 1.5449, 1.5590, 1.5728, 1.5863, 1.5995,
    1.6124, 1.6250, 1.6374, 1.6495, 1.6614, 1.6731, 1.6847, 1.6960,
    1.7071, 1.7181, 1.7289, 1.7395, 1.7500, 1.7603, 1.7706, 1.7806,
    1.7906, 1.8004, 1.8101, 1.8197, 1.8292, 1.8385, 1.8478, 1.8570,
    1.8660, 1.8750, 1.8839, 1.8927, 1.9014, 1.9100, 1.9186, 1.9270,
    1.9354, 1.9437, 1.9520, 1.9601, 1.9682, 1.9763, 1.9843, 1.9922,
    2.0000
], dtype=np.float32)

# Sqrt Hanning window (from Matlab: win = sqrt(hanning(63)); win = [0 ; win(1:32)])
sqrtHanning = np.array([
    0.00000000000000, 0.02454122852291, 0.04906767432742, 0.07356456359967,
    0.09801714032956, 0.12241067519922, 0.14673047445536, 0.17096188876030,
    0.19509032201613, 0.21910124015687, 0.24298017990326, 0.26671275747490,
    0.29028467725446, 0.31368174039889, 0.33688985339222, 0.35989503653499,
    0.38268343236509, 0.40524131400499, 0.42755509343028, 0.44961132965461,
    0.47139673682600, 0.49289819222978, 0.51410274419322, 0.53499761988710,
    0.55557023301960, 0.57580819141785, 0.59569930449243, 0.61523159058063,
    0.63439328416365, 0.65317284295378, 0.67155895484702, 0.68954054473707,
    0.70710678118655, 0.72424708295147, 0.74095112535496, 0.75720884650648,
    0.77301045336274, 0.78834642762661, 0.80320753148064, 0.81758481315158,
    0.83146961230255, 0.84485356524971, 0.85772861000027, 0.87008699110871,
    0.88192126434835, 0.89322430119552, 0.90398929312344, 0.91420975570353,
    0.92387953251129, 0.93299279883474, 0.94154406518302, 0.94952818059304,
    0.95694033573221, 0.96377606579544, 0.97003125319454, 0.97570213003853,
    0.98078528040323, 0.98527764238894, 0.98917650996478, 0.99247953459871,
    0.99518472667220, 0.99729045667869, 0.99879545620517, 0.99969881869620,
    1.00000000000000
], dtype=np.float32)


# ============================================================================
# FFT utilities (using numpy's FFT which is equivalent to Ooura FFT)
# ============================================================================

class FFTProcessor:
    """Handles FFT operations matching WebRTC's Ooura FFT behavior."""

    @staticmethod
    def forward_128(data: np.ndarray) -> np.ndarray:
        """128-point real FFT. Input: 128 floats, Output: 128 floats in
        WebRTC's packed format: [re(0), re(N/2), re(1), im(1), ..., re(N/2-1), im(N/2-1)]
        """
        assert len(data) == PART_LEN2, f"Expected {PART_LEN2} samples, got {len(data)}"
        # Use numpy's real FFT
        spectrum = np.fft.rfft(data.astype(np.float64))
        # Pack into WebRTC format: [re(0), re(N/2), re(1), im(1), ..., re(N/2-1), im(N/2-1)]
        output = np.zeros(PART_LEN2, dtype=np.float32)
        output[0] = spectrum[0].real
        output[1] = spectrum[PART_LEN].real
        for i in range(1, PART_LEN):
            output[2 * i] = spectrum[i].real
            output[2 * i + 1] = spectrum[i].imag
        return output

    @staticmethod
    def inverse_128(data: np.ndarray) -> np.ndarray:
        """128-point inverse real FFT. Input: WebRTC packed format, Output: 128 floats."""
        assert len(data) == PART_LEN2, f"Expected {PART_LEN2} samples, got {len(data)}"
        # Unpack from WebRTC format
        spectrum = np.zeros(PART_LEN1, dtype=np.complex128)
        spectrum[0] = data[0]
        spectrum[PART_LEN] = data[1]
        for i in range(1, PART_LEN):
            spectrum[i] = data[2 * i] + 1j * data[2 * i + 1]
        # Inverse FFT
        output = np.fft.irfft(spectrum, n=PART_LEN2)
        return output.astype(np.float32)

    @staticmethod
    def freq_to_complex(freq_data: np.ndarray) -> Tuple[np.ndarray, np.ndarray]:
        """Convert WebRTC packed format to separate real/imag arrays.
        Input: [re(0), re(N/2), re(1), im(1), ...]
        Output: (re_array[PART_LEN1], im_array[PART_LEN1])
        """
        re = np.zeros(PART_LEN1, dtype=np.float32)
        im = np.zeros(PART_LEN1, dtype=np.float32)
        re[0] = freq_data[0]
        re[PART_LEN] = freq_data[1]
        for i in range(1, PART_LEN):
            re[i] = freq_data[2 * i]
            im[i] = freq_data[2 * i + 1]
        im[0] = 0
        im[PART_LEN] = 0
        return re, im

    @staticmethod
    def complex_to_freq(re: np.ndarray, im: np.ndarray) -> np.ndarray:
        """Convert separate real/imag arrays to WebRTC packed format."""
        freq = np.zeros(PART_LEN2, dtype=np.float32)
        freq[0] = re[0]
        freq[1] = re[PART_LEN]
        for i in range(1, PART_LEN):
            freq[2 * i] = re[i]
            freq[2 * i + 1] = im[i]
        return freq


# ============================================================================
# Ring Buffer (simplified version of WebRTC's ring_buffer)
# ============================================================================

class RingBuffer:
    """Simple ring buffer for audio data."""

    def __init__(self, length: int, element_size: int):
        self.length = length
        self.element_size = element_size
        self.buffer = np.zeros(length * element_size, dtype=np.float32)
        self.read_pos = 0
        self.write_pos = 0
        self.available_read = 0

    def write(self, data: np.ndarray, num_elements: int) -> int:
        """Write data to buffer. Returns number of elements written."""
        data_flat = data.flatten()
        for i in range(num_elements):
            idx = (self.write_pos + i) % self.length
            start = idx * self.element_size
            end = start + self.element_size
            self.buffer[start:end] = data_flat[i * self.element_size:(i + 1) * self.element_size]
        self.write_pos = (self.write_pos + num_elements) % self.length
        self.available_read += num_elements
        return num_elements

    def read(self, num_elements: int) -> np.ndarray:
        """Read data from buffer. Returns array of element_size * num_elements."""
        result = np.zeros(num_elements * self.element_size, dtype=np.float32)
        for i in range(num_elements):
            idx = (self.read_pos + i) % self.length
            start = idx * self.element_size
            end = start + self.element_size
            result[i * self.element_size:(i + 1) * self.element_size] = self.buffer[start:end]
        self.read_pos = (self.read_pos + num_elements) % self.length
        self.available_read -= num_elements
        return result

    def move_read_ptr(self, elements: int) -> int:
        """Move read pointer. Positive = forward, negative = backward."""
        if elements > 0:
            moved = min(elements, self.available_read)
        else:
            moved = max(elements, -(self.length - self.available_read))
        self.read_pos = (self.read_pos + moved) % self.length
        self.available_read -= moved
        return moved


# ============================================================================
# Power Level tracking (for metrics)
# ============================================================================

class PowerLevel:
    """Tracks power levels for metrics."""

    def __init__(self):
        self.sfrsum = 0.0
        self.sfrcounter = 0
        self.framelevel = 0.0
        self.frsum = 0.0
        self.frcounter = 0
        self.minlevel = 1e17
        self.averagelevel = 0.0


# ============================================================================
# Main AEC Core implementation
# ============================================================================

class WebRtcAecCore:
    """WebRTC AEC Core - implements the frequency domain adaptive filter."""

    def __init__(self, samp_freq: int = 16000, extended_filter: bool = False):
        self.sampFreq = samp_freq
        self.extended_filter_enabled = extended_filter
        self.num_partitions = kExtendedNumPartitions if extended_filter else kNormalNumPartitions

        # Sampling frequency multiplier
        if samp_freq == 32000:
            self.mult = 2
        else:
            self.mult = samp_freq // 8000

        # Adaptive filter parameters
        if samp_freq == 8000:
            self.normal_mu = 0.6
            self.normal_error_threshold = 2e-6
        else:
            self.normal_mu = 0.5
            self.normal_error_threshold = 1.5e-6

        # NLP mode (0=conservative, 1=moderate, 2=aggressive)
        self.nlp_mode = 1

        # Buffers
        self.nearFrBuf = RingBuffer(FRAME_LEN + PART_LEN, 1)  # Near-end frame buffer
        self.outFrBuf = RingBuffer(FRAME_LEN + PART_LEN, 1)   # Output frame buffer

        # Far-end buffers (frequency domain partitions)
        self.far_buf = RingBuffer(kBufSizePartitions, 2 * PART_LEN1)  # xf buffer
        self.far_buf_windowed = RingBuffer(kBufSizePartitions, 2 * PART_LEN1)  # xfw buffer

        # Time domain buffers
        self.dBuf = np.zeros(PART_LEN2, dtype=np.float32)  # nearend (old + new)
        self.eBuf = np.zeros(PART_LEN2, dtype=np.float32)  # error (old + new)

        # Power estimates
        self.xPow = np.zeros(PART_LEN1, dtype=np.float32)  # far-end power
        self.dPow = np.zeros(PART_LEN1, dtype=np.float32)  # nearend power
        self.dMinPow = np.full(PART_LEN1, 1.0e6, dtype=np.float32)  # min power
        self.dInitMinPow = np.zeros(PART_LEN1, dtype=np.float32)  # initial min power
        self.noisePow = self.dInitMinPow
        self.noiseEstCtr = 0

        # Adaptive filter coefficients (frequency domain)
        self.xfBuf = np.zeros((2, kExtendedNumPartitions * PART_LEN1), dtype=np.float32)
        self.wfBuf = np.zeros((2, kExtendedNumPartitions * PART_LEN1), dtype=np.float32)

        # Cross-PSD
        self.sde = np.zeros((PART_LEN1, 2), dtype=np.float32)  # near-error
        self.sxd = np.zeros((PART_LEN1, 2), dtype=np.float32)  # far-near

        # Windowed far-end FFT buffer
        self.xfwBuf = np.zeros((kExtendedNumPartitions, 2, PART_LEN1), dtype=np.float32)

        # Smoothed PSD
        self.sx = np.ones(PART_LEN1, dtype=np.float32)  # far PSD
        self.sd = np.ones(PART_LEN1, dtype=np.float32)  # near PSD
        self.se = np.zeros(PART_LEN1, dtype=np.float32)  # error PSD

        # NLP state
        self.hNs = np.zeros(PART_LEN1, dtype=np.float32)
        self.hNlFbMin = 1.0
        self.hNlFbLocalMin = 1.0
        self.hNlXdAvgMin = 1.0
        self.hNlNewMin = 0
        self.hNlMinCtr = 0
        self.overDrive = 2.0
        self.overDriveSm = 2.0

        # Output buffer for overlap-add
        self.outBuf = np.zeros(PART_LEN, dtype=np.float32)

        # State
        self.xfBufBlockPos = 0
        self.delayIdx = 0
        self.stNearState = 0
        self.echoState = 0
        self.divergeState = 0
        self.knownDelay = 0
        self.system_delay = 0
        self.delayEstCtr = 0

        # Random seed for comfort noise
        self.seed = 777

        # FFT processor
        self.fft = FFTProcessor()

        # Metrics
        self.metricsMode = 0
        self.farlevel = PowerLevel()
        self.nearlevel = PowerLevel()
        self.linoutlevel = PowerLevel()
        self.nlpoutlevel = PowerLevel()

    def init(self):
        """Initialize the AEC core."""
        # Initialize buffers
        self.nearFrBuf = RingBuffer(FRAME_LEN + PART_LEN, 1)
        self.outFrBuf = RingBuffer(FRAME_LEN + PART_LEN, 1)
        self.far_buf = RingBuffer(kBufSizePartitions, 2 * PART_LEN1)
        self.far_buf_windowed = RingBuffer(kBufSizePartitions, 2 * PART_LEN1)

        # Reset state
        self.system_delay = 0
        self.xfBufBlockPos = 0
        self.knownDelay = 0

        # Initialize buffers
        self.dBuf[:] = 0
        self.eBuf[:] = 0
        self.xPow[:] = 0
        self.dPow[:] = 0
        self.dInitMinPow[:] = 0
        self.dMinPow[:] = 1.0e6
        self.noisePow = self.dInitMinPow
        self.noiseEstCtr = 0

        self.xfBuf[:] = 0
        self.wfBuf[:] = 0
        self.sde[:] = 0
        self.sxd[:] = 0
        self.xfwBuf[:] = 0
        self.se[:] = 0

        self.sd[:] = 1
        self.sx[:] = 1

        self.hNs[:] = 0
        self.outBuf[:] = 0

        self.hNlFbMin = 1
        self.hNlFbLocalMin = 1
        self.hNlXdAvgMin = 1
        self.hNlNewMin = 0
        self.hNlMinCtr = 0
        self.overDrive = 2
        self.overDriveSm = 2

        self.delayIdx = 0
        self.stNearState = 0
        self.echoState = 0
        self.divergeState = 0

        self.seed = 777
        self.delayEstCtr = 0

    def buffer_farend_partition(self, farend: np.ndarray):
        """Buffer one partition of far-end data in frequency domain.

        Args:
            farend: Time-domain far-end samples (PART_LEN2 = 128 samples)
        """
        # Check if buffer is full
        if self.far_buf.available_read >= kBufSizePartitions:
            self.move_far_read_ptr(1)

        # Convert to frequency domain without windowing
        fft_data = farend.copy()
        xf = self._time_to_frequency(fft_data, window=0)
        self.far_buf.write(xf.flatten(), 1)

        # Convert to frequency domain with windowing
        fft_data = farend.copy()
        xf_windowed = self._time_to_frequency(fft_data, window=1)
        self.far_buf_windowed.write(xf_windowed.flatten(), 1)

    def move_far_read_ptr(self, elements: int) -> int:
        """Move the far-end buffer read pointer."""
        moved = self.far_buf_windowed.move_read_ptr(elements)
        self.far_buf.move_read_ptr(elements)
        self.system_delay -= moved * PART_LEN
        return moved

    def process_frame(self, nearend: np.ndarray, known_delay: int) -> np.ndarray:
        """Process one frame of nearend audio.

        Args:
            nearend: Nearend samples (FRAME_LEN = 80 samples)
            known_delay: Known delay in samples

        Returns:
            Output samples (FRAME_LEN = 80 samples)
        """
        # Buffer the nearend frame
        self.nearFrBuf.write(nearend.astype(np.float32), FRAME_LEN)

        # Compensate for delay change
        move_elements = (self.knownDelay - known_delay - 32) // PART_LEN
        self.far_buf_windowed.move_read_ptr(move_elements)
        moved = self.far_buf.move_read_ptr(move_elements)
        self.knownDelay -= moved * PART_LEN

        # Process as many blocks as possible
        while self.nearFrBuf.available_read >= PART_LEN:
            self._process_block()

        # Update system delay
        self.system_delay -= FRAME_LEN

        # Get output
        out_elements = self.outFrBuf.available_read
        if out_elements < FRAME_LEN:
            self.outFrBuf.move_read_ptr(out_elements - FRAME_LEN)

        output = self.outFrBuf.read(FRAME_LEN)
        return output.astype(np.int16)

    def _process_block(self):
        """Process one block (PART_LEN samples) of audio."""
        # Read nearend block
        nearend_block = self.nearFrBuf.read(PART_LEN).astype(np.float32)

        # Concatenate old and new nearend
        d = np.zeros(PART_LEN, dtype=np.float32)
        d[:] = nearend_block
        self.dBuf[PART_LEN:] = d

        # Read far-end from buffer
        if self.far_buf.available_read <= 0:
            return
        xf_data = self.far_buf.read(1)
        xf_re, xf_im = self.fft.freq_to_complex(xf_data)

        # Near FFT
        fft_data = self.dBuf.copy()
        df_re, df_im = self._time_to_frequency_complex(fft_data, window=0)

        # Power smoothing
        gPow = [0.9, 0.1]
        far_spectrum = xf_re**2 + xf_im**2
        self.xPow = gPow[0] * self.xPow + gPow[1] * self.num_partitions * far_spectrum

        near_spectrum = df_re**2 + df_im**2
        self.dPow = gPow[0] * self.dPow + gPow[1] * near_spectrum

        # Noise estimation
        noiseInitBlocks = 500 * self.mult
        step = 0.1
        ramp = 1.0002
        gInitNoise = [0.999, 0.001]

        if self.noiseEstCtr > 50:
            for i in range(PART_LEN1):
                if self.dPow[i] < self.dMinPow[i]:
                    self.dMinPow[i] = (self.dPow[i] + step * (self.dMinPow[i] - self.dPow[i])) * ramp
                else:
                    self.dMinPow[i] *= ramp

        if self.noiseEstCtr < noiseInitBlocks:
            self.noiseEstCtr += 1
            for i in range(PART_LEN1):
                if self.dMinPow[i] > self.dInitMinPow[i]:
                    self.dInitMinPow[i] = gInitNoise[0] * self.dInitMinPow[i] + gInitNoise[1] * self.dMinPow[i]
                else:
                    self.dInitMinPow[i] = self.dMinPow[i]
            self.noisePow = self.dInitMinPow
        else:
            self.noisePow = self.dMinPow

        # Update xfBuf block position
        self.xfBufBlockPos -= 1
        if self.xfBufBlockPos == -1:
            self.xfBufBlockPos = self.num_partitions - 1

        # Buffer xf
        pos = self.xfBufBlockPos * PART_LEN1
        self.xfBuf[0, pos:pos + PART_LEN1] = xf_re
        self.xfBuf[1, pos:pos + PART_LEN1] = xf_im

        # Filter far
        yf_re = np.zeros(PART_LEN1, dtype=np.float32)
        yf_im = np.zeros(PART_LEN1, dtype=np.float32)
        self._filter_far(yf_re, yf_im)

        # Inverse FFT to get echo estimate
        y = self._freq_to_time(yf_re, yf_im)

        # Error signal
        e = d - y[PART_LEN:]  # Use second half (new samples)

        # Error FFT
        self.eBuf[PART_LEN:] = e
        ef_re, ef_im = self._error_fft(e)

        # Scale error signal
        self._scale_error_signal(ef_re, ef_im)

        # Filter adaptation
        self._filter_adaptation(ef_re, ef_im)

        # Non-linear processing
        output = self._non_linear_processing()

        # Store output
        self.outFrBuf.write(output, PART_LEN)

    def _time_to_frequency(self, time_data: np.ndarray, window: int) -> np.ndarray:
        """Convert time domain to frequency domain (WebRTC packed format)."""
        if window:
            # Apply sqrt-hanning window: first half uses win[0:64], second half uses win[64:0:-1]
            windowed = np.zeros(PART_LEN2, dtype=np.float32)
            windowed[:PART_LEN] = time_data[:PART_LEN] * sqrtHanning[:PART_LEN]
            windowed[PART_LEN:] = time_data[PART_LEN:] * sqrtHanning[PART_LEN:0:-1]
            time_data = windowed

        spectrum = np.fft.rfft(time_data.astype(np.float64))
        freq_data = np.zeros((2, PART_LEN1), dtype=np.float32)
        freq_data[0, 0] = spectrum[0].real
        freq_data[0, PART_LEN] = spectrum[PART_LEN].real
        for i in range(1, PART_LEN):
            freq_data[0, i] = spectrum[i].real
            freq_data[1, i] = spectrum[i].imag
        return freq_data

    def _time_to_frequency_complex(self, time_data: np.ndarray, window: int) -> Tuple[np.ndarray, np.ndarray]:
        """Convert time domain to frequency domain, returning separate re/im."""
        if window:
            # Apply sqrt-hanning window
            windowed = np.zeros(PART_LEN2, dtype=np.float32)
            windowed[:PART_LEN] = time_data[:PART_LEN] * sqrtHanning[:PART_LEN]
            windowed[PART_LEN:] = time_data[PART_LEN:] * sqrtHanning[PART_LEN:0:-1]
            time_data = windowed

        spectrum = np.fft.rfft(time_data.astype(np.float64))
        re = np.zeros(PART_LEN1, dtype=np.float32)
        im = np.zeros(PART_LEN1, dtype=np.float32)
        re[0] = spectrum[0].real
        re[PART_LEN] = spectrum[PART_LEN].real
        for i in range(1, PART_LEN):
            re[i] = spectrum[i].real
            im[i] = spectrum[i].imag
        return re, im

    def _freq_to_time(self, re: np.ndarray, im: np.ndarray) -> np.ndarray:
        """Convert frequency domain to time domain."""
        spectrum = np.zeros(PART_LEN1, dtype=np.complex128)
        spectrum[0] = re[0]
        spectrum[PART_LEN] = re[PART_LEN]
        for i in range(1, PART_LEN):
            spectrum[i] = re[i] + 1j * im[i]
        return np.fft.irfft(spectrum, n=PART_LEN2).astype(np.float32)

    def _error_fft(self, e: np.ndarray) -> Tuple[np.ndarray, np.ndarray]:
        """FFT of error signal."""
        fft_data = np.zeros(PART_LEN2, dtype=np.float32)
        fft_data[PART_LEN:] = e
        spectrum = np.fft.rfft(fft_data.astype(np.float64))

        re = np.zeros(PART_LEN1, dtype=np.float32)
        im = np.zeros(PART_LEN1, dtype=np.float32)
        re[0] = spectrum[0].real
        re[PART_LEN] = spectrum[PART_LEN].real
        for i in range(1, PART_LEN):
            re[i] = spectrum[i].real
            im[i] = spectrum[i].imag
        return re, im

    def _filter_far(self, yf_re: np.ndarray, yf_im: np.ndarray):
        """Apply adaptive filter to far-end signal."""
        for i in range(self.num_partitions):
            xPos = (i + self.xfBufBlockPos) * PART_LEN1
            pos = i * PART_LEN1

            # Check for wrap
            if i + self.xfBufBlockPos >= self.num_partitions:
                xPos -= self.num_partitions * PART_LEN1

            # Complex multiplication: yf += xf * wf
            xf_re = self.xfBuf[0, xPos:xPos + PART_LEN1]
            xf_im = self.xfBuf[1, xPos:xPos + PART_LEN1]
            wf_re = self.wfBuf[0, pos:pos + PART_LEN1]
            wf_im = self.wfBuf[1, pos:pos + PART_LEN1]

            yf_re += xf_re * wf_re - xf_im * wf_im
            yf_im += xf_re * wf_im + xf_im * wf_re

    def _scale_error_signal(self, ef_re: np.ndarray, ef_im: np.ndarray):
        """Scale error signal inversely with far power."""
        mu = kExtendedMu if self.extended_filter_enabled else self.normal_mu
        error_threshold = (kExtendedErrorThreshold if self.extended_filter_enabled
                          else self.normal_error_threshold)

        for i in range(PART_LEN1):
            ef_re[i] /= (self.xPow[i] + 1e-10)
            ef_im[i] /= (self.xPow[i] + 1e-10)

            abs_ef = np.sqrt(ef_re[i]**2 + ef_im[i]**2)
            if abs_ef > error_threshold:
                scale = error_threshold / (abs_ef + 1e-10)
                ef_re[i] *= scale
                ef_im[i] *= scale

            ef_re[i] *= mu
            ef_im[i] *= mu

    def _filter_adaptation(self, ef_re: np.ndarray, ef_im: np.ndarray):
        """Update adaptive filter coefficients."""
        for i in range(self.num_partitions):
            xPos = (i + self.xfBufBlockPos) * PART_LEN1
            pos = i * PART_LEN1

            if i + self.xfBufBlockPos >= self.num_partitions:
                xPos -= self.num_partitions * PART_LEN1

            # Compute gradient: xf* * ef (conjugate multiply)
            xf_re = self.xfBuf[0, xPos:xPos + PART_LEN1]
            xf_im = self.xfBuf[1, xPos:xPos + PART_LEN1]

            # Conjugate: xf* = xf_re - j*xf_im
            grad_re = xf_re * ef_re + xf_im * ef_im
            grad_im = xf_re * ef_im - xf_im * ef_re

            # Convert to time domain, zero second half, convert back
            fft_data = np.zeros(PART_LEN2, dtype=np.float32)
            fft_data[0] = grad_re[0]
            fft_data[1] = grad_re[PART_LEN]
            for j in range(1, PART_LEN):
                fft_data[2 * j] = grad_re[j]
                fft_data[2 * j + 1] = grad_im[j]

            # Inverse FFT
            time_data = self.fft.inverse_128(fft_data)

            # Zero second half
            time_data[PART_LEN:] = 0

            # Scale
            scale = 2.0 / PART_LEN2
            time_data[:PART_LEN] *= scale

            # Forward FFT
            fft_data = self.fft.forward_128(time_data)

            # Update filter
            self.wfBuf[0, pos] += fft_data[0]
            self.wfBuf[0, pos + PART_LEN] += fft_data[1]
            for j in range(1, PART_LEN):
                self.wfBuf[0, pos + j] += fft_data[2 * j]
                self.wfBuf[1, pos + j] += fft_data[2 * j + 1]

    def _non_linear_processing(self) -> np.ndarray:
        """Non-linear processing for residual echo suppression."""
        # Windowed near FFT
        fft_data = np.zeros(PART_LEN2, dtype=np.float32)
        for i in range(PART_LEN):
            fft_data[i] = self.dBuf[i] * sqrtHanning[i]
            fft_data[PART_LEN + i] = self.dBuf[PART_LEN + i] * sqrtHanning[PART_LEN - i]

        dfw_re, dfw_im = self._fft_packed_to_complex(fft_data)

        # Windowed error FFT
        fft_data = np.zeros(PART_LEN2, dtype=np.float32)
        for i in range(PART_LEN):
            fft_data[i] = self.eBuf[i] * sqrtHanning[i]
            fft_data[PART_LEN + i] = self.eBuf[PART_LEN + i] * sqrtHanning[PART_LEN - i]

        efw_re, efw_im = self._fft_packed_to_complex(fft_data)

        # Read windowed far-end
        if self.far_buf_windowed.available_read <= 0:
            return np.zeros(PART_LEN, dtype=np.int16)

        xfw_data = self.far_buf_windowed.read(1)
        xfw_re, xfw_im = self.fft.freq_to_complex(xfw_data)

        # Buffer far
        self.xfwBuf[0] = xfw_re
        self.xfwBuf[1] = xfw_im

        # Use delayed far
        xfw_re_delayed = self.xfwBuf[self.delayIdx, 0] if self.xfwBuf.ndim == 3 else xfw_re
        xfw_im_delayed = self.xfwBuf[self.delayIdx, 1] if self.xfwBuf.ndim == 3 else xfw_im

        # Smoothed PSD
        ptrGCoh = (kExtendedSmoothingCoefficients if self.extended_filter_enabled
                   else kNormalSmoothingCoefficients)[self.mult - 1]

        for i in range(PART_LEN1):
            self.sd[i] = ptrGCoh[0] * self.sd[i] + ptrGCoh[1] * (dfw_re[i]**2 + dfw_im[i]**2)
            self.se[i] = ptrGCoh[0] * self.se[i] + ptrGCoh[1] * (efw_re[i]**2 + efw_im[i]**2)
            self.sx[i] = ptrGCoh[0] * self.sx[i] + ptrGCoh[1] * max(xfw_re[i]**2 + xfw_im[i]**2, 15)

            self.sde[i, 0] = ptrGCoh[0] * self.sde[i, 0] + ptrGCoh[1] * (dfw_re[i] * efw_re[i] + dfw_im[i] * efw_im[i])
            self.sde[i, 1] = ptrGCoh[0] * self.sde[i, 1] + ptrGCoh[1] * (dfw_re[i] * efw_im[i] - dfw_im[i] * efw_re[i])

            self.sxd[i, 0] = ptrGCoh[0] * self.sxd[i, 0] + ptrGCoh[1] * (dfw_re[i] * xfw_re[i] + dfw_im[i] * xfw_im[i])
            self.sxd[i, 1] = ptrGCoh[0] * self.sxd[i, 1] + ptrGCoh[1] * (dfw_re[i] * xfw_im[i] - dfw_im[i] * xfw_re[i])

        # Compute coherence
        cohde = np.zeros(PART_LEN1, dtype=np.float32)
        cohxd = np.zeros(PART_LEN1, dtype=np.float32)

        for i in range(PART_LEN1):
            cohde[i] = (self.sde[i, 0]**2 + self.sde[i, 1]**2) / (self.sd[i] * self.se[i] + 1e-10)
            cohxd[i] = (self.sxd[i, 0]**2 + self.sxd[i, 1]**2) / (self.sx[i] * self.sd[i] + 1e-10)

        # NLP gain computation
        minPrefBand = 4 // self.mult
        prefBandSize = kPrefBandSize // self.mult

        hNlXdAvg = np.mean(cohxd[minPrefBand:minPrefBand + prefBandSize])
        hNlXdAvg = 1 - hNlXdAvg

        hNlDeAvg = np.mean(cohde[minPrefBand:minPrefBand + prefBandSize])

        # State detection
        if hNlXdAvg < 0.75 and hNlXdAvg < self.hNlXdAvgMin:
            self.hNlXdAvgMin = hNlXdAvg

        if hNlDeAvg > 0.98 and hNlXdAvg > 0.9:
            self.stNearState = 1
        elif hNlDeAvg < 0.95 or hNlXdAvg < 0.8:
            self.stNearState = 0

        # Compute hNl
        hNl = np.zeros(PART_LEN1, dtype=np.float32)
        hNlFb = 0
        hNlFbLow = 0

        min_overdrive = (kExtendedMinOverDrive if self.extended_filter_enabled
                        else kNormalMinOverDrive)

        if self.hNlXdAvgMin == 1:
            self.echoState = 0
            self.overDrive = min_overdrive[self.nlp_mode]

            if self.stNearState == 1:
                hNl[:] = cohde
                hNlFb = hNlDeAvg
                hNlFbLow = hNlDeAvg
            else:
                hNl[:] = 1 - cohxd
                hNlFb = hNlXdAvg
                hNlFbLow = hNlXdAvg
        else:
            if self.stNearState == 1:
                self.echoState = 0
                hNl[:] = cohde
                hNlFb = hNlDeAvg
                hNlFbLow = hNlDeAvg
            else:
                self.echoState = 1
                hNl[:] = np.minimum(cohde, 1 - cohxd)

                # Order statistic from preferred bands
                hNlPref = hNl[minPrefBand:minPrefBand + prefBandSize].copy()
                hNlPref.sort()
                idx = int(np.floor(0.75 * (prefBandSize - 1)))
                hNlFb = hNlPref[idx]
                idx_low = int(np.floor(0.5 * (prefBandSize - 1)))
                hNlFbLow = hNlPref[idx_low]

        # Track filter minimum
        if hNlFbLow < 0.6 and hNlFbLow < self.hNlFbLocalMin:
            self.hNlFbLocalMin = hNlFbLow
            self.hNlFbMin = hNlFbLow
            self.hNlNewMin = 1
            self.hNlMinCtr = 0

        self.hNlFbLocalMin = min(self.hNlFbLocalMin + 0.0008 / self.mult, 1)
        self.hNlXdAvgMin = min(self.hNlXdAvgMin + 0.0006 / self.mult, 1)

        if self.hNlNewMin == 1:
            self.hNlMinCtr += 1
        if self.hNlMinCtr == 2:
            self.hNlNewMin = 0
            self.hNlMinCtr = 0
            self.overDrive = max(kTargetSupp[self.nlp_mode] / (np.log(self.hNlFbMin + 1e-10) + 1e-10),
                                min_overdrive[self.nlp_mode])

        # Smooth overdrive
        if self.overDrive < self.overDriveSm:
            self.overDriveSm = 0.99 * self.overDriveSm + 0.01 * self.overDrive
        else:
            self.overDriveSm = 0.9 * self.overDriveSm + 0.1 * self.overDrive

        # Overdrive and suppress
        hNl = self._overdrive_and_suppress(hNl, hNlFb, efw_re, efw_im)

        # Add comfort noise
        self._comfort_noise(efw_re, efw_im, hNl)

        # Inverse error FFT
        fft_data = np.zeros(PART_LEN2, dtype=np.float32)
        fft_data[0] = efw_re[0]
        fft_data[1] = efw_re[PART_LEN]
        for i in range(1, PART_LEN):
            fft_data[2 * i] = efw_re[i]
            fft_data[2 * i + 1] = -efw_im[i]  # Sign change for Ooura FFT

        time_data = self.fft.inverse_128(fft_data)

        # Overlap-add
        scale = 2.0 / PART_LEN2
        output = np.zeros(PART_LEN, dtype=np.int16)

        for i in range(PART_LEN):
            time_data[i] *= scale
            time_data[i] = time_data[i] * sqrtHanning[i] + self.outBuf[i]

            # Saturation
            output[i] = int(np.clip(time_data[i], -32768, 32767))

            time_data[PART_LEN + i] *= scale
            self.outBuf[i] = time_data[PART_LEN + i] * sqrtHanning[PART_LEN - i]

        # Update buffers
        self.dBuf[:PART_LEN] = self.dBuf[PART_LEN:]
        self.eBuf[:PART_LEN] = self.eBuf[PART_LEN:]

        return output

    def _fft_packed_to_complex(self, fft_data: np.ndarray) -> Tuple[np.ndarray, np.ndarray]:
        """Convert packed FFT data to complex re/im arrays."""
        spectrum = np.fft.rfft(fft_data.astype(np.float64))
        re = np.zeros(PART_LEN1, dtype=np.float32)
        im = np.zeros(PART_LEN1, dtype=np.float32)
        re[0] = spectrum[0].real
        re[PART_LEN] = spectrum[PART_LEN].real
        for i in range(1, PART_LEN):
            re[i] = spectrum[i].real
            im[i] = spectrum[i].imag
        return re, im

    def _overdrive_and_suppress(self, hNl: np.ndarray, hNlFb: float,
                                efw_re: np.ndarray, efw_im: np.ndarray) -> np.ndarray:
        """Apply overdrive and suppression to error signal."""
        for i in range(PART_LEN1):
            # Weight subbands
            if hNl[i] > hNlFb:
                hNl[i] = WebRtcAec_weightCurve[i] * hNlFb + (1 - WebRtcAec_weightCurve[i]) * hNl[i]

            hNl[i] = hNl[i] ** (self.overDriveSm * WebRtcAec_overDriveCurve[i])

            # Suppress error signal
            efw_re[i] *= hNl[i]
            efw_im[i] *= hNl[i]
            efw_im[i] *= -1  # Ooura FFT sign correction

        return hNl

    def _comfort_noise(self, efw_re: np.ndarray, efw_im: np.ndarray, lambda_: np.ndarray):
        """Add comfort noise to suppressed signal."""
        # Generate uniform random array
        rand = np.zeros(PART_LEN, dtype=np.float32)
        for i in range(PART_LEN):
            self.seed = (self.seed * 1103515245 + 12345) & 0x7fffffff
            rand[i] = (self.seed & 0xffff) / 32768.0

        # Generate noise
        u_re = np.zeros(PART_LEN1, dtype=np.float32)
        u_im = np.zeros(PART_LEN1, dtype=np.float32)

        pi2 = 6.28318530717959
        for i in range(1, PART_LEN1):
            tmp = pi2 * rand[i - 1]
            noise = np.sqrt(self.noisePow[i])
            u_re[i] = noise * np.cos(tmp)
            u_im[i] = -noise * np.sin(tmp)

        # Add comfort noise
        for i in range(PART_LEN1):
            tmp = np.sqrt(max(1 - lambda_[i] * lambda_[i], 0))
            efw_re[i] += tmp * u_re[i]
            efw_im[i] += tmp * u_im[i]


# ============================================================================
# High-level AEC wrapper (matching WebRTC's echo_cancellation.c API)
# ============================================================================

class WebRtcAec:
    """WebRTC AEC - High-level wrapper matching the C API."""

    def __init__(self, samp_freq: int = 16000, sc_samp_freq: Optional[int] = None):
        if samp_freq not in [8000, 16000, 32000]:
            raise ValueError(f"Unsupported sample rate: {samp_freq}")

        self.sampFreq = samp_freq
        self.scSampFreq = sc_samp_freq or samp_freq
        self.splitSampFreq = 16000 if samp_freq == 32000 else samp_freq

        # Create AEC core
        self.aec = WebRtcAecCore(samp_freq)

        # Far-end pre-buffer
        self.far_pre_buf = RingBuffer(PART_LEN2 + 400, 1)  # + resampler buffer size

        # State
        self.initFlag = False
        self.startup_phase = True
        self.msInSndCardBuf = 0
        self.knownDelay = 0
        self.farend_started = False

        # Initialize
        self.init()

    def init(self):
        """Initialize the AEC."""
        self.aec.init()
        self.far_pre_buf = RingBuffer(PART_LEN2 + 400, 1)
        self.far_pre_buf.move_read_ptr(-PART_LEN)  # Start overlap

        self.initFlag = True
        self.startup_phase = True
        self.knownDelay = 0
        self.msInSndCardBuf = 0

    def set_config(self, nlp_mode: int = 1, skew_mode: bool = False,
                   metrics_mode: bool = False, delay_logging: bool = False):
        """Set AEC configuration."""
        self.aec.nlp_mode = nlp_mode

    def buffer_farend(self, farend: np.ndarray):
        """Buffer far-end data.

        Args:
            farend: Far-end samples (80 or 160 samples)
        """
        if not self.initFlag:
            raise RuntimeError("AEC not initialized")

        nr_samples = len(farend)
        if nr_samples not in [80, 160]:
            raise ValueError(f"Invalid number of samples: {nr_samples}")

        self.farend_started = True

        # Update system delay
        self.aec.system_delay += nr_samples

        # Convert to float and write to pre-buffer
        farend_float = farend.astype(np.float32)
        self.far_pre_buf.write(farend_float, nr_samples)

        # Transform to frequency domain when we have enough data
        while self.far_pre_buf.available_read >= PART_LEN2:
            data = self.far_pre_buf.read(PART_LEN2)
            self.aec.buffer_farend_partition(data)

            # Rewind for overlap
            self.far_pre_buf.move_read_ptr(-PART_LEN)

    def process(self, nearend: np.ndarray, ms_in_snd_card_buf: int = 50) -> np.ndarray:
        """Process nearend audio.

        Args:
            nearend: Nearend samples (80 or 160 samples)
            ms_in_snd_card_buf: Delay estimate in milliseconds

        Returns:
            Processed output samples
        """
        if not self.initFlag:
            raise RuntimeError("AEC not initialized")

        nr_samples = len(nearend)
        if nr_samples not in [80, 160]:
            raise ValueError(f"Invalid number of samples: {nr_samples}")

        # Clamp delay
        if ms_in_snd_card_buf < 0:
            ms_in_snd_card_buf = 0
        elif ms_in_snd_card_buf > 500:
            ms_in_snd_card_buf = 500

        # Convert ms to samples
        self.msInSndCardBuf = ms_in_snd_card_buf
        known_delay = int(ms_in_snd_card_buf * self.splitSampFreq / 1000)

        # Process
        output = self.aec.process_frame(nearend, known_delay)

        return output


# ============================================================================
# WAV file processing utilities
# ============================================================================

def read_wav(filename: str) -> Tuple[np.ndarray, int, int]:
    """Read a WAV file and return audio data.

    Returns:
        (audio_data, sample_rate, n_channels)
        audio_data shape: (n_samples, n_channels) for stereo, (n_samples,) for mono
    """
    with wave.open(filename, 'rb') as wf:
        n_channels = wf.getnchannels()
        sampwidth = wf.getsampwidth()
        framerate = wf.getframerate()
        n_frames = wf.getnframes()

        raw = wf.readframes(n_frames)

        if sampwidth == 2:
            audio = np.frombuffer(raw, dtype=np.int16)
        elif sampwidth == 4:
            audio = np.frombuffer(raw, dtype=np.int32)
        else:
            raise ValueError(f"Unsupported sample width: {sampwidth}")

        if n_channels > 1:
            audio = audio.reshape(-1, n_channels)
        else:
            audio = audio.reshape(-1)

        return audio, framerate, n_channels


def write_wav(filename: str, audio: np.ndarray, sample_rate: int):
    """Write audio data to a WAV file."""
    if audio.ndim == 1:
        n_channels = 1
        audio_flat = audio
    else:
        n_channels = audio.shape[1]
        audio_flat = audio.flatten()

    with wave.open(filename, 'wb') as wf:
        wf.setnchannels(n_channels)
        wf.setsampwidth(2)  # 16-bit
        wf.setframerate(sample_rate)
        wf.writeframes(audio_flat.astype(np.int16).tobytes())


# ============================================================================
# Main processing function
# ============================================================================

def process_file(input_path: str, output_path: str, nlp_mode: int = 1,
                 extended_filter: bool = False, ms_delay: int = 50):
    """Process a stereo WAV file with AEC.

    Args:
        input_path: Input WAV file (stereo: ch0=mic, ch1=reference)
        output_path: Output WAV file (mono: processed audio)
        nlp_mode: NLP mode (0=conservative, 1=moderate, 2=aggressive)
        extended_filter: Enable extended filter mode
        ms_delay: System delay in milliseconds
    """
    print(f"Reading {input_path}...")
    audio, sample_rate, n_channels = read_wav(input_path)

    if n_channels != 2:
        raise ValueError("Input file must be stereo (ch0=mic, ch1=reference)")

    print(f"Sample rate: {sample_rate} Hz, Duration: {len(audio)/sample_rate:.2f}s")

    # Separate channels
    mic_signal = audio[:, 0].astype(np.int16)      # Near-end + echo
    ref_signal = audio[:, 1].astype(np.int16)      # Far-end reference

    # Create AEC instance
    print(f"Initializing AEC (NLP mode: {nlp_mode}, extended filter: {extended_filter})...")
    aec = WebRtcAec(samp_freq=sample_rate)
    aec.set_config(nlp_mode=nlp_mode)

    # Process in frames
    frame_size = 80  # 10ms at 8kHz, 5ms at 16kHz
    n_frames = len(mic_signal) // frame_size

    print(f"Processing {n_frames} frames...")
    output = np.zeros(n_frames * frame_size, dtype=np.int16)

    for i in range(n_frames):
        start = i * frame_size
        end = start + frame_size

        # Buffer far-end (reference)
        aec.buffer_farend(ref_signal[start:end])

        # Process nearend (microphone)
        out_frame = aec.process(mic_signal[start:end], ms_in_snd_card_buf=ms_delay)

        output[start:end] = out_frame

        # Progress
        if (i + 1) % 500 == 0:
            print(f"  Processed {i + 1}/{n_frames} frames ({(i+1)/n_frames*100:.1f}%)")

    print(f"Writing output to {output_path}...")
    write_wav(output_path, output, sample_rate)
    print(f"Done! Output duration: {len(output)/sample_rate:.2f}s")

    return output, sample_rate


# ============================================================================
# Command-line interface
# ============================================================================

if __name__ == "__main__":
    import argparse

    parser = argparse.ArgumentParser(description="WebRTC AEC Python Implementation")
    parser.add_argument("input", help="Input WAV file (stereo: ch0=mic, ch1=reference)")
    parser.add_argument("output", help="Output WAV file (mono: processed audio)")
    parser.add_argument("--nlp-mode", type=int, default=1, choices=[0, 1, 2],
                        help="NLP mode: 0=conservative, 1=moderate, 2=aggressive")
    parser.add_argument("--extended-filter", action="store_true",
                        help="Enable extended filter mode")
    parser.add_argument("--ms-delay", type=int, default=50,
                        help="System delay in milliseconds (default: 50)")

    args = parser.parse_args()

    process_file(args.input, args.output, args.nlp_mode, args.extended_filter, args.ms_delay)
