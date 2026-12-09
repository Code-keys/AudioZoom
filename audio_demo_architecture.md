# audio_demo(Android WebRTC 音频 Demo)架构文档

> 基于 `examples/android/audio_demo/`:media_demo 的**音频子集**现代化移植(Gradle + CMake + NDK r26d)。
> 演示 VoE(语音引擎)的 UDP 环回收发与音质开关(AECM/NS/AGC/Speaker)。默认 **127.0.0.1:11113 环回**,
> 也可两机对打(改 Remote IP)。**无视频**:不依赖 libyuv/libvpx,不编 ViE。
>
> 构建产物:`app-debug.apk`(arm64-v8a),内含 `libzerochat-jni.so`(~19MB 未 strip / ~5MB strip)。

---

## 1. 整体运行框架

```
┌────────────────────────── UI 层(Android Activity)──────────────────────────┐
│ AudioDemoActivity(单屏,无 Tab)                                            │
│   Remote IP / Tx-Rx 端口 / codec Spinner / AECM·NS·AGC·Speaker·RTPdump     │
│   StartStopCall 按钮 / tvStatus 状态行 / 运行时 RECORD_AUDIO 权限            │
└────────────────────────────────┬───────────────────────────────────────────┘
                                 │ AudioEngine(状态机)
┌────────────────────────────────▼───────────────────────────────────────────┐
│ AudioEngine.java(~270 行)                                                  │
│   配置(编解码/端口/APM 开关)→ start()/stop() 驱动 VoE                      │
│   耳机广播(ACTION_HEADSET_PLUG)→ setLoudspeakerStatus                     │
│   RTP dump → app 私有目录(getExternalFilesDir)                            │
└────────────────────────────────┬───────────────────────────────────────────┘
                                 │ JNI(Java_org_webrtc_zerochat_*)
┌────────────────────────────────▼───────────────────────────────────────────┐
│ app/src/main/cpp/jni/                                                      │
│   on_load.cc            JNI_OnLoad、Context 注册、logcat trace 开关          │
│   voice_engine_jni.cc   VoEBase/VoECodec/VoEAudioProcessing/... 封装        │
│                         每 channel 一个裸 UDP TransportImpl                  │
│   jni_helpers.cc        CHECK 宏、ClassReferenceHolder、JavaToStdString      │
└────────────────────────────────┬───────────────────────────────────────────┘
┌────────────────────────────────▼───────────────────────────────────────────┐
│ Native WebRTC 引擎(本仓库,CMakeLists.txt 显式枚举音频闭包)                │
│   voice_engine/(VoE)→ audio_device + audio_processing + audio_coding       │
│                     + rtp_rtcp + audio_conference_mixer + media_file        │
│   audio_device: OpenSL ES(android/opensles_*.cc)                            │
│   audio_coding: ACM1(main/source)+ legacy NetEQ + ACM2 + NetEQ4            │
│   编解码:iSAC / iSAC-fix / iLBC / G.711 / G.722 / PCM16B / CNG(无 Opus)  │
└────────────────────────────────┬───────────────────────────────────────────┘
        发送/接收:裸 UDP(默认 127.0.0.1,音视频端口合一 11113;
        RTCP 用 port+1 = 11114)
```

**关键数据流(默认 Loopback)**:
Mic(OpenSL ES 录音)→ APM(AECM/NS/AGC/HPF)→ 编码(iSAC)→ RTP → UDP
`127.0.0.1:11113` → 本机收包 → NetEQ 抖动缓冲 → 解码 → OpenSL ES 播放 → 听筒/扬声器。

---

## 2. 模块(类)清单与功能

### 2.1 Java 层(`app/src/main/java/org/webrtc/`)

| 类 | 包 | 职责 |
|---|---|---|
| `AudioDemoActivity` | zerochat | 单屏 UI;运行时权限(RECORD_AUDIO);控件 ↔ AudioEngine;`onStatus` 回显 VoE 返回码到 tvStatus;`onBackPressed` 先停通话再退出;`onDestroy` → engine.dispose + contextRegistry.unRegister |
| `AudioEngine` | zerochat | 核心状态机:`init()`(createChannel/setSpeakerVolume(204)/setAecmMode(SPEAKERPHONE))、`start()/stop()`(startListen+startPlayout+startSend ⇄ 逆序 stop)、codec/端口/APM setter、耳机广播、RTP dump;`StatusListener` 回调 |
| `VoiceEngine` | zerochat | VoE native API 的 Java 封装(枚举 NsModes/AgcModes/AecmModes/EcModes/RtpDirections,AgcConfig);`nativeVoiceEngine`(J)句柄 |
| `CodecInst` | zerochat | native `webrtc::CodecInst` 镜像(name/plType/plFrequency/pacSize/channels/rate + `dispose()`);**getCodec 每次 new 一个 native 对象,用完必须 dispose** |
| `NativeWebRtcContextRegistry` | zerochat | `System.loadLibrary("zerochat-jni")`;`register(Context)` / `unRegister()` 把 Android Context 交给 native(音频设备 JNI 需要) |
| `WebRtcAudioRecord` / `WebRtcAudioTrack` / `AudioManagerAndroid` | voiceengine | OpenSL 路径之外的 Java 音频设备后备(native `FindClass("org/webrtc/voiceengine/...")` 引用,**包名不能改**) |

JNI 绑定:导出前缀 `Java_org_webrtc_zerochat_*`(JOWW 宏),类名/字段签名(`nativeVoiceEngine` J、`nativeCodecInst` J、`CodecInst(J)V` 构造)与 native 侧 `g_classes[]` 硬编码一致,**不可改名**。

### 2.2 JNI 层(`app/src/main/cpp/jni/`)

| 文件 | 职责 | 相对 media_demo 的改动 |
|---|---|---|
| `on_load.cc` | `JNI_OnLoad`;register: `SetVoeDeviceObjects` + `VoiceEngine::SetAndroidObjects` + 开启 logcat trace(`LogcatTraceContext`,kTraceAll) | 剥离 ViE;加 trace |
| `voice_engine_jni.cc` | 持有 `VoEBase/VoECodec/VoEFile/VoENetwork/VoEAudioProcessing/VoEHardware/VoERTP_RTCP`;每 channel 一个 `TransportImpl`(裸 UDP) | 修 `stopListen` bug(原来误调 `StartReceive`) |
| `jni_helpers.{h,cc}` | `CHECK`/`CHECK_EXCEPTION` 宏(abort 并打 `WEBRTC-NATIVE` tag)、`ClassReferenceHolder`、`JavaToStdString` | 去 icu,手写 UTF-16→UTF-8 |
| `jni_helpers.h` 的 `JOW` 宏 | 按方法名自动匹配 JNI 导出 | 不变 |

### 2.3 Native 模块(CMakeLists.txt 枚举的音频闭包)

> 路径均相对于 **`app/src/main/cpp/webrtc/`**(vendored WebRTC 音频闭包,由 `vendor_webrtc.py` 从父树 `../../../../` 拷入;
> 本文档 §4 起的源码符号都指向这棵树,如 `modules/audio_device/android/opensles_output.cc` 即 `app/src/main/cpp/webrtc/modules/audio_device/android/opensles_output.cc`)。

