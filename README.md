# BT-USB-Headset

手机端「蓝牙耳机接收器」：把手机伪装成一副蓝牙耳机（A2DP Sink 角色），iPhone 作为音源连上来，
把音频流发到手机，由系统蓝牙协议栈解码后从手机的媒体输出（扬声器 / USB 耳机 / USB 蓝牙适配器等）播放。
只做播放，不做麦克风（不启用 HFP/HSP）。

本项目沿用 `audio-sharpa-onnx-app` 的 Gradle 配置：
- AGP 8.0.2 / Gradle 8.7 / compileSdk 34 / minSdk 34 / buildTools 34.0.0 / JDK 8 兼容
- 使用 `platform.keystore`（platform 签名）签名
- Manifest 里带 `android:sharedUserId="android.uid.system"`
- 带 native 模块：NDK + CMake 3.22.1（`app/src/main/cpp`，编出 `libbtusbheadset.so`，样本级杂音检测用）

## 构建

```bash
./gradlew :app:assembleSystemuidDebug   # 带 android:sharedUserId="android.uid.system"
./gradlew :app:assemblePlainDebug       # 不带 sharedUserId，可普通安装
```

| 变体 | APK | 说明 |
| --- | --- | --- |
| `systemuid` | `app/build/outputs/apk/systemuid/debug/app-systemuid-debug.apk` | 目标形态，要求签名与设备 platform 一致，否则 `INSTALL_FAILED_SHARED_USER_INCOMPATIBLE` |
| `plain` | `app/build/outputs/apk/plain/debug/app-plain-debug.apk` | 任意设备可装，但没有 `BLUETOOTH_PRIVILEGED`，`setScanMode`/`connect` 等需要系统特权 |

`android:sharedUserId` 只写在 `app/src/systemuid/AndroidManifest.xml`，由 `systemuid` 变体合并进来。

## 安装

```bash
# 普通安装（本机已验证）
adb install -r app/build/outputs/apk/plain/debug/app-plain-debug.apk
adb shell pm grant com.mi.btusbheadset android.permission.BLUETOOTH_CONNECT
adb shell pm grant com.mi.btusbheadset android.permission.BLUETOOTH_SCAN
adb shell pm grant com.mi.btusbheadset android.permission.POST_NOTIFICATIONS
adb shell am start -n com.mi.btusbheadset/.MainActivity

# uid.system（需要设备自己的 platform 密钥，替换 app/platform.keystore 后）
adb install -r app/build/outputs/apk/systemuid/debug/app-systemuid-debug.apk
```

> `app/platform.keystore` 是 AOSP testkey（证书 SHA-256 `c8a2e9bc…`）。
> 零售机 / HyperOS 机器用自家 platform 密钥，签不上 `android.uid.system`，此时要么换成对应密钥，
> 要么把 `plain` 包做成 priv-app 并通过 `privapp-permissions` 白名单授予 `BLUETOOTH_PRIVILEGED`。

## 无系统特权时的辅助命令（root adb）

```bash
adb shell setprop bluetooth.profile.a2dp.sink.enabled true
adb shell setprop bluetooth.profile.avrcp.target.enabled true
adb shell settings put secure bluetooth_name MI-BT-Headset      # 重启蓝牙后名字不丢
adb shell cmd bluetooth_manager disable && adb shell cmd bluetooth_manager enable
adb shell am start -a android.bluetooth.adapter.action.REQUEST_DISCOVERABLE \
    --ei android.bluetooth.adapter.extra.DISCOVERABLE_DURATION 3600
```

## 使用步骤

1. 点「启用 A2DP Sink 角色」：写入
   `bluetooth.profile.a2dp.sink.enabled=true`、`bluetooth.profile.avrcp.target.enabled=true`，
   然后关闭并重新打开蓝牙，让 `AdapterService` 拉起 A2DP Sink profile。
2. 点「开始耳机广播」：设置本机名称 `MI-BT-Headset`、Class of Device `0x240404`（Wearable Headset），
   并置为「可连接 + 可发现」，同时请求 `BluetoothA2dpSink` profile proxy。
