# 掌上音频 (kws_system)

> Android 音频算法验证 / 调音工作台（Xiaomi 内部实验工程）。
> 一个 App 内集成 **音频播放 + 音效链**、**麦克风采集 + 多算法实时推理**、**语音前处理 (3A) 调音** 三大子系统，
> 底层通过 JNI 直接调用 C/C++ 算法内核（WebRTC AFE、sherpa-onnx 语音 AI、ONNX/TFLite/NCNN/MNN/MAGE 推理引擎、DSP 算法）。

- 包名：`com.mi.kws_system`
- App 名称：**掌上音频**（底部三个 Tab：播音系统 / 麦克系统 / 语音系统）
- 平台：Android（minSdk/targetSdk = 34，仅 `arm64-v8a`），需 **platform 平台签名**（自带 `platform.keystore`）
- 构建：Gradle + CMake（NDK 26.1，CMake 3.22.1），Java 8

---

## 1. 功能概览

| Tab | 类 | 功能 |
|------|-----|------|
| **播音系统** (Home) | `ui/home/HomeFragment` + `AudioTracker` | 列表选择音频文件播放；实时切换 **音效链**（沉浸声 / 低音点增强 / 空间音频 / CUSTOM 自定义 AOSP Effect）；SeekBar 调节音效强度；波形图显示 |
| **麦克系统** (Dashboard) | `ui/dashboard/DashboardFragment` + `AudioRecorder` | 麦克风采集，实时跑 **降噪 / VAD / 声纹 / 唤醒词(KWS) / 语音识别(STT)** 五路算法；结果实时上屏；KWS 命中播放唤醒应答音；声纹注册/辨认；波形图显示 |
| **语音系统** (Notifications) | `ui/notifications/NotificationsFragment` | **3A 前处理调音台**：AEC 回声消除 / ANC 降噪 / AGC 自动增益 / VAD，各算法支持多实现切换（WebRTC / 自研 / Beam / DeepFilterNet / DOA）；单双麦、VoIP、RAW 多采集通路；音频质量检测 |

### 算法能力一览

| 能力 | Java 封装 | C++ 内核 | 引擎 / 模型 |
|------|-----------|----------|-------------|
| **唤醒词 KWS** | `algoes/kws_system.java` | `sherpa_demos/kws_system.c` | sherpa-onnx（zipformer transducer，自定义唤醒词「法国」等）|
| **语音识别 STT** | `algoes/stt_system.java` | `sherpa_demos/asr_wenet_ctc.c` | sherpa-onnx（wenet CTC，int8）|
| **语音合成 TTS** | `algoes/tts_system.java` | `sherpa_demos/kokoro-tts-zh-en.c` | sherpa-onnx（kokoro 多语言）|
| **声纹识别 VPR** | `algoes/vpnr_system.java` | `sherpa_demos/vprint-speaker_identification.c` | sherpa-onnx（3dspeaker campplus，注册/辨认/1:N）|
| **语音降噪** | `algoes/denoise_system.java` | `sherpa_demos/speech_enhance-gtcrn.c`、`speechenhance/deepfilternet.cpp`、`seaAudio_mage/RecordCnn.cpp` | GTCRN / DeepFilterNet3 / MAGE(MNN/MACE/QNN/SNPE 多后端) |
| **VAD** | `algoes/vad_system.java` | `sherpa_demos/vad-ten.cpp`、`AFE-DSP/vad/webrtc_vad.c` | TEN-VAD(onnx) + WebRTC VAD |
| **人脸检测** | `algoes/face_det_system.java` | `face_detect_tflite/face-detect.c`、`yolov8_ncnn/` | TFLite(YOLOv5s) / NCNN(YOLOv8) |
| **音效链** | `algoes/audio_effects.java` + `HiddenAudioEffect.java` | `sharpa_jni_hw.cpp`（HRIR 卷积、UUID 音效）| HRIR 空间音频、AOSP AudioEffect 反射注入 |
| **音效检测** | `algoes/audio_effects.initEffectDet` | `effect_det_onnx/` | ONNX Runtime |
| **3A 前处理** | `algoes/tunning_system.java` | `AFE-DSP/`（aec/anc/agc/beam/doa）| WebRTC AEC/NS/AGC + 自研 IIR/DRC/Beam/DOA/DeepFilterNet |
| **音频工具** | `Utils.mfc / stft / getAudioWaveHdr` | `sharpa_jni_hw.cpp`、`codec_audio.cpp`、`AI-AV-SDK/FFT/` | MFCC、STFT、WAV 头解析 |