| 模块 | 路径 | 功能 |
|---|---|---|
| system_wrappers | `system_wrappers/source/` | Clock/Thread/Event/CriticalSection/trace(Android logcat 后端) |
| common_audio | `common_audio/` | SPL、resampler、VAD(通用 C,排除 `*_mips.c`/NEON 汇编) |
| rtp_rtcp | `modules/rtp_rtcp/source/` | RTP 打包/解包、RTCP、NACK/FEC、统计 |
| audio_coding | `modules/audio_coding/` | ACM1(`main/source/`,驱动 legacy NetEQ)+ ACM2(`main/acm2/`)+ neteq/neteq4;编解码 cng/g711/g722/ilbc/isac/isac-fix/pcm16b(`acm_opus.cc` 等编译为空 stub) |
| audio_device | `modules/audio_device/` | OpenSL ES 采集/播放(`android/opensles_*.cc`、`audio_*_jni.cc`、`fine_audio_buffer.cc`) |
| audio_processing | `modules/audio_processing/` | AEC/AECM/AGC/NS(float)/HPF(通用 C,无 protobuf → 无 debug-dump) |
| audio_conference_mixer | `modules/audio_conference_mixer/` | 混音/电平 |
| voice_engine | `voice_engine/` | VoE:channel、output_mixer、transmit_mixer、各 voe_*_impl |
| channel_transport | `test/channel_transport/` | 裸 POSIX UDP(`udp_socket_posix.cc` 等);gtest 路径被 `WEBRTC_ANDROID` 编译宏排除 |
| pacing | `modules/pacing/paced_sender.cc` | `rtp_sender.cc` 引用 `PacedSender::Enabled()`,链路需要 |

**编译宏**(CMakeLists.txt):`WEBRTC_LINUX WEBRTC_ANDROID WEBRTC_ANDROID_OPENSLES WEBRTC_THREAD_RR WEBRTC_CLOCK_TYPE_REALTIME WEBRTC_NS_FLOAT NETEQ_VOICEENGINE_CODECS`(最后一个是 legacy NetEQ 的 VAD/编解码开关,**缺了 CreateChannel 会失败**)。
不定义:`WEBRTC_MODULE_UTILITY_VIDEO`(无视频)、`WEBRTC_AUDIOPROC_DEBUG_DUMP`(无 protobuf)、`WEBRTC_CODEC_OPUS*`(无 libopus)。

**树内修复**(对原仓库也生效):
- `single_rw_fifo.cc`:补 aarch64 `MemoryBarrier`(`dmb ish`)
- `low_latency_event_posix.cc`:`ReadFd` 的 `sizeof(message_id)` 取的是**指针**大小,LP64 上读 16 字节而 `WriteFd` 只写 8 → OpenSL 播放线程断言崩溃;改为 `sizeof(*message_id)`
- `typedefs.h`:已有 `__aarch64__` 分支(此前本地改动,保留)

---

## 3. 生命周期

### 3.1 对象生命周期总览

```mermaid
stateDiagram-v2
    [*] --> AppCreated: 启动 Activity
    AppCreated --> EngineReady: new AudioEngine<br/>(init + createChannel + APM 默认)
    EngineReady --> PermissionPending: 无 RECORD_AUDIO
    PermissionPending --> EngineReady: 授权
    EngineReady --> InCall: StartCall
    InCall --> EngineReady: StopCall / 返回键
    EngineReady --> Destroyed: onDestroy<br/>(dispose + unRegister)
    InCall --> Destroyed: onDestroy(先 stop)
    Destroyed --> [*]
```

### 3.2 各层生命周期对应关系

| 阶段 | Activity | AudioEngine | JNI / Native |
|---|---|---|---|
| 创建 | `onCreate` | `new AudioEngine()` | `JNI_OnLoad`(loadLibrary 时);`register(Context)`:SetVoeDeviceObjects、SetAndroidObjects、开 trace;VoEBase::Init、CreateChannel |
| 就绪 | 绑定控件、应用默认配置 | setter 全部落到 VoE(setSendDestination/setLocalReceiver/setSendCodec/set*Status) | VoE 侧即时生效 |
| 通话中 | 按钮文字 ⇄ StartCall/StopCall,`FLAG_KEEP_SCREEN_ON` | `start()`:startListen→startPlayout→startSend | OpenSL 录音/播放线程启动,UDP socket 绑定 |
| 停止 | 返回键自动 stop | `stop()`:stopSend→stopPlayout→stopListen | 线程退出,socket 释放 |
| 销毁 | `onDestroy` | `dispose()`:注销耳机广播→deleteChannel→voe.dispose | `unRegister()`:SetAndroidObjects(NULL)、ClearVoeDeviceObjects、关 trace |
| 崩溃保护 | `check()` 失败抛 IllegalStateException | 每个 VoE 返回码非 0 即报错 | `CHECK` 失败打 `WEBRTC-NATIVE` 日志后 **abort**(见 §5.3) |

配置的**生效时机**:编解码/端口/APM 开关即时生效(通话中也可改);Remote IP/端口在 StartCall 时会重新下发一次。

---

## 4. 时序图(Sequence Diagram)

### 4.1 App 启动与引擎初始化

```mermaid
sequenceDiagram
    autonumber
    participant U as 用户
    participant A as AudioDemoActivity
    participant E as AudioEngine
    participant V as VoiceEngine(JNI)
    participant N as VoE Native

    U->>A: 启动 App
    A->>A: new NativeWebRtcContextRegistry().register(this)
    Note over A,N: JNI_OnLoad(首次)、SetVoeDeviceObjects<br/>+ VoiceEngine::SetAndroidObjects + logcat trace
    A->>E: new AudioEngine(context)
    E->>V: new VoiceEngine()(native create)
    V->>N: VoiceEngine::Create
    E->>V: init()
    V->>N: VoEBase::Init(OpenSL 设备初始化,48kHz mono)
    E->>V: createChannel() → audioChannel
    V->>N: VoEBase::CreateChannel(ACM + RTP/RTCP 模块注册)
    E->>V: setSpeakerVolume(204) / setAecmMode(SPEAKERPHONE)
    E->>E: 注册 ACTION_HEADSET_PLUG 广播
    A->>A: 绑定控件、codec 列表(audioCodecsAsString)、<br/>默认:127.0.0.1 / 11113 / iSAC / APM off
    A->>A: 请求 RECORD_AUDIO(通过前禁用 StartCall)
```

### 4.2 StartCall(环回收发)

```mermaid
sequenceDiagram
    autonumber
    participant U as 用户
    participant A as AudioDemoActivity
    participant E as AudioEngine
    participant V as VoiceEngine(JNI)
    participant N as VoE Native
    participant Net as UDP(127.0.0.1)

    U->>A: 点击 StartCall
    A->>E: setRemoteIp / setAudioTxPort / setAudioRxPort(重新下发)
    A->>E: start()
    E->>V: startListen(audioChannel)
    E->>V: startPlayout(audioChannel)
    E->>V: startSend(audioChannel)
    V->>N: VoE:OpenSL 录音 → APM → iSAC 编码 → RTP
    N->>Net: SendRtp / SendRtcp(裸 UDP TransportImpl)
    Net->>N: 本机收包(环回,RTCP 走 port+1)
    N->>N: NetEQ 抖动缓冲 → 解码 → OpenSL 播放
    N-->>E: (logcat tag WEBRTC 全量 trace)
    E-->>A: StatusListener.onStatus("Call started -> ...")
    A->>U: tvStatus 显示,按钮变 StopCall
```