3. iPhone 蓝牙设置里选择 `MI-BT-Headset` 配对并播放；手机侧收到配对请求时自动确认。
4. 播放期间系统蓝牙栈（`a2dpsink.A2dpSinkService`）负责 SBC/AAC 解码并走媒体路由播放，
   本应用监听连接/播放状态、必要时把媒体音量提到可听范围，并列出当前音频输出设备。

如果系统属性写入被 SELinux 拒绝，可在 root/userdebug 设备上手工执行：

```bash
adb root
adb shell setprop bluetooth.profile.a2dp.sink.enabled true
adb shell setprop bluetooth.profile.avrcp.target.enabled true
adb shell cmd bluetooth_manager disable && adb shell cmd bluetooth_manager enable
```

## 取对端原始音频（btsnoop → 自己解码）

录整机混音（REMOTE_SUBMIX）那条路不行：数据被音量 ramp / 重采样 / 音效抹平了，做杂音检测要看**对端发出来的原始压缩帧**。
方案：抓 HCI snoop 日志，自己解析 AVDTP/RTP，再解码。

```bash
# 1. 开 full 模式（只改 persist 属性不够，蓝牙栈启动时才读，所以要重启蓝牙）
adb shell setprop persist.bluetooth.btsnooplogmode full
adb shell cmd bluetooth_manager disable && adb shell cmd bluetooth_manager enable
# 2. 播放有问题的音频
# 3. 拉日志
adb pull /data/misc/bluetooth/logs/ btsnoop/
# 4. 解出原始流 + WAV + 杂音指标
python3 tools/btsnoop_a2dp_dump.py btsnoop/btsnoop_hci_xxx.log -o /tmp/a2dp
```

输出：`*.aac`（bit-exact 压缩流）、`*.wav`（ffmpeg 解码）、`*.rtp.json`（每包 seq/ts/到达时间）、
`*.stats.json`（丢包 / 抖动 / 帧长）。杂音检测直接用后两个做时序分析，比看波形准。

链路要点：

| 层 | 取什么 | 注意 |
| --- | --- | --- |
| btsnoop | 全部 HCI ACL | 记录头 24 字节；`datalink=1002` 时数据首字节是 H4 包类型 |
| L2CAP | 信令 CID 1 学 PSM↔CID | AVDTP 信令通道和媒体通道 PSM 都是 0x19，要按"能不能解析成 RTP"再分 |
| AVDTP | `SET_CONFIGURATION` | body = ACP SEID + INT SEID + Capabilities；Media Codec 在 category `07` |
| RTP | 媒体通道 | 按 seq 排序容忍乱序；`seq` 缺号 = 丢包，`ts` 步长 = 每包采样数 |
| AAC | 载荷头 6 字节 + 一帧 | `47 fc 00 00 b0 90` 是 A2DP AAC 的载荷头，后面直接是 `raw_data_block`，**不是** ADTS/LATM，解码要自己包 ADTS 头 |

实测（HyperOS A2DP Sink + Galaxy Tab S8）：AAC-LC 48kHz 立体声，每包一帧 1024 采样，
载荷头 6 字节，包长 42~1002 字节随码率变。

### App 内操作（界面版）

「BT 空包分析」卡片就两个按钮，都不需要重启蓝牙：

```
[抓取 BT 空包]  [解析空包 / 分析音频]
     ↕ 点一下翻成「关闭 空包抓取」

  包数 丢包 抖动  |  时长 大小 电平
```

1. **抓取 BT 空包** = 开 full 抓包 + 清 BUFF + 记窗口起点
   - `persist.bluetooth.btsnooplogmode=full`
   - 删掉 `files/btsnoop/`、`files/a2dp/` 里的旧产物，清空界面指标
   - 记下日志当前长度当起点（日志是追加写的，等价于清空抓包缓冲区）
   - 按钮翻成「关闭 空包抓取」
2. 复现杂音
3. **关闭 空包抓取** = 落盘 + 关 full 抓包
   - 只把起点之后的包拷到 `files/btsnoop/`
   - `persist.bluetooth.btsnooplogmode=disabled`，回到截断日志省存储
   - 按钮翻回