---

## 2. 系统架构

```
┌─────────────────────────────────────────────────────────────────────┐
│  Java UI 层  (androidx navigation + MPAndroidChart)                  │
│   MainActivity ── BottomNav ── HomeFragment / DashboardFragment /    │
│                                NotificationsFragment                 │
│   AudioTracker(播放)   AudioRecorder(采集)   Utils(环境/工具)         │
└───────────────────────────────┬─────────────────────────────────────┘
                                 │  调用
┌───────────────────────────────▼─────────────────────────────────────┐
│  Java 算法封装层  com.mi.kws_system.algoes.*                          │
│   kws_system / stt_system / tts_system / vpnr_system / vad_system    │
│   denoise_system / face_det_system / audio_effects / HiddenAudioEffect│
│   tunning_system                                                    │
│   —— 每个类持 native 方法 + 工作线程 + BlockingDeque 数据队列           │
└───────────────────────────────┬─────────────────────────────────────┘
                                 │  JNI (native 方法声明 ↔ 导出函数)
┌───────────────────────────────▼─────────────────────────────────────┐
│  JNI 桥接层  cpp/sharpa_jni_sw.cpp (语音 AI)  +  cpp/sharpa_jni_hw.cpp│
│  (音频 DSP/工具)   utils.cpp / ring_buffer.cpp / codec_audio.cpp       │
└───────────────────────────────┬─────────────────────────────────────┘
                                 │  直接 C/C++ 调用
┌───────────────────────────────▼─────────────────────────────────────┐
│  C/C++ 算法内核层                                                    │
│  ├─ sherpa_demos/    KWS·STT·TTS·VPR·VAD·GTCRN 语音 AI               │
│  ├─ AFE-DSP/         WebRTC AEC·NS·AGC·VAD + 自研 IIR·HRIR·DRC·DCR   │
│  │                   ·Beam·DOA·IIR_Resampler(含 Python 参考实现)      │
│  ├─ speechenhance/   DeepFilterNet3 深度降噪                          │
│  ├─ seaAudio_mage/   MAGE 录音降噪 CNN (RecordCnn)                    │
│  ├─ effect_det_onnx/ 音效检测 (ONNX)                                  │
│  ├─ face_detect_tflite/ · yolov8_ncnn/ · PaddleOCR/  视觉/OCR         │
│  └─ audiopop_s32/    音频异常检测(POP/补零/静音，NEON 加速)             │
└───────────────────────────────┬─────────────────────────────────────┘
                                 │  链接
┌───────────────────────────────▼─────────────────────────────────────┐
│  第三方推理引擎 / SDK  (cpp/AI-AV-SDK/)                               │
│   sherpa-onnx (c/cxx-api) · onnxruntime · tflite · ncnn · OpenCV     │
│   ffmpeg (avcodec/avformat/avutil/swresample) · fftw3/kiss_fft       │
│   mage (MNN/MACE/SNPE/QNN 多后端, Hexagon DSP) · iir 滤波器库         │
└─────────────────────────────────────────────────────────────────────┘
```

### 关键设计