### 4.3 StopCall 与退出

```mermaid
sequenceDiagram
    autonumber
    participant U as 用户
    participant A as AudioDemoActivity
    participant E as AudioEngine
    participant V as VoiceEngine(JNI)
    participant N as VoE Native

    U->>A: 点击 StopCall(或返回键)
    A->>E: stop()
    E->>V: stopSend / stopPlayout / stopListen(stopListen 已修正为 StopReceive)
    V->>N: OpenSL 线程退出、socket 解绑
    E-->>A: "Call stopped"
    A->>U: 按钮复位 StartCall
    U->>A: 退出(返回键 / Home 后被杀)
    A->>E: onDestroy → dispose()
    E->>E: 注销耳机广播
    E->>V: deleteChannel → dispose
    A->>A: contextRegistry.unRegister()(清 native Context、关 trace)
```

### 4.4 运行中改变配置

```mermaid
sequenceDiagram
    autonumber
    participant U as 用户
    participant A as AudioDemoActivity
    participant E as AudioEngine
    participant V as VoiceEngine(JNI)

    U->>A: 切换 codec Spinner
    A->>E: setAudioCodec(index)
    E->>V: getCodec(index) → setSendCodec(channel, codec)
    Note over E,V: CodecInst 用完 dispose()(native 每次 new)
    E-->>A: "Send codec set to ISAC"

    U->>A: 勾选 AECM / NS / AGC
    A->>E: setEc / setNs / setAgc
    E->>V: setEcStatus(AECM) / setNsStatus(MODERATE) /<br/>setAgcConfig(3,9,true) + setAgcStatus(FIXED_DIGITAL)

    U->>A: 勾选 Speaker
    A->>E: setSpeaker(enable)
    E->>E: useSpeaker = !headsetPluggedIn && speakerEnabled
    E->>V: setLoudspeakerStatus(useSpeaker)

    U->>A: 勾选 RTP dump
    A->>E: setIncomingAudioRtpDump(true)
    E->>V: startRtpDump(channel, getExternalFilesDir()/voe_<ts>.rtp, INCOMING)
```

### 4.5 ULL 播放子系统(源码结构)

> 本节起源码符号均指向 vendored 树 **`app/src/main/cpp/webrtc/`**(§2.3),如 `modules/audio_device/android/opensles_output.cc`
> 即 `app/src/main/cpp/webrtc/modules/audio_device/android/opensles_output.cc`。
> 本 demo 的"流"是 **RTP over 裸 UDP**(音视频端口合一 11113,RTCP 走 port+1 = 11114),无 RTMP。
> **ULL(Ultra-Low-Latency)**:播放缓冲按**设备原生帧**(如 48kHz/256 samples ≈ 5.3ms)切分,而非 10ms;
> 由 Java `AudioManagerAndroid` 查询系统属性,native 侧 `AudioManagerJni` 缓存后告知 `OpenSlesOutput`。

**ULL 参数协商(仅 Init 时一次)**:

| 步骤 | 代码 | 说明 |
|---|---|---|
| ① | `AudioManagerAndroid.java` 构造函数 | 读 `PROPERTY_OUTPUT_SAMPLE_RATE` / `PROPERTY_OUTPUT_FRAMES_PER_BUFFER`,查 `PackageManager.FEATURE_AUDIO_LOW_LATENCY`(失败回退 44100Hz/256) |
| ② | `AudioManagerJni::SetLowLatencySupported / SetNativeOutputSampleRate / SetNativeFrameSize`(`modules/audio_device/android/audio_manager_jni.cc`) | JNI 反射调用上述 3 个 private 方法,缓存 `low_latency_supported_ / native_output_sample_rate_ / native_buffer_size_` |
| ③ | `OpenSlesOutput::SetLowLatency()`(`modules/audio_device/android/opensles_output.cc:309`) | 支持 ULL:`buffer_size_samples_ = native_buffer_size`、`speaker_sampling_rate_ = native_output_sample_rate`;否则回退 `kDefaultSampleRate = 44100` + 10ms 帧(`modules/audio_device/android/audio_common.h`) |
| ④ | `OpenSlesOutput::AllocateBuffers()`(`modules/audio_device/android/opensles_output.cc:331`) | 建 `FineAudioBuffer`(10ms ↔ 设备帧切片)+ `SingleRwFifo` + `play_buf_[]` |

**稳态线程与缓冲(4 个执行上下文)**:

| 线程 | 创建处 | 驱动方向 | 职责 |
|---|---|---|---|
| OpenSL 录音回调(系统音频线程) | `RecorderSimpleBufferQueueCallbackHandler`(`modules/audio_device/android/opensles_input.cc:436`) | 投递 | 把硬件帧写入 `fifo_`;满则 `number_overruns_++` 并 `SignalEvent(kOverrun)` |
| `opensl_rec_thread` | `OpenSlesInput::StartCbThreads` | **推**:采集 → 网络 | `event_.WaitOnEvent` → `fifo_.Pop` → `SetRecordedBuffer` + `SetVQEData` → `DeliverRecordedData` → APM → 编码 → RTP → UDP 发送(整条发送链同步跑在采集线程上) |
| OpenSL 播放回调(系统音频线程) | `PlayerSimpleBufferQueueCallbackHandler`(`modules/audio_device/android/opensles_output.cc:483`) | **消费** OpenSL BufferQueue | `SingleRwFifo::Pop` 一帧设备原生帧 → `Enqueue` 给硬件;**禁止加锁/重活**(防优先级反转),完成后 `SignalEvent(kNoUnderrun)`;fifo 空则 `number_underruns_++` + `SignalEvent(kUnderrun)` |
| `opensl_play_thread` | `OpenSlesOutput::StartCbThreads`(`modules/audio_device/android/opensles_output.cc:500`) | **拉**:网络 → FIFO 补货 | `CbThreadImpl`(`modules/audio_device/android/opensles_output.cc:545`):`event_.WaitOnEvent` 阻塞等回调 → `HandleUnderrun` 或 `FineAudioBuffer::GetBufferData` → `RequestPlayoutData` → `NeedMorePlayData` → NetEQ 解码/混音 → `fifo_.Push` 补满 |

**线程间同步原语(两处树内修复都在这里)**:

| 原语 | 文件 | 作用 |
|---|---|---|
| `SingleRwFifo` | `modules/audio_device/android/single_rw_fifo.cc` | 单生产者/单消费者无锁环形指针 FIFO;`Push/Pop` 后 `MemoryBarrier()` 再改 `size_`。**修复**:补 `__aarch64__` 分支(`dmb ish`) |
| `LowLatencyEvent` | `modules/audio_device/android/low_latency_event_posix.cc` | `socketpair(AF_UNIX, SOCK_STREAM)` 事件对:`SignalEvent` → `WriteFd` 写 2 个 int,`WaitOnEvent` → `ReadFd` 阻塞读。**修复**:`ReadFd` 缓冲区改 `sizeof(*message_id)`(原来 `sizeof(message_id)` 取的是**指针**大小 8 字节,LP64 上与 `WriteFd` 的 8 字节协议错位 → OpenSL 播放线程断言崩溃) |