4. **解析空包 / 分析音频** — 出「包数 / 丢包 / 抖动」+ 完整明细，
   原始帧存 `files/a2dp/a2dp_raw.aac`、解码结果存 `files/a2dp/a2dp_raw.wav`，
   并给出解码后 PCM 的电平：

   ```
   PCM 电平  RMS -28.9 dBFS   峰值 0.0 dBFS
   分段 RMS  -46.2 / -31.8 / -16.7 dBFS (min/p50/max)
   最响段    第 45 段 @ -16.7 dBFS
   RMS 曲线  ▆▆▆▆▆▆▆▆▆▇▆▆▆▆▆▆▆▆▆▆▆▆▆▆▆▇▅▆▅▅▆▆  (52 段 x 1000 ms)
   杂音检测  CutOFF 1  M1 0  M2 0  P1 3   (共 4 处)
   杂音明细  22.1830s~22.1837s P1(0.87) | 41.0502s~41.0509s CutOFF(0.62) | …
   ```

   峰值贴近 0 dBFS = 削波/爆音；曲线上的突刺是杂音、凹陷是断音。
   「杂音检测」是样本级严格模式检测（native），每条事件带起点~终点和置信度，见下节。

full 模式只在抓取窗口内开着，所以平时不占存储。抓取落盘时如果发现日志是
`btsnooz_*`（截断），会直接提示。

核心类（`core/snoop/`）：

| 文件 | 作用 |
| --- | --- |
| `Btsnoop.java` | btsnoop 文件读取（24 字节记录头，H4 首字节剥掉，截断检测） |
| `BtsnoopCapture.java` | 开 full 模式 + 从 `/data/misc/bluetooth/logs` 拷贝日志 |
| `A2dpStreamAnalyzer.java` | ACL→L2CAP→RTP 解析、AVDTP 认编码、杂音指标、提取压缩帧 |
| `AacWavDecoder.java` | ADTS 流经 `MediaCodec` 解成 PCM 写 WAV（在 `core/audio/`） |
| `SnoopActions.java` | 抓取/解析管线 + 状态持久化，界面按钮与对外广播共享 |

## MCP-API（对外广播接口）

`ActionReceiver`（`exported=true`）把界面上所有按钮开放成广播 action，供 MCP 工具 / 自动化脚本 /
外部测试框架驱动本 App。抓取状态持久化在 `shared_prefs/snoop_actions.xml`，
每次广播落在新进程（进程被杀）也不丢，与界面按钮完全互通（同一套 `core/snoop/SnoopActions` 管线）。

**组件**：`com.mi.btusbheadset/.ActionReceiver`
**结果回传**：`setResultData`（adb 直接可见；有序广播发送方可 `getResultData()`）+ logcat tag `BtUsbHeadsetAction`

### Action 列表

| Action 常量（= Intent action） | 对应按钮 | 输出 |
| --- | --- | --- |
| `com.mi.btusbheadset.action.ADVERTISE` | 开启耳机广播 | `200` |
| `com.mi.btusbheadset.action.ENABLE_SINK_ROLE` | 启用 A2DP Sink 角色（重启蓝牙） | `200` |
| `com.mi.btusbheadset.action.STOP_DISCOVERABLE` | 停止可发现 | `200` |
| `com.mi.btusbheadset.action.REFRESH` | 刷新状态 | `200` |
| `com.mi.btusbheadset.action.CLEAR_LOG` | 清空 | `200` |
| `com.mi.btusbheadset.action.SNOOP_CAPTURE` | 抓取 BT 空包（开关式） | `200` |
| `com.mi.btusbheadset.action.SNOOP_ANALYZE` | 解析空包 / 分析音频 | 四类杂音 info；**无杂音输出 `200`** |

**Extra**（仅 `SNOOP_CAPTURE`）：布尔 `com.mi.btusbheadset.action.ENABLED`
— `true` 只开启、`false` 只关闭（幂等，已是目标状态直接返回 `200`）；不带则与按钮一致开关式翻转。

### 输出契约

| 输出 | 含义 |
| --- | --- |
| `200` | `SNOOP_ANALYZE`：**无杂音**；其它 action：执行成功 |
| `CutOFF:0 M1:1 M2:2 P1:4 \| 1.7338s~1.7349s P1(0.77) \| …` | 有杂音：四类计数 + 每处事件 `起点~终点 标签(置信度)` |
| `ERROR: 先抓取 BT 空包` | 还没抓过包 |
| `ERROR: 没有解析出媒体流` | 抓取窗口里没有音频数据（≠ 无杂音，**不算通过**） |