- **JNI 一分为二**：`sharpa_jni_sw.cpp` 承载「语音 AI」类 JNI（KWS/STT/TTS/VPR/VAD/Denoise/FaceDet）；`sharpa_jni_hw.cpp` 承载「音频 DSP + 工具」类 JNI（音效、3A 调音、MFCC/STFT/WAV 解析）。
- **算法即线程**：每个 `*_system` 封装类多为 `Thread` 子类，内部用 `LinkedBlockingDeque` 做生产者-消费者队列，UI 采集线程 `feed()` 投喂数据，算法线程消费推理，结果经 `DashboardFragment.updateView()` 回主线程上屏。
- **数据格式统一**：采集端 `AudioRecorder` 出 S16 PCM 字节，经 `Utils.mfc()`（MFCC/重采样）转 `float[]`，再进各 AI 算法；`tunning_system.audio_AAA` 支持 `float[]` 与 `S16` 双路径 3A。
- **音效零 GC 抖动**：`audio_effects.LinkedBufferPool` 用字节数组缓冲池复用播放缓冲，杜绝 `new byte[]` 引发 GC 断流爆音；`AudioTracker.write()` 双缓冲 `effect_buffer_in/out` 异步处理。
- **AOSP 音效注入**：`HiddenAudioEffect` 反射调用 `@UnsupportedAppUsage` 的 `AudioEffect(UUID,UUID,int,int)` 构造器，把第三方 effect 挂到 `AudioTrack` session（需 platform 签名，详见 `algoes/CustomEffect.md`）。
- **DSP 算法附 Python 参考**：`AFE-DSP/*/*.py` 是 WebRTC AEC/NS/AGC/VAD 的 Python 参考实现，便于算法验证对照。

---

## 3. 目录结构

```
ull_online/
├── app/
│   ├── build.gradle                 # appId/minSdk/ndk/cmake/signing(platform.keystore)
│   ├── platform.keystore            # 平台签名（隐藏 API / 系统权限需要）
│   └── src/main/
│       ├── AndroidManifest.xml      # 大量系统权限 + uses-library(libcdsprpc/libadsprpc/libOpenCL)
│       ├── assets/                  # 模型、唤醒词表、测试音频、cases.json、adb 工具、ADSP so
│       │   ├── KWS/  ASR/  VAD/  VPNR/  DENOISE/  deepfilternet3/   # 各算法模型
│       │   ├── etc/H0e*.wav         # HRIR 空间音频校准音
│       │   ├── *.mp3/*.wav/*.m4a    # 测试音频
│       │   └── adspLibs/            # Hexagon DSP skel so（QNN/SNPE/MAGE）
│       ├── java/com/mi/kws_system/
│       │   ├── MainActivity.java    # 入口：初始化环境/权限/加载 DSP·AI so
│       │   ├── Utils.java           # 环境准备、资产拷贝、shell/adb、MFCC/STFT、绘图
│       │   ├── algoes/              # 算法封装层(每能力一类, 声明 native + 工作线程)
│       │   │   ├── kws_system / stt_system / tts_system / vpnr_system / vad_system
│       │   │   ├── denoise_system / face_det_system / tunning_system
│       │   │   └── audio_effects / HiddenAudioEffect / CustomEffect.md
│       │   └── ui/                  # 三个 Fragment + AudioTracker/AudioRecorder
│       └── cpp/
│           ├── CMakeLists.txt       # 组装 kws_system.so + RTOS_LIBS.so，链接全部引擎
│           ├── sharpa_jni_sw.cpp    # 语音 AI JNI
│           ├── sharpa_jni_hw.cpp    # 音频 DSP/工具 JNI
│           ├── utils.cpp / ring_buffer.cpp / codec_audio.cpp
│           ├── sherpa_demos/        # sherpa-onnx 各能力 C/C++ 实现
│           ├── AFE-DSP/             # WebRTC AEC/NS/AGC/VAD + 自研 DSP(+Python 参考)
│           ├── speechenhance/       # DeepFilterNet3
│           ├── seaAudio_mage/       # MAGE 录音降噪 CNN
│           ├── effect_det_onnx/     # 音效检测(ONNX)
│           ├── face_detect_tflite/ · yolov8_ncnn/ · PaddleOCR/   # 视觉/OCR
│           ├── audiopop_s32/        # 音频异常检测(POP/补零, NEON)
│           ├── OS/                  # FreeRTOS 内核 + FastRPC + capi 模块(QNN/EAI)
│           └── AI-AV-SDK/           # 第三方引擎头文件 + 预编译 so/a
├── build.gradle / settings.gradle / gradle.properties
└── README.md                        # 本文档
```