**ULL 缓冲预算**(`modules/audio_device/android/opensles_output.h:124`):

| 常量 | 值 | 含义 |
|---|---|---|
| `kNumOpenSlBuffers` | 2 | OpenSL 队列常驻 2 帧(NDK 低延迟输出路径要求 buffer 数 ≥2,**不可改**) |
| `kNum10MsToBuffer` | 6 | FIFO 预存货 = 6 × 10ms 当量(给 NetEQ 每 10ms 一次的重活留余量) |
| `num_fifo_buffers_needed_` | `kNum10MsToBuffer × buffers_per_10ms` | `CalculateNumFifoBuffersNeeded()`(`modules/audio_device/android/opensles_output.cc:320`) |
| `TotalBuffersUsed()` | `num_fifo_buffers_needed_ + kNumOpenSlBuffers` | `play_buf_[]` 槽位总数,OpenSL 回调与 play 线程轮转复用 |
| `playout_delay_` | `(TotalBuffersUsed()-0.5) × buffer_size_samples_ / (rate/1000)` | `UpdatePlayoutDelay()`(`modules/audio_device/android/opensles_output.cc:302`);经 `SetVQEData` 喂给 APM/AECM 做回声对齐 |

**子模块职责**:

| 子模块 | 关键类/文件 | 职责 |
|---|---|---|
| socket 监听/收发 | `test/channel_transport/`(`UdpTransport`、`UdpSocketManagerPosix`、`VoiceChannelTransport`) | JNI `CreateTransport` 每 channel 一个 `VoiceChannelTransport`;`SetLocalReceiver` → `InitializeReceiveSockets` + `StartReceiving`;`SetSendDestination` → `InitializeSendSockets` |
| 编码 | `AudioCodingModule`(ACM1,`modules/audio_coding/main/source/`)+ 各 `acm_*` 编解码器 | `Add10MsData` 攒 PCM → `Process()` 出整帧 → `AudioPacketizationCallback::SendData` |
| 解码/抖动缓冲 | legacy NetEQ(`modules/audio_coding/neteq/`) | 收包侧 `IncomingPacket` 入队;播放侧 `PlayoutData10Ms` → `neteq_.RecOut` 拉出(`recout.c:WebRtcNetEQ_RecOutInternal` 内含 decode/丢包补偿 expand/加速 accelerate/Merge/CNG) |
| 录制(采集) | `OpenSlesInput` + `AudioDeviceBuffer` + `FineAudioBuffer` | OpenSL SimpleBufferQueue 回调写 `fifo_`;`SetVQEData` 附带播放/录音延迟供 AEC 对齐 |
| 播放(放音) | `OpenSlesOutput` + `AudioDeviceBuffer` + `FineAudioBuffer` | 双线程握手见上表;欠载 `number_underruns_` 计数,恢复走 `HandleUnderrun` 重启 |
| APM | `AudioProcessingImpl` + `TransmitMixer`(`voice_engine/transmit_mixer.cc`) | 上行处理链见 §4.8;下行参考流(远端)由 `OutputMixer::APMAnalyzeReverseStream` 喂给 `AnalyzeReverseStream` |
| 混音 | `OutputMixer`(`MixActiveChannels`→`GetMixedAudio`)/ `audio_conference_mixer` | 多 channel 混音;demo 单 channel 直通 |
| 录音到文件 | `TransmitMixer::RecordAudioToFile` / `OutputMixer::StartRecordingPlayout`(media_file) | demo 未启用;RTP dump 由 `Channel` 的 `_rtpDumpIn/_rtpDumpOut` 完成 |

### 4.6 控制面:start() 建链

`AudioEngine.start()` 的 `startListen → startPlayout → startSend`:`startPlayout` 起 ULL 播放器与 `opensl_play_thread`,`startSend` 起录音(`startRecord`)并打开 RTP 发送。

```mermaid
sequenceDiagram
    autonumber
    participant A as AudioDemoActivity
    participant E as AudioEngine
    participant V as VoiceEngine(JNI)
    participant B as VoEBaseImpl
    participant ADM as AudioDeviceImpl
    participant OUT as OpenSlesOutput
    participant IN as OpenSlesInput
    participant CH as Channel
    participant RTP as RtpRtcpModule

    A->>E: start()
    E->>V: startListen(ch)
    V->>B: StartReceive(ch)
    B->>CH: StartReceiving()(_receiving = true,仅置标志)
    E->>V: startPlayout(ch)
    B->>ADM: InitPlayout + StartPlayout
    ADM->>OUT: StartPlayout()
    OUT->>OUT: CreateAudioPlayer():event_.Start()(socketpair)<br/>+ SLCreateAudioPlayer(2×BufferQueue)+ Realize
    OUT->>OUT: RegisterCallback(PlayerSimpleBufferQueueCallback)
    OUT->>OUT: EnqueueAllBuffers():预投 2 静音帧进 OpenSL 队列<br/>+ play_buf_ 余量全部 Push 进 SingleRwFifo
    OUT->>OUT: StartCbThreads():opensl_play_thread + SetPlayState(PLAYING)
    B->>CH: StartPlayout(注册进 OutputMixer,_playing = true)
    E->>V: startSend(ch)
    B->>ADM: InitRecording + StartRecording
    ADM->>IN: StartRecording()
    IN->>IN: CreateAudioRecorder + RegisterCallback<br/>+ StartCbThreads(opensl_rec_thread)
    B->>CH: StartSend()
    CH->>RTP: SetSendingStatus(true)(序号从 StopSend 保存值续接)
```

对应的停止链是逆序:`stopSend`(CH `StopSend` 保存序号 → `SetSendingStatus(false)` → 引擎级无发送 channel 才 `StopRecording`)→ `stopPlayout`(`StopCbThreads` → `DestroyAudioPlayer`:`event_.Stop()` + Clear + Destroy)→ `stopListen`。

### 4.7 整体 LOOPBACK ULL 播放时序图(稳态数据面)

> 端到端走一圈:**采集线程推(发送链)→ UDP 环回 → NetEQ 入队 → ULL 双线程拉(播放链)**。
> 稳态 4 个执行上下文(§4.5),收发都是 10ms 帧粒度,但 ULL 播放侧的硬件粒度是设备原生帧
> (如 256 samples ≈ 5.3ms),由 `FineAudioBuffer` 在两者间切片/缓存。

#### 4.7.1 发送链:采集 → APM → 编码 → RTP → UDP(跑在 `opensl_rec_thread`)