### 调用方式

adb（`data="..."` 就是结果字符串）：

```bash
adb shell am broadcast -n com.mi.btusbheadset/.ActionReceiver \
    -a com.mi.btusbheadset.action.SNOOP_ANALYZE
# Broadcast completed: result=0, data="CutOFF:0 M1:1 M2:2 P1:4 | 1.7338s~1.7349s P1(0.77) | …"
# 无杂音：data="200"
```

logcat（适合结果超长）：

```bash
adb logcat -c && adb shell am broadcast -n com.mi.btusbheadset/.ActionReceiver \
    -a com.mi.btusbheadset.action.SNOOP_ANALYZE >/dev/null
adb logcat -d -s BtUsbHeadsetAction | tail -1
```

程序内（测试 APK / MCP 工具侧）用有序广播取返回值：

```java
context.sendOrderedBroadcast(intent, null, receiver, null, 0, null, null);
// receiver.onReceive 里 getResultData() 即结果字符串
```

### 完整自动化流程（抓 → 复现 → 关 → 解析）

每步之间杀进程也不影响（状态持久化）：

```bash
adb shell am broadcast -n com.mi.btusbheadset/.ActionReceiver \
    -a com.mi.btusbheadset.action.SNOOP_CAPTURE --ez com.mi.btusbheadset.action.ENABLED true
# … 在对端复现杂音 …
adb shell am broadcast -n com.mi.btusbheadset/.ActionReceiver \
    -a com.mi.btusbheadset.action.SNOOP_CAPTURE --ez com.mi.btusbheadset.action.ENABLED false
adb shell am broadcast -n com.mi.btusbheadset/.ActionReceiver \
    -a com.mi.btusbheadset.action.SNOOP_ANALYZE
```

判定通过：

```bash
out=$(adb shell am broadcast -n com.mi.btusbheadset/.ActionReceiver \
    -a com.mi.btusbheadset.action.SNOOP_ANALYZE | grep -o 'data=".*"' | sed 's/^data="//;s/"$//')
[ "$out" = "200" ] && echo "PASS: 无杂音" || echo "FAIL: $out"
```

首次安装需授权（否则蓝牙相关 action 不生效）：

```bash
adb shell pm grant com.mi.btusbheadset android.permission.BLUETOOTH_CONNECT
adb shell pm grant com.mi.btusbheadset android.permission.BLUETOOTH_SCAN
adb shell pm grant com.mi.btusbheadset android.permission.POST_NOTIFICATIONS
```

## 杂音检测（样本级，native）

上面「解析空包 / 分析音频」里的杂音统计是**样本级**检测：算法是 `AudioQualityDet_strict.py`
「严格模式」（低误报）的 C++/JNI 移植，语义逐条对齐（POP 5σ 离群、dy 必需、稳态门限、
离群票数 ≥ 2），四个标签：

| 标签 | 含义 | 判定 |
| --- | --- | --- |
| `CutOFF` | 截幅 / 连续相同样本 | 连续相同样本 ≥ 5、幅度 > 峰值/10、入口跳变 > 3e-3 |
| `M1` / `M2` | 3 连零填充 | 3 连零 + 邻端大样本（只报 M1/M2，不报 M1s/M2s/M0） |
| `P1` | POP 离群 | 1ms 滑窗 5σ 离群，且 dy 必须离群；稳态段（\|mean(dy)\| > \|mean(y)\|/10）跳过 |

每条事件给 `conf ∈ [0,1]` 置信度：P1 用事件窗内 y/dy/ddy 最大 σ 倍数，
CutOFF/零填充用跳变 dB 余量（每 +3dB ≈ +1σ），都过 Weibull 校准
`conf = 1 - exp(-((N-1)/3.9767)^0.53327)`。

Java 侧两个入口：