---

## 4. 构建与运行

### 环境要求
- Android Studio + NDK **26.1.10909125** + CMake **3.22.1**（`app/build.gradle` 已固定）
- JDK 8，`compileSdk/targetSdk = 34`，仅构建 `arm64-v8a`
- **platform 平台签名**：`app/platform.keystore`（store/key 密码 `android`，alias `platform`），debug/release 均用它签名。用于解锁隐藏 API（AOSP AudioEffect 注入）、系统权限、`libcdsprpc/libadsprpc` DSP 通道。

### 构建
```bash
./gradlew assembleDebug        # 或 assembleRelease（同样走 platform 签名）
adb install -r app/build/outputs/apk/debug/app-debug.apk
```

### 运行前准备（自动）
App 启动时 `MainActivity.InitAllResource()` → `Utils.prepareEnv()` 会：
1. 建立 `ExternalCache` 下 `VAD/KWS/ASR/VPNR/DENOISE/adspLibs/etc/deepfilternet3` 目录；
2. 从 `assets/` **一次性拷贝**全部模型、词表、测试音频、ADSP so 到 ExternalCache（`copyPaset()`）；
3. 加载 DSP/AI 系统 so：`c++ / dmabufheap / SnpeHtp* / SNPE / QnnHtp* / QnnSystem`，并设置 `ADSP_LIBRARY_PATH` 指向 `adspLibs/` 与 `/vendor/lib/rfsa/adsp/`（Hexagon DSP skel）；
4. `Utils.setupEnv()` 依次初始化各算法：KWS→人脸→声纹→VAD→STT→音效链→TTS→HRIR(36 个角度)→GTCRN 降噪→MAGE 多后端降噪。
5. Manifest 声明 `<uses-library libcdsprpc/libadsprpc/libOpenCL>` 以启用高通 SNPE/QNN/HVX/OpenCL 算子。

> 首次启动拷贝模型较慢属正常；`Utils.exeAdbCmd` 用内置 `adb` + `su` 执行 shell（root 设备）。

---

## 5. 使用说明

### 5.1 播音系统（Home）
- 列表选歌（`胆怯.m4a` / `Crush.mp3` / `跨过山海去表白.mp3` / `a-little-story.mp3` / `cai-qin-du-kou-30s.wav` / `scaner*.wav`）。
- 顶部 4 个 Switch：**低音点增强 / 空间音频 / 沉浸声 / CUSTOM**，选中即挂对应音效链；`CUSTOM` 走 AOSP 反射注入的第三方 effect。
- **SeekBar** 实时调节当前音效强度（0~1），带触觉反馈。
- `AudioTracker` 播放：`.wav` 走 `AudioTrack`（含效果处理，双缓冲 + 缓冲池），其它走 `MediaPlayer`；波形图实时刷新。

### 5.2 麦克系统（Dashboard）
- 选择麦克通路（MIC-1/MIC-2/MIC-4…）与算法开关（`with_clear/with_vad/with_vpr/with_kws/with_stt`）。
- 「开始」启动 `AudioThread`：采集 → `Utils.mfc` 转 float → **降噪(可选)** → 分发给勾选的算法：
  - **降噪** `denoise_system.sd_gtcrn_infer`（GTCRN）
  - **VAD** `vad_system.feed`（TEN-VAD）
  - **声纹** `vpnr_system.test`（1:N 辨认）
  - **唤醒词** `kws_system.feed`，命中则播放 `xiaoai_ZAI.wav` 应答音
  - **语音识别** `stt_system.feed`（wenet CTC）