```mermaid
sequenceDiagram
    autonumber
    participant HW as OpenSL 录音回调(系统线程)
    participant REC as opensl_rec_thread
    participant ADB as AudioDeviceBuffer
    participant B as VoEBaseImpl
    participant TM as TransmitMixer
    participant APM as AudioProcessingImpl
    participant CH as Channel
    participant ACM as ACM1
    participant RTP as RtpRtcpModule
    participant UDP as VoiceChannelTransport(裸 UDP)

    HW->>HW: RecorderSimpleBufferQueueCallbackHandler:<br/>fifo_.Push(满则 number_overruns_++ + SignalEvent(kOverrun))
    HW->>REC: event_.SignalEvent(WriteFd: socketpair 写 2 int)
    REC->>REC: CbThreadImpl: event_.WaitOnEvent(ReadFd 阻塞读)<br/>+ HandleOverrun
    REC->>ADB: fifo_.Pop → SetRecordedBuffer + SetVQEData(PlayoutDelayMs, recDelay, 0)
    ADB->>B: DeliverRecordedData → RecordedDataIsAvailable
    B->>TM: ProcessRecordedDataWithAPM → PrepareDemux
    TM->>TM: GenerateAudioFrame(重采样/打包 AudioFrame)
    TM->>APM: ProcessAudio → ProcessStream(固定顺序,见 §4.8)
    TM->>TM: 静音/文件混音/电平统计
    TM->>CH: DemuxAndMix → PrepareEncodeAndSend
    TM->>CH: EncodeAndSend
    CH->>ACM: Add10MsData(10ms PCM,内部重采样)
    CH->>ACM: Process()(攒够整帧才编码)
    ACM-->>CH: SendData(帧类型/载荷/时间戳)回调
    CH->>RTP: SendOutgoingData(RTP 打包 + 序号/时间戳)
    RTP->>CH: Transport::SendPacket(即 Channel::SendPacket)
    CH->>CH: _rtpDumpOut.DumpPacket + 可选加密
    CH->>UDP: _transportPtr.SendPacket
    UDP->>UDP: sendto(127.0.0.1:11113)(RTCP 走 11114)
```

#### 4.7.2 接收 + ULL 播放:UDP 环回 → NetEQ → 双线程拉 → 扬声器

```mermaid
sequenceDiagram
    autonumber
    participant UDP as UdpSocketManager 线程
    participant VT as VoiceChannelTransport
    participant CH as Channel
    participant RTP as RtpReceiver
    participant NE as ACM1 + legacy NetEQ
    participant CB as OpenSL 播放回调(系统线程)
    participant FIFO as SingleRwFifo
    participant EV as LowLatencyEvent(socketpair)
    participant PLAY as opensl_play_thread
    participant FB as FineAudioBuffer
    participant OM as OutputMixer
    participant HW as OpenSL BufferQueue → 扬声器

    Note over UDP,NE: ── 收包侧:仅入队不解码 ──
    UDP->>UDP: select() 可读 → HasIncoming: recvfrom
    UDP->>VT: IncomingRTPPacket(buf, len)
    VT->>CH: VoENetwork::ReceivedRTPPacket
    CH->>CH: _rtpDumpIn.DumpPacket(RTP dump 勾选时)
    CH->>RTP: IncomingRtpPacket(解析 RTP 头)
    RTP->>CH: OnReceivedPayloadData(载荷)
    CH->>CH: _playing? 否则丢弃计数
    CH->>NE: IncomingPacket → NetEQ 入队(不解码)
    Note over UDP,RTP: RTCP 同路:IncomingRTCPPacket<br/>→ _rtpRtcpModule.IncomingRtcpPacket

    Note over CB,HW: ── ULL 播放侧:OpenSL 回调 ↔ play 线程握手 ──
    CB->>FIFO: fifo_->Pop()(空则走 underrun 分支)
    CB->>HW: Enqueue(buffer_size_bytes_ 一帧设备原生帧)
    CB->>EV: SignalEvent(kNoUnderrun, 0)(WriteFd)
    EV->>PLAY: CbThreadImpl: WaitOnEvent(ReadFd 阻塞唤醒)
    PLAY->>PLAY: HandleUnderrun?(event_id==kUnderrun 时<br/>等 kNumOpenSlBuffers 帧冲刷完再 EnqueueAllBuffers 重启)
    loop fifo_->size() < num_fifo_buffers_needed_
        PLAY->>FB: fine_buffer_->GetBufferData(play_buf_[active_queue_])
        Note over FB: 缓存切片:设备帧 ↔ 10ms<br/>不足则逐 10ms 向下拉
        FB->>OM: AudioDeviceBuffer::RequestPlayoutData(10ms)<br/>→ NeedMorePlayData
        OM->>CH: MixActiveChannels(mixerModule.Process)
        CH->>NE: GetAudioFrame → PlayoutData10Ms
        NE->>NE: neteq_.RecOut(此处才解码<br/>expand/accelerate/Merge/CNG 决策)
        NE-->>CH: 10ms PCM(可选重采样 output_resampler_)
        CH->>CH: 可选 rx APM + 音量/pan
        OM->>OM: DoOperationsOnCombinedSignal:<br/>Dtmf/pan + APMAnalyzeReverseStream(远端参考)+ 电平
        OM-->>FB: GetMixedAudio(RemixAndResample 到设备采样率)
        FB-->>PLAY: GetPlayoutData → 拷回 play_buf_
        PLAY->>FIFO: fifo_->Push(play_buf_[active_queue_])
    end
    PLAY->>EV: (循环回到 WaitOnEvent 等下一次回调)
    CB->>FIFO: 下一帧 Pop → Enqueue → 扬声器 …
```

**Underrun 恢复**(`HandleUnderrun`,`modules/audio_device/android/opensles_output.cc:447`):OpenSL 回调发现 `fifo_` 空时不再 Enqueue(队列少一帧),`number_underruns_++` 并 `SignalEvent(kUnderrun, n)`;play 线程收到后**不再补货**,等 OpenSL 把已入队帧全部播完(`event_msg == kNumOpenSlBuffers`),再 `SetPlayState(STOPPED)` → `EnqueueAllBuffers()`(重置 fifo + 重新预投静音帧)→ `SetPlayState(PLAYING)`,听感为一次 click。持续 underrun 看 logcat "Audio underrun" 与 `number_underruns_`。

**LOOPBACK 时延构成**(听自己 ~100–300ms 的来源):录音 FIFO(`kNum10MsToBuffer`) + APM/编码/RTP + UDP 环回(本机 μs 级) + NetEQ 目标深度(自适应,典型 20–80ms)+ ULL 播放缓冲(`playout_delay_ ≈ (TotalBuffersUsed()-0.5)×buffer_size_samples_`)。NetEQ 深度是主要可调项;ULL 路径把播放侧从"10ms×多帧"压到"设备原生帧×少量帧"。

### 4.8 APM 子模块流水线(含 ANS/NS)

`TransmitMixer::ProcessAudio` 先设置 `set_num_channels / set_sample_rate_hz / set_stream_delay_ms / set_stream_analog_level / set_stream_drift_samples`,然后进 `AudioProcessingImpl::ProcessStream`。**子模块固定顺序**(`audio_processing_impl.cc`):