| 类 | 方法 | 输入 | 返回 |
| --- | --- | --- | --- |
| `NativeApi` | `DetectAudioPOP(pcm, off, len, sr, ch, bw)` | 多声道交错 PCM（bw = 2/3/4 字节采样，little-endian） | 列式事件表 `label/start/end/conf`，时刻为秒 |
| `core/audio/AudioQualityDetector` | `detectChannel(float[], sr)` / `detectChannelPcm16(short[], sr)` | 单声道归一化浮点 / 16bit PCM | 扁平 `[label, startSample, endSample, conf] × N`（样本下标） |

`PcmStats.add()` 每喂一段 PCM 就顺手跑一遍 `DetectAudioPOP`，把事件折算到整段时间轴，
界面汇总成：

```
杂音检测  CutOFF 1  M1 0  M2 0  P1 3   (共 4 处)
杂音明细  22.1830s~22.1837s P1(0.87) | 41.0502s~41.0509s CutOFF(0.62) | …
```

Python 参考实现可离线批量扫 WAV 目录（也用于和 native 结果对拍，依赖 `numpy` + `soundfile`）：

```bash
python3 app/src/main/cpp/AudioQualityDet_strict.py <WAV目录> [-o 报告.csv] [--workers N]
```

## 关键实现

`core/` 按功能模块划分：

```
core/
├── bluetooth/   蓝牙协议栈：广播、连接、profile、角色开关
│   ├── HeadsetController.java   广播/连接/播放状态机与 UI 状态文本
│   ├── A2dpSinkProfile.java     BluetoothA2dpSink profile proxy 反射封装(id 11)
│   ├── BtHidden.java            setScanMode / setClassOfDevice / enable 等隐藏 API
│   ├── SinkRoleEnabler.java     A2DP Sink / AVRCP Target 角色开关的系统属性
│   └── Cod.java                 Bluetooth Class of Device 常量与解析
├── snoop/       BT 空包：抓取、解析、杂音分析
│   ├── Btsnoop.java             btsnoop 记录读取
│   ├── BtsnoopCapture.java      full 模式开关 + 日志快照（含抓取窗口）
│   └── A2dpStreamAnalyzer.java  ACL→L2CAP→RTP→压缩帧 + 杂音指标
├── audio/       音频：采集、解码、输出、WAV、杂音统计
│   ├── AudioRoute.java          输出设备枚举、媒体音量纠正
│   ├── AacWavDecoder.java       ADTS AAC 经 MediaCodec 解成 PCM
│   ├── AudioQualityDetector.java 样本级杂音检测的 JNI 桥接（单声道 float / PCM16）
│   ├── PcmStats.java            PCM 电平（RMS / 峰值 / 分段曲线）+ 杂音事件累计
│   └── WavFile.java             16bit PCM 的 RIFF/WAVE 写入器
└── util/
    └── SysProp.java             SystemProperties 反射读写 + setprop / su 兜底
```

模块依赖是单向的：`bluetooth`/`snoop` → `util`，`bluetooth` → `audio`；`audio`、`util` 不依赖其他模块。

其余：

| 文件 | 作用 |
| --- | --- |
| `MainActivity.java` | 界面：广播控制、BT 空包分析 |
| `HeadsetService.java` | 前台服务（connectedDevice 类型）保持广播 |
| `BootReceiver.java` | 开机自启 |
| `ui/DiscView.java` | 唱片动效 |
| `NativeApi.java` | JNI 接口：`DetectAudioPOP` 多声道 PCM 杂音检测 |
| `app/src/main/cpp/btusbheadset.cpp` | 杂音检测算法 C++ 实现（`AudioQualityDet_strict.py` 的移植），编成 `libbtusbheadset.so` |
| `app/src/main/cpp/AudioQualityDet_strict.py` | Python 参考实现 / 离线批量扫描工具 |

## 测试

```bash
./gradlew :app:test        # JVM 单元测试，不需要设备
```

`app/src/test/` 覆盖 `PcmStats`（电平 + 杂音事件累计）、`WavFile`、`Cod`、
`A2dpStreamAnalyzer`（L2CAP/RTP 解析）的逻辑。

## 说明

- 只支持播放（A2DP Sink），不启 HFP/HSP，不做麦克风回传。
- 手机自己连 USB 耳机 / USB 蓝牙适配器 / 蓝牙耳机仍走系统正常音频路由，不会被本应用占用。