- 识别/唤醒结果追加到文本区（长按清空），波形图显示处理后信号。
- **声纹注册**：勾选「声纹」若未注册会弹「声纹录制系统」对话框——「录制」采集样本→「录入」按用户名训练（`vprint_train`）。

### 5.3 语音系统（Notifications，调音台）
- 勾选 **AEC / ANC / AGC / VAD** 启用对应 3A 模块；选择采集通路：单麦 / 双麦 / VoIP / RAW / SPK_RX。
- 各 3A 在 native 侧多实现可选（`audio_AAA` 的 `type_3A` 位掩码 `EN_AEC|EN_ANC|EN_AGC|EN_VAD` + 子类型）：
  - **AEC**：WebRTC AEC（NLP 三档）
  - **ANC**：自研 IIR 低通 / WebRTC NS / Beam 双麦波束 / DeepFilterNet3 / DOA 定向增强
  - **AGC**：自研 AGC_DRC（阈值/压缩比/attack/release/门限）/ WebRTC AGC
  - **VAD**：WebRTC VAD（统计语音帧占比）
- 「音频质量检测」调 `audioQualityDet` 对 `POP4.wav`/`ZERO4.wav` 等做异常检测；双图显示原始/处理后波形。

---

## 6. 依赖的第三方库（`cpp/AI-AV-SDK/`）

| 库 | 版本 | 用途 |
|----|------|------|
| sherpa-onnx | v1.12.14 (c/cxx-api) | KWS/STT/TTS/VPR/VAD/GTCRN 语音 AI |
| onnxruntime | 1.17.1 | 通用 ONNX 推理（音效检测等）|
| TensorFlow Lite | 2.9.0 | 人脸/目标检测 (YOLOv5s) |
| ncnn | 20230517 | YOLOv8 检测 |
| OpenCV | 3.4.20 | PaddleOCR 文字检测/识别/方向分类 |
| ffmpeg | — | avcodec/avformat/avutil/swresample 音频解码 |
| MAGE | 2.1.12 | 小米推理框架，多后端(MNN/MACE/SNPE/QNN)+Hexagon DSP |
| MNN / MACE | 2.7.1 / 1.1.1 | MAGE 的 GPU/CPU 推理后端 |
| fftw3 / kiss_fft | — | FFT/STFT/DOA |
| iir 滤波器库 | — | Biquad/Butterworth/Chebyshev/RBJ 等 |

另有 `OS/`：FreeRTOS 内核（Posix/ARM_CM3 移植）、FastRPC（Hexagon DSP 通信）、capi 模块（module_qnn / module_eai）——用于 DSP 侧算子/算法部署实验。

---

## 7. 备注与限制

- **需 root / 平台签名**：`Utils.executeShellCmd` 优先 `su`；`HiddenAudioEffect` 反射隐藏 API、`ACCESS_SUPERUSER`/`FACTORY_TEST` 等系统权限、ADSP skel 注入均依赖平台签名或 root。普通签名会大面积失效。
- 仅 `arm64-v8a`；Hexagon DSP 路径依赖高通平台（`libQnnHtpV73*`/`libSnpeHtpV73*`/`libmage_hexagon_skel.so`，`ADSP_LIBRARY_PATH`）。
- `MainActivity` 中 `addAdspLibraryPath` 注释标「失效！！！」——ADSP 路径注入在当前平台可能不生效，DSP 推理需真机验证。
- 模型体积大（assets 含大量 onnx/minn/tflite + so），首次启动解压耗时；`minn` 为 MAGE 模型格式，`YOLOv8-*`/`inception_v3_*` 用于不同后端的效果/性能对比测试。
- 该工程偏 **算法验证/调音台** 性质，注释与日志（TAG `XCX`/`CX_`）丰富，非生产 App 结构。