```mermaid
sequenceDiagram
    autonumber
    participant F as AudioFrame(采集 10ms)
    participant APM as AudioProcessingImpl
    participant HPF as HighPassFilter
    participant AGC as GainControl(AGC)
    participant AEC as EchoCancellation(AEC)
    participant NS as NoiseSuppression(ANS/NS)
    participant AECM as EchoControlMobile(AECM)
    participant VAD as VoiceDetection

    F->>APM: ProcessStream: Deinterleave + 高低带 SplittingFilterAnalysis
    APM->>HPF: ① ProcessCaptureAudio(去直流/低频隆隆声)
    APM->>AGC: ② AnalyzeCaptureAudio(先分析后施加)
    APM->>AEC: ③ ProcessCaptureAudio(桌面级 AEC,demo 默认关)
    APM->>APM: ④ AECM+NS 同开时 CopyLowPassToReference<br/>(NS 处理前先存参考副本,保护 AECM 参考)
    APM->>NS: ⑤ ProcessCaptureAudio<br/>→ WebRtcNs_Process(ns_core.c,float NS)
    Note over NS: set_policy 0..3 = LOW/MODERATE/HIGH/VERY_HIGH<br/>对应 setNsStatus、按频带增益衰减
    APM->>AECM: ⑥ ProcessCaptureAudio(mobile AEC,demo 的 AECM)
    APM->>VAD: ⑦ ProcessCaptureAudio(GMM 人声判定)
    APM->>AGC: ⑧ ProcessCaptureAudio(施加数字/自适应模拟增益)
    APM->>APM: ⑨ SplittingFilterSynthesis 高低带合成
    APM-->>F: InterleaveTo 回写 AudioFrame<br/>(LevelEstimator 在合成后统计 RMS)
```

要点:
- **顺序不可调**:HPF 在最前(保护后续非线性模块),NS 在 AECM 之前(先降噪再消回声,④ 的 reference 副本就是为这个顺序服务),AGC 分析/施加两段式夹住中间链路。
- **下行参考流**:`OutputMixer::DoOperationsOnCombinedSignal` → `APMAnalyzeReverseStream` → `AnalyzeReverseStream`,把播放混音降采样后喂给 APM 作为远端参考——这就是 AEC/AECM 的 `ProcessReverseStream` 输入,和上行链构成闭环。
- 开关映射:`setNsStatus(MODERATE)` → `WebRtcNs_set_policy`;`setEcStatus(AECM)` → `EchoControlMobileImpl`(模式 SPEAKERPHONE);`setAgcConfig(3,9,true) + setAgcStatus(FIXED_DIGITAL)` → `GainControlImpl`。所有开关即时生效(通话中也可改)。
- `totalDelayMS`(= 播放延迟 + 录音延迟,由 `SetVQEData` 注入)经 `set_stream_delay_ms` 告知 APM/AECM,用于回声对齐;延迟估错会直接表现为回声残留或误消。

---

## 5. Debug 路径

### 5.1 logcat 过滤(三个关键 tag)

| tag | 来源 | 内容 |
|---|---|---|
| `WEBRTC` | native trace(`LogcatTraceContext`,on_load.cc 里 kTraceAll 常开) | VoE/ACM/RTP/TRANSPORT/AUDIO DEVICE 全量 trace,含错误码 |
| `AudioEngine` | Java 状态机 | 生命周期事件 + VoE 错误(`ERROR: ...`) |
| `WEBRTC-NATIVE` | `jni_helpers.h` CHECK 宏 | JNI 层断言失败(打 `文件:行号: 消息` 后 **abort**) |

```bash
# 全量(推荐)
adb logcat -s WEBRTC AudioEngine WEBRTC-NATIVE

# 只看错误
adb logcat -s WEBRTC:E AudioEngine:E WEBRTC-NATIVE:E

# 只看收包/解码健康度
adb logcat -s WEBRTC | grep -E "ReceivedRTPPacket|RecOut"
#   RecOut 行的 expand_normal > 0 = NetEQ 在做丢包补偿(听感卡顿)
```

### 5.2 崩溃诊断

| 现象 | 定位方式 |
|---|---|
| Java IllegalStateException | 栈在 `AudioEngine.check` → 看 logcat 里 `AudioEngine: ERROR: xxx` 的 VoE 环节(init/createChannel/start...) |
| SIGABRT + `WEBRTC-NATIVE` | JNI CHECK 失败,日志给出 文件:行号 |
| SIGABRT + `assertion "false" failed` | 老 C 代码 assert(如历史上 `low_latency_event_posix.cc:104`),tombstone 的 Abort message 给出位置 |
| 原生崩溃 | `adb bugreport` / `adb shell dumpsys dropbox --print`,或直接看 `F DEBUG` tombstone 段(含寄存器、backtrace) |

### 5.3 已知坑(排查对照表)

| 症状 | 根因 | 处置 |
|---|---|---|
| `Failed voe CreateChannel`,trace 见 `setVADinstance` / `EnableVADByIdxSafe` | 缺 `-DNETEQ_VOICEENGINE_CODECS`(legacy NetEQ VAD 编译开关) | CMakeLists 补宏 |
| StartCall 后 ~1s SIGABRT,`low_latency_event_posix.cc:104` | `ReadFd` 用 `sizeof(指针)` 读 8+8 字节,WriteFd 只写 4+4 | 已修(`sizeof(*message_id)`) |
| `use of undeclared identifier 'memset'/'read'` 编译错 | clang 15+ 把隐式声明当错误,老 C 缺 include | CMake 全局 `-include string.h -include unistd.h`(C)/`cstring`(C++) |
| `No member named 'MemoryBarrier'` | `single_rw_fifo.cc` 无 aarch64 分支 | 已修(`dmb ish`) |
| `undefined symbol PacedSender::Enabled` | rtp_sender.cc 引用 pacing | 已加 `modules/pacing/paced_sender.cc` |
| OpenSL 初始化失败(个别机型) | OEM 限制 | 后备方案:去掉 `WEBRTC_ANDROID_OPENSLES` 宏走 Java AudioRecord/Track 路径(Java 类已在 app 内) |

### 5.4 诊断文件输出

| 文件 | 内容 | 位置 |
|---|---|---|
| `voe_<ts>.rtp` | 收到的音频 RTP dump(勾选 RTP dump 后) | `/sdcard/Android/data/org.webrtc.zerochat/files/`(app 私有,免权限) |
| logcat trace | 默认只进 logcat(不再写 /sdcard/trace.txt) | `adb logcat -d > webrtc.log` |

### 5.5 两机对打测试

1. A、B 两机装同一 APK,同一 Wi-Fi;
2. A 的 Remote IP 填 B 的网卡 IP(反之亦然),Tx/Rx 端口保持一致(默认 11113);
3. 双方 StartCall → 对着 A 说话,B 听;若无声,先看 `ReceivedRTPPacket` 是否计数(网络/防火墙问题)再看 `RecOut` 的 expand(解码问题)。

---

## 6. 构建与目录

```bash
cd examples/android/audio_demo
./gradlew assembleDebug        # AGP 8.5 + Gradle 8.7 + NDK r26d + CMake 3.22.1
adb install -r app/build/outputs/apk/debug/app-debug.apk
```

- NDK:`app/build.gradle` 的 `ndkPath /home/mi/Android/android-ndk-r26d`(ndkVersion 26.3.11579264 对齐)
- SDK:`local.properties` 的 `sdk.dir=/home/mi/Android/Sdk`;compileSdk 35 / minSdk 21 / targetSdk 35
- 零 Java 依赖(无 androidx);ABI 仅 arm64-v8a
- native 快速迭代(绕开 Gradle):

```bash
cmake -S app/src/main/cpp -B /tmp/audiocmake \
  -DCMAKE_TOOLCHAIN_FILE=/home/mi/Android/android-ndk-r26d/build/cmake/android.toolchain.cmake \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-21
cmake --build /tmp/audiocmake -j20
```

### 目录速查

```
examples/android/audio_demo/
  app/build.gradle                    # AGP/NDK/CMake 配置
  app/src/main/
    AndroidManifest.xml               # RECORD_AUDIO 等 4 权限,单 Activity
    java/org/webrtc/zerochat/       # AudioDemoActivity / AudioEngine / VoiceEngine / ...
    java/org/webrtc/voiceengine/      # 音频设备 Java 后备(包名不能改)
    res/layout/activity_main.xml      # 单屏 UI
    cpp/
      CMakeLists.txt                  # 音频闭包全部源文件 + 编译宏
      jni/                            # media_demo/jni 的打补丁副本
      webrtc/                         # vendored WebRTC 音频闭包源码(vendor_webrtc.py 从父树拷贝)
  audio_demo_architecture.md          # 本文档
  README
```

---

## 7. 与 media_demo 的差异一览

| 维度 | media_demo | audio_demo |
|---|---|---|
| 构建 | GYP→Ninja + Ant(gclient 工作区,已不可用) | Gradle + CMake + NDK r26d(仅本仓库) |
| 引擎 | VoE + ViE(视频) | 仅 VoE |
| UI | ActionBar 4 Tab | 单屏 + 运行时权限 |
| 调试输出 | /sdcard/trace.txt、apm_*.dat、vie_*.rtp | logcat(tag WEBRTC)、app 私有目录 voe_*.rtp |
| 依赖 | icu/jsoncpp/protobuf/libyuv/libvpx | 全部裁剪或 stub |
| 顺手修的 bug | — | stopListen 调错 API、LP64 ReadFd 断言、aarch64 MemoryBarrier |

---

## 8. 自研 Audio_processing 算法接入(及 NsModes 式"节点"扩展)

> 本节说明如何把自己的音频算法(自研 NS/AEC/AGC/唤醒/变声等)挂进本 app 的 APM 流水线,
> 并以 `NsModes` 为模板给出"新增一个可调节点(模式/参数)"的全栈做法。
> 涉及的都是 vendored 树 `app/src/main/cpp/webrtc/` 里的文件(改完需同步回父树,见 §8.4)。

### 8.1 在哪挂:APM 流水线的固定顺序

`AudioProcessingImpl::ProcessStream`(`modules/audio_processing/audio_processing_impl.cc:275`)的子模块顺序**写死不可调**:

```
Deinterleave + SplittingFilterAnalysis(高低带)
① HighPassFilter::ProcessCaptureAudio
② GainControl::AnalyzeCaptureAudio(先分析)
③ EchoCancellation::ProcessCaptureAudio(桌面 AEC,默认关)
④ AECM+NS 同开时 CopyLowPassToReference(存参考副本)
⑤ NoiseSuppression::ProcessCaptureAudio          ← 自研 NS 类算法插这里(⑤ 位)
⑥ EchoControlMobile::ProcessCaptureAudio         ← 自研 AEC 类插这里(⑥ 位)
⑦ VoiceDetection::ProcessCaptureAudio
⑧ GainControl::ProcessCaptureAudio(施加增益)     ← 自研 AGC/增益类插这里
SplittingFilterSynthesis + LevelEstimator + InterleaveTo
```

三个可选挂载点,按算法性质选:

| 自研算法性质 | 挂载点 | 参考实现 |
|---|---|---|
| 前处理(降噪/去混响/波束),只动上行 | `ProcessStream` 的 ⑤/⑥ 位置,或替换 NS/AECM | `noise_suppression_impl.cc` |
| 后处理(变声/限幅/响度),动上行最终输出 | `ProcessStream` 末尾(`InterleaveTo` 前)或 `TransmitMixer::ProcessAudio` 之后 | `transmit_mixer.cc:1318` |
| 下行处理(播放增强/虚拟环绕) | `OutputMixer::DoOperationsOnCombinedSignal`(`output_mixer.cc:535`)或 `Channel::GetAudioFrame` 返回后 | `APMAnalyzeReverseStream` 的位置 |

若只是**实验/评估**而不改流水线:也可以在 JNI 层旁路——`voice_engine_jni.cc` 的 `TransportImpl::SendPacket`/`OnReceivedPayloadData` 拿到的是纯 RTP,或在 `Channel::GetAudioFrame`/`EncodeAndSend` 之间加旁路 hook。但要进正式 APM 管理(开关/延迟/参考流)就走 §8.2。

### 8.2 正式接入流程(七步)

以"自研 NS(记作 `MyNs`)"为例,按依赖顺序:

**① 算法核**(纯 C/C++,无平台依赖)— 新建 `modules/audio_processing/my_ns/my_ns.{c,h}` + `my_ns_core.{c,h}`,仿 `ns/noise_suppression.c` + `ns_core.c` 的分层(对外句柄 API + 内部状态)。只依赖 `common_audio/signal_processing`。

**② APM 组件壳** — 仿 `NoiseSuppressionImpl`(`noise_suppression_impl.{h,cc}`):继承 `ProcessingComponent`(`processing_component.h`,纯虚:`CreateHandle/InitializeHandle/ConfigureHandle/DestroyHandle/num_handles_required/GetHandleError`)并实现 `ProcessCaptureAudio(AudioBuffer*)`:

```cpp
class MyNsImpl : public MyNs,            // 公开接口类
                 public ProcessingComponent {   // 生命周期/多句柄管理
 public:
  explicit MyNsImpl(const AudioProcessingImpl* apm);
  int ProcessCaptureAudio(AudioBuffer* audio);
  virtual int set_level(Level level) OVERRIDE;   // → Configure() → ConfigureHandle
  // ... CreateHandle/InitializeHandle/ConfigureHandle/DestroyHandle
};
```

**③ 公开接口** — 在 `modules/audio_processing/include/audio_processing.h` 加 `class MyNs`(仿同文件 `class NoiseSuppression`,`audio_processing.h:574`),并在 `class AudioProcessing` 加访问器 `virtual MyNs* my_ns() = 0;`(仿 `noise_suppression()`);`AudioProcessingImpl` 构造时 `new MyNsImpl(this)` 并 `component_list_.push_back(...)`,在 `ProcessStream` ⑤ 位插 `my_ns_->ProcessCaptureAudio(capture_audio_)`。

**④ VoE 包装** — 仿 `VoEAudioProcessingImpl::SetNsStatus`(`voice_engine/voe_audio_processing_impl.cc:73`):
- `voice_engine/include/voe_audio_processing.h` 加 `virtual int SetMyNsStatus(bool enable, MyNsModes mode) = 0;`
- `voe_audio_processing_impl.cc` 实现:`_shared->audio_processing()->my_ns()->set_level(...)` + `Enable(enable)`;注意现有代码用 `#ifdef WEBRTC_VOICE_ENGINE_NR` 守卫(NS/AGC/AEC 同款),自研算法给自己的宏(如 `WEBRTC_VOICE_ENGINE_MY_NS`)。

**⑤ JNI** — `app/src/main/cpp/jni/voice_engine_jni.cc` 加导出(仿 `VoiceEngine_setNsStatus`,该文件 :400):

```cpp
JOWW(jint, VoiceEngine_setMyNsStatus)(JNIEnv* jni, jobject j_voe,
                                      jboolean enable, jint ns_mode) {
  VoEData* voe_data = ...;
  return voe_data->apm->SetMyNsStatus(enable,
      static_cast<webrtc::MyNsModes>(ns_mode));   // int → 枚举
}
```

`JOWW` 宏按方法名自动生成 `Java_org_webrtc_zerochat_VoiceEngine_setMyNsStatus`,所以 Java 方法名必须逐字一致。

**⑥ Java + UI** — `VoiceEngine.java` 加枚举与 native 方法对(仿 `NsModes`/`setNsStatus`,该文件 :18/:114);`AudioEngine.java` 加 setter(仿 `setNs(boolean)`,该文件 :208);`AudioDemoActivity` 绑控件。

**⑦ 构建** — `app/src/main/cpp/CMakeLists.txt`:把 `my_ns*.c`/`my_ns_impl.cc` 加进显式源列表(仿 :305 的 `ns/noise_suppression.c` 一行);若算法核需要 `WEBRTC_NS_FLOAT` 之类的编译开关,加进 `target_compile_definitions`。新源文件照抄任意现有文件的 BSD 头(父树 `PRESUBMIT.py` 会查)。

### 8.3 NsModes 式"增加节点"的全栈映射(模板)

`NsModes` 就是一个典型的"可调节点":一个枚举值从 Java UI 一路传到 DSP 参数。**六层同步改**,任何一层漏改都会静默错位(尤其 Java `ordinal()` 与 C 枚举值靠顺序隐式对应):

| 层 | 文件 | NsModes 现状 | 新增节点做法 |
|---|---|---|---|
| ① C 枚举 | `common_types.h:429` `enum NsModes` | `kNsUnchanged = 0, kNsDefault, kNsConference, kNsLowSuppression, kNsModerateSuppression, kNsHighSuppression, kNsVeryHighSuppression` | 加 `enum MyNsModes {...}`,**值即序号,顺序锁死** |
| ② Java 枚举 | `VoiceEngine.java:18` `public enum NsModes` | `UNCHANGED, DEFAULT, CONFERENCE, LOW_SUPPRESSION, MODERATE_SUPPRESSION, HIGH_SUPPRESSION, VERY_HIGH_SUPPRESSION` | 同名同序复制(注释 "Keep in sync with webrtc/common_types.h");`ordinal()` 就是传给 JNI 的 int |
| ③ Java 方法 | `VoiceEngine.java:114` | `setNsStatus(boolean, NsModes)` → `private native setNsStatus(boolean, int)` | 加 public 重载转 `ordinal()` + private native 声明 |
| ④ JNI | `voice_engine_jni.cc:400` `JOWW(..., VoiceEngine_setNsStatus)` | `static_cast<webrtc::NsModes>(ns_mode)` | 新增 `JOWW` 函数,int→枚举强转 |
| ⑤ VoE 映射 | `voe_audio_processing_impl.cc:73` `SetNsStatus` | `switch (mode)`: `kNsLowSuppression→NoiseSuppression::kLow` … `kNsVeryHighSuppression→kVeryHigh`,`kNsConference→kHigh`,`kNsUnchanged→读当前 level()` | 同款 switch 把 `MyNsModes` 映射到算法参数;`kUnchanged` 语义 = 保持现状 |
| ⑥ DSP 参数 | `noise_suppression_impl.cc:34` `MapSetting` → `WebRtcNs_set_policy`(`ns_core.c`) | `kLow/kModerate/kHigh/kVeryHigh → policy 0/1/2/3` | 算法核自己的 `set_level/set_policy` |

全链调用序列(以勾选 NS + MODERATE_SUPPRESSION 为例):

```mermaid
sequenceDiagram
    autonumber
    participant U as 用户(UI)
    participant A as AudioDemoActivity
    participant E as AudioEngine
    participant J as VoiceEngine.java
    participant JNI as voice_engine_jni.cc
    participant V as VoEAudioProcessingImpl
    participant APM as AudioProcessingImpl
    participant NS as NoiseSuppressionImpl
    participant DSP as ns_core(WebRtcNs_set_policy)

    U->>A: 勾选 NS
    A->>E: setNs(true)
    E->>J: setNsStatus(true, NsModes.MODERATE_SUPPRESSION)
    J->>J: ns_mode.ordinal() == 4
    J->>JNI: setNsStatus(true, 4)(JNI 名 Java_org_webrtc_zerochat_VoiceEngine_setNsStatus)
    JNI->>V: SetNsStatus(true, static_cast<NsModes>(4))
    V->>V: switch: kNsModerateSuppression → NoiseSuppression::kModerate
    V->>APM: noise_suppression()->set_level(kModerate) + Enable(true)
    APM->>NS: set_level → Configure() → ConfigureHandle
    NS->>DSP: WebRtcNs_set_policy(handle, 1)
    Note over DSP: 立即生效(通话中可改),<br/>下一个 10ms ProcessStream ⑤ 位即用新 policy
```

**新增节点 checklist**(照 NsModes 抄):

1. `common_types.h` 加枚举(新值**追加在末尾**,插中间会使 Java `ordinal()` 与旧 APK 错位);
2. `VoiceEngine.java` 加同序枚举 + native 方法对;
3. `voice_engine_jni.cc` 加 `JOWW` 导出(`static_cast` 到新枚举);
4. `voe_audio_processing.h` + `voe_audio_processing_impl.cc` 加 API 与映射 switch(挂自己的编译宏守卫);
5. 算法侧接收参数(`ConfigureHandle`/`set_level`),在 `ProcessStream` 对应位置生效;
6. `AudioEngine.java`(及 UI)加 setter;
7. 若新增了源文件 → `CMakeLists.txt` 显式列源;只有枚举/参数改动则无需动构建。

注意:`CodecInst.getCodec()` 一类每次 new native 对象的模式在这里不适用——APM 组件是 `AudioProcessingImpl` 单例成员,枚举只是值传递,无生命周期负担。

### 8.4 落地与验证

- **双向同步**:以上改动都发生在 `app/src/main/cpp/webrtc/` 的 vendored 副本;`vendor_webrtc.py` 会**整目录清空重拷**,自研文件/改动必须先落回父树(`../../../../`)再 re-vendor,否则被抹掉。
- **快速迭代**:只改 native 时用 §6 的 `/tmp/audiocmake` 直编,不动 Gradle。
- **验证**:无测试套件,手动跑——`adb logcat -s WEBRTC` 看 `kTraceApiCall: SetMyNsStatus(...)` 进入 VoE 层、`ProcessStream` 无 `kBadParameterError`;听感上开关/档位应即时可辨。若新增组件报 `APM 未初始化`,查 `Initialize()`/`InitializeHandle` 是否在 `component_list_` 注册后正确初始化。
