# cx_bundle 厂商 - 自定义音效架构解读文档

> 模块路径:`vendor/qcom/opensource/audio-hal/primary-hal/hal/effects/qcom-effects/cx_bundle`
> 对应 Gerrit:https://gerrit.pt.mioffice.cn/c/platform/hardware/qcom/audio-ar/+/10984842
> 本文档末尾附带本模块全部源码(Android.mk / CxBundleTypes.h / CxBundle.h / CxBundle.cpp / audio_effects_config.xml / AudioEffectClient.java)。

---

## 1. 模块定位

`cx_bundle` 是一个基于 **Android AIDL Audio Effect HAL** 的**自定义(第三方)音效示例**,对外注册名为 `cx_effect`。它演示了在高通(QTI)audio HAL 上新增一个 vendor 音效的完整链路:

- 在 `audio_effects.xml` 中注册一个 **effectProxy**(代理音效),由 SW / HW 两个子效果组成;
- SW 子效果是 CPU 侧 **pass-through(直通)** 处理(仅 `memcpy`,便于验证链路);
- HW 子效果是 **TUNNEL(隧道)** 模式,音频在 DSP 上处理,HAL 侧只做控制;
- 同时提供 Java 侧客户端封装,通过反射创建 effect 并挂载到 `AudioTrack` 的 audio session。

一句话:它不是做算法的音效,而是**打通"App → Framework → AudioFlinger → Effect HAL → vendor effect 库"全链路的脚手架/demo**,后续真实算法可替换 `effectProcessImpl()` 或下沉到 DSP。

---

## 2. 文件清单

| 文件 | 作用 |
|---|---|
| `CxBundleTypes.h` | 类型/常量层:4 个 UUID(type / proxy / SW / HW)、效果名、Flags、Descriptor 定义 |
| `CxBundle.h` | 声明 `CxBundle` 类,继承 AIDL 效果框架基类 `EffectImpl` |
| `CxBundle.cpp` | 实现:工厂入口(`createEffect`/`queryEffect`/`releaseEffect`)+ `CxBundle` 类方法 |
| `Android.mk` | 编译脚本,产出 `libcx_bundle.so`,安装到 `vendor/lib64/soundfx/` |
| `audio_effects_config.xml` | 效果注册配置(libraries/effects/postprocess/preprocess),含 `cx_effect` 的 effectProxy 条目 |
| `AudioEffectClient.java` | App 侧客户端示例,反射调用隐藏 API 创建并控制该 effect |
| `Build.md` | 调试/部署笔记(push 命令、排查日志 tag、配置 diff),非正式文档 |

---

## 3. 总体架构:一条音效的完整调用链

```
┌────────────────────────────────────────────────────────────────────────┐
│ App 进程 (Java)                                                         │
│   AudioEffectClient.java                                                │
│     反射 AudioEffect(UUID type, UUID uuid, priority, sessionId)         │
│     setEnabled(true) / setParameter() / command()                       │
└───────────────┬────────────────────────────────────────────────────────┘
                │ Binder (android.media.audiofx.IAudioEffect)
┌───────────────▼────────────────────────────────────────────────────────┐
│ audioserver: AudioFlinger                                                │
│   EffectChain / EffectModule / EffectHandle / EffectProxy               │
│   ├─ SW 子效果 ──► EffectHalAidl (CPU 侧处理链)                         │
│   └─ HW 子效果 ──► EffectHalAidl (TUNNEL, 控制通道,音频走 DSP offload)  │
└───────────────┬────────────────────────────────────────────────────────┘
                │ AIDL (android.hardware.audio.effect.IEffect)
┌───────────────▼────────────────────────────────────────────────────────┐
│ vendor 进程: effects HAL / effect factory                                │
│   解析 /vendor/etc/audio/sku_*/audio_effects.xml                        │
│   dlopen libcx_bundle.so → 调用 C 风格入口:                              │
│     createEffect(uuid, &instance)   ← 创建实例                           │
│     queryEffect(uuid, &descriptor)  ← 查询能力                           │
│     releaseEffect(uuid)             ← 释放                               │
└───────────────┬────────────────────────────────────────────────────────┘
                │
┌───────────────▼────────────────────────────────────────────────────────┐
│ libcx_bundle.so  (本模块)                                                │
│   CxBundle : EffectImpl                                                 │
│     getDescriptor / setParameterSpecific / getParameterSpecific          │
│     effectProcessImpl(in, out, samples)  ← EffectWorker 线程中执行       │
│     releaseContext / cleanUp                                            │
└────────────────────────────────────────────────────────────────────────┘
```

### 3.1 关键基类 `EffectImpl`

`CxBundle` 继承 `effect-impl/EffectImpl.h`(AOSP effect 框架公共实现,静态库 `libaudioeffecthal_base_impl_static` 提供)。基类负责:

- 实现 `IEffect` 的大部分 AIDL 方法(open/close/command/setParameter…);
- 管理 **EffectContext**(缓冲区、通道、采样率)与 **EffectWorker 线程**(异步处理循环);
- 把数据处理委托给子类覆写的 `effectProcessImpl(float* in, float* out, int samples)`。

子类只需要关心:Descriptor(能力声明)、参数(get/setParameterSpecific)、算法(process)、资源回收(releaseContext)。

---

## 4. UUID 与 effectProxy 设计(核心)

`CxBundleTypes.h` 定义了 4 个 UUID,各司其职:

| 常量 | UUID | 角色 |
|---|---|---|
| `kEFFECT_UUID_INITIALIZER` | `ec7178ec-e5e1-4432-a3f4-4657e6795210` | **type UUID**。AIDL 框架里 `Descriptor.id.type` 固定用它(相当于 `EFFECT_TYPE_NULL` 的占位类型,表示非标准音效类型) |
| `kCxEffectProxyUUID` | `19970602-abcd-abcd-8888-19970602abcd` | **代理 UUID**。App 按这个 UUID 创建 effect 时,AudioFlinger 的 EffectProxy 把它拆成 SW/HW 两个子效果;本库也直接服务该 UUID(走 SW 直通实现),使无 proxy 注册时仍可用 |
| `kCxEffectSwUUID` | `19970602-abcd-abcd-8888-abcd19970602` | **SW 子效果**,CPU 侧 insert 效果,pass-through 处理 |
| `kCxEffectHwUUID` | `19970602-abcd-abcd-8888-abcd19921101` | **HW 子效果**,TUNNEL 模式,仅控制,不占 CPU 处理 |

对应 `audio_effects_config.xml` 注册:

```xml
<effectProxy name="cx_effect" uuid="19970602-abcd-abcd-8888-19970602abcd">
    <libsw library="cx_bundle" uuid="19970602-abcd-abcd-8888-abcd19970602" type="ec7178ec-e5e1-4432-a3f4-4657e6795210"/>
    <libhw library="cx_bundle" uuid="19970602-abcd-abcd-8888-abcd19921101" type="ec7178ec-e5e1-4432-a3f4-4657e6795210"/>
</effectProxy>
```

- SW/HW **两个子效果都在同一个 `libcx_bundle.so` 里**(`library="cx_bundle"`),由 `createEffect()` 内部按 UUID 区分创建哪种实例;
- `type="ec7178ec-..."` 对应 `Descriptor.id.type`。

### 4.1 Flags 差异

```cpp
// SW:INSERT 类型,插在链尾,CPU 处理
static Flags kCxEffectSwFlags = {.type = Flags::Type::INSERT, .insert = Flags::Insert::LAST};

// HW:INSERT + TUNNEL(音频在 DSP 处理)+ offloadIndication(告知框架这是 offload 效果)
static Flags kCxEffectHwFlags = {.type = Flags::Type::INSERT,
                                 .insert = Flags::Insert::LAST,
                                 .hwAcceleratorMode = Flags::HardwareAccelerator::TUNNEL,
                                 .offloadIndication = true};
```

`Flags::HardwareAccelerator::TUNNEL` 是 HW 子效果的关键标记:框架对它不做 CPU 侧 `effectProcessImpl()` 调度,音频在 DSP(offload)通路上被处理,HAL 接口只承载控制命令(参数下发等)。

### 4.2 三个 C 入口(效果工厂 ABI)

效果 HAL 通过 `dlsym` 查找这三个 `extern "C"` 符号,是 vendor 库与框架的**契约接口**:

| 入口 | 职责 | 本实现 |
|---|---|---|
| `createEffect(uuid, &sp)` | 按 UUID 创建 `IEffect` 实例 | 校验 UUID → `SharedRefBase::make<CxBundle>(*uuid)` |
| `queryEffect(uuid, &desc)` | 查询效果能力 Descriptor | HW UUID 返回 HW 描述符;否则返回 SW 描述符,并把请求的 UUID 回填(proxy 别名场景) |
| `releaseEffect(uuid)` | 释放工厂侧资源 | 空实现(无全局资源) |

`CxBundle` 构造函数同样按 UUID 二分:HW UUID → HW 描述符/名字;**SW UUID 与 proxy UUID 共用 SW 直通实现**(注释明确:proxy 别名注册时也能工作)。

---

## 5. 数据处理路径

```
EffectWorker 线程 (EffectImpl 基类)
   │  从 EffectContext 输入缓冲取样本
   ▼
CxBundle::effectProcessImpl(float* in, float* out, int samples)
   │  memcpy(out, in, samples * sizeof(float));   ← pass-through
   │  return {STATUS_OK, samples, samples};       ← 状态/消耗/产出样本数
   ▼
写回 EffectContext 输出缓冲 → 下一环节(混音/DAC)
```

- 处理格式统一为 **float 交织样本**,`samples` 是总样本数(含所有通道);
- 当前为直通:证明整条链路打通后,可在此替换成真实算法(EQ、降噪、空间音频等);
- HW(TUNNEL)子效果不会走此路径——数据在 DSP 内流转。

---

## 6. 参数接口

`setParameterSpecific` / `getParameterSpecific` 均为空实现(直接返回 OK):**该 demo 无私有参数**。这是有意为之——先跑通创建/挂载/处理链路,参数协议留给后续扩展:

- Java 侧 `AudioEffectClient` 已预留 `setParam/getParam/command` 三条通道(反射 `AudioEffect` 的隐藏方法 `setParameter(int,int)`、`getParameter(int,int[])`、`command(int,byte[],byte[])`);
- native 侧扩展时,在 `CxBundleTypes.h` 增加 `Parameter::Specific` 的 union case 与参数 ID,覆写这两个方法即可。

---

## 7. 构建与部署

### 7.1 编译(Android.mk)

- 产物:`libcx_bundle.so`,`LOCAL_VENDOR_MODULE := true`,安装到 **`/vendor/lib64/soundfx/`**(`LOCAL_MODULE_RELATIVE_PATH := soundfx`);
- 静态链接 `libaudioeffecthal_base_impl_static`(EffectImpl/EffectWorker 等框架实现);
- 共享库/头文件走 `EFFECTS_DEFAULTS_SHARED_LIBRARIES` / `EFFECTS_DEFAULTS_HEADERS_LIBRARIES` 宏(由 effects 顶层 makefile 统一定义);
- `-Wall -Werror`,clang 编译。

### 7.2 注册配置

`audio_effects_config.xml`(以及兼容旧格式的 `audio_effects.conf`、平台的 `audio_effects.xml`)需:

1. `<libraries>` 增加 `<library name="cx_bundle" path="libcx_bundle.so"/>`;
2. `<effects>` 增加上文的 `<effectProxy name="cx_effect" ...>` 条目;
3. 配置文件部署位置(按平台 SKU):`/vendor/etc/audio/sku_sun/`、`/vendor/etc/audio/sku_kera/` 等。

### 7.3 快速部署/调试(摘自 Build.md)

```bash
# 推送 so
adb push out/target/product/darwin/vendor/lib64/soundfx/libcx_bundle.so /vendor/lib64/soundfx/
adb shell "chmod 644 /vendor/lib64/soundfx/libcx_bundle.so"

# 推送配置(先备份)
adb shell mv /vendor/etc/audio/sku_sun/audio_effects.xml /vendor/etc/audio/sku_sun/audio_effects.xml.bk
adb push audio_effects.xml /vendor/etc/audio/sku_sun/audio_effects.xml
adb push audio_effects_config.xml /vendor/etc/audio/sku_sun/audio_effects_config.xml
```

常见错误:`Cannot initialize effect engine for type: ec7178ec-... Error: -3`
→ 按 UUID 未注册/库未加载排查:

```bash
adb logcat | grep -E "could not create effect|getEffectDescriptor|no effects factory"
# 关注 tag: cx_effect | cx_bundle | AHAL_EffectFactoryQti | AudioEffect | EffectProxy
```

---

## 8. Java 客户端使用说明

`AudioEffectClient.java`(包名 `com.mi.kws_system.algoes`)要点:

1. **反射 4 参构造器** `AudioEffect(UUID type, UUID uuid, int priority, int sessionId)`(灰名单 `@UnsupportedAppUsage`),`type` 传硬编码的 `EFFECT_TYPE_NULL` 值(`ec7178ec-...`,与 native `kEFFECT_UUID_INITIALIZER` 一致),`uuid` 传 **proxy UUID** `19970602-...-19970602abcd`;
2. 需要**平台签名(platform key)**,否则 hidden API 反射可能被拦截;
3. `sessionId = AudioTrack.getAudioSessionId()` 挂到具体输出流,`0` 表示全局输出 mix;`priority` 高者获得控制权(`hasControl()`);
4. 异常语义:
    - `IllegalArgumentException` → UUID 未在 audio_effects.xml 注册;
    - `UnsupportedOperationException` → effect 库未加载;
5. 生命周期:`attach()` → `setParam/getParam/command` → `detach()`(先 `setEnabled(false)` 再 `release()`)。

---

## 9. 扩展指南(从 demo 到真实算法)

| 目标 | 改动点 |
|---|---|
| CPU 侧算法 | 替换 `CxBundle::effectProcessImpl()` 中的 memcpy;必要时在 `releaseContext()`/析构释放算法资源 |
| 私有参数 | `CxBundleTypes.h` 定义参数 ID;覆写 `setParameterSpecific/getParameterSpecific`;Java 侧走 `setParam`/`command` |
| DSP 侧算法 | HW 子效果(TUNNEL)保持框架不动,算法配置经 ACDB/参数通道下发到 DSP |
| 多实例隔离 | 状态放入 per-instance 成员(当前无状态);注意 EffectWorker 线程并发 |

---

# 附录:完整源码

## A. Android.mk

```makefile
LOCAL_PATH:= $(call my-dir)

include $(CLEAR_VARS)

LOCAL_MODULE:= libcx_bundle
LOCAL_VENDOR_MODULE := true
LOCAL_MODULE_RELATIVE_PATH := soundfx
LOCAL_MODULE_OWNER := qti

LOCAL_CLANG             := true
LOCAL_CFLAGS            += -Wall -Werror

LOCAL_SRC_FILES:= \
        CxBundle.cpp

LOCAL_STATIC_LIBRARIES := libaudioeffecthal_base_impl_static

LOCAL_SHARED_LIBRARIES:= \
        $(EFFECTS_DEFAULTS_SHARED_LIBRARIES)

LOCAL_HEADER_LIBRARIES:= $(EFFECTS_DEFAULTS_HEADERS_LIBRARIES)

include $(BUILD_SHARED_LIBRARY)
```

## B. CxBundleTypes.h

```cpp
/*
 * Copyright (C) 2026 The Android Open Source Project
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#pragma once

#include <aidl/android/hardware/audio/effect/BnEffect.h>
#include <string>

#include "effect-impl/EffectImpl.h"
#include "effect-impl/EffectUUID.h"

using aidl::android::hardware::audio::effect::Descriptor;
using aidl::android::hardware::audio::effect::Flags;

namespace aidl::qti::effects {

// This library implements the sub effects referenced by the "cx_effect"
// effectProxy entry of audio_effects.xml:
//   19970602-abcd-abcd-8888-abcd19970602  SW insert effect, pass-through
//                                         processing (memcpy)
//   19970602-abcd-abcd-8888-abcd19921101  HW tunnel effect, control only,
//                                         no processing on the CPU
// The proxy UUID 19970602-abcd-abcd-8888-19970602abcd is served by
// libcx_bundle.so as well (as the SW pass-through effect) so the effect keeps
// working when it is registered directly without a proxy.


// ec7178ec-e5e1-4432-a3f4-4657e6795210
static const AudioUuid kEFFECT_UUID_INITIALIZER = {
        static_cast<int32_t>(0xec7178ec), 0xe5e1, 0x4432, 0xa3f4,
        {0x46, 0x57, 0xe6, 0x79, 0x52, 0x10}};

// 19970602-abcd-abcd-8888-19970602abcd
static const AudioUuid kCxEffectProxyUUID = {
        static_cast<int32_t>(0x19970602), 0xabcd, 0xabcd, 0x8888,
        {0x19, 0x97, 0x06, 0x02, 0xab, 0xcd}};
// 19970602-abcd-abcd-8888-abcd19970602
static const AudioUuid kCxEffectSwUUID = {
        static_cast<int32_t>(0x19970602), 0xabcd, 0xabcd, 0x8888,
        {0xab, 0xcd, 0x19, 0x97, 0x06, 0x02}};
// 19970602-abcd-abcd-8888-abcd19921101
static const AudioUuid kCxEffectHwUUID = {
        static_cast<int32_t>(0x19970602), 0xabcd, 0xabcd, 0x8888,
        {0xab, 0xcd, 0x19, 0x92, 0x11, 0x01}};

static const std::string kCxEffectSwName = "cx_effect";
static const std::string kCxEffectHwName = "cx_effect hw";

static Flags kCxEffectSwFlags = {.type = Flags::Type::INSERT, .insert = Flags::Insert::LAST};

// Flags::HardwareAccelerator::TUNNEL marks the HW sub effect of the proxy:
// audio is handled on the DSP, the interface only controls the effect.
static Flags kCxEffectHwFlags = {.type = Flags::Type::INSERT,
                                 .insert = Flags::Insert::LAST,
                                 .hwAcceleratorMode = Flags::HardwareAccelerator::TUNNEL,
                                 .offloadIndication = true};

static const Descriptor kCxEffectSwDesc = {
        .common = {.id = {.type = kEFFECT_UUID_INITIALIZER, .uuid = kCxEffectSwUUID, .proxy = std::nullopt},
                   .flags = kCxEffectSwFlags,
                   .name = kCxEffectSwName,
                   .implementor = "AOSP"}};

static const Descriptor kCxEffectHwDesc = {
        .common = {.id = {.type = kEFFECT_UUID_INITIALIZER, .uuid = kCxEffectHwUUID, .proxy = std::nullopt},
                   .flags = kCxEffectHwFlags,
                   .name = kCxEffectHwName,
                   .implementor = "AOSP"}};

} // namespace aidl::qti::effects
```

## C. CxBundle.h

```cpp
/*
 * Copyright (C) 2026 The Android Open Source Project
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#pragma once

#include <aidl/android/hardware/audio/effect/BnEffect.h>
#include <memory>

#include "CxBundleTypes.h"
#include "effect-impl/EffectImpl.h"

namespace aidl::qti::effects {

// Pass-through effect instance: effectProcessImpl() copies the input samples
// to the output buffer unchanged.
class CxBundle final : public EffectImpl {
  public:
    CxBundle(const AudioUuid& uuid);
    ~CxBundle() {
        cleanUp();
    }

    ndk::ScopedAStatus getDescriptor(Descriptor* _aidl_return) override;

    ndk::ScopedAStatus setParameterSpecific(const Parameter::Specific& specific) override;
    ndk::ScopedAStatus getParameterSpecific(const Parameter::Id& id,
                                            Parameter::Specific* specific) override;

    std::string getEffectName() override { return *mEffectName; };

    RetCode releaseContext() override;

    IEffect::Status effectProcessImpl(float* in, float* out, int samples) override;
};

} // namespace aidl::qti::effects
```

## D. CxBundle.cpp

```cpp
/*
 * Copyright (C) 2026 The Android Open Source Project
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include <memory>
#include <string.h>
#define LOG_TAG "cx_effect"

#include <android-base/logging.h>

#include "CxBundle.h"

using aidl::android::hardware::audio::effect::Descriptor;
using aidl::android::hardware::audio::effect::IEffect;
using aidl::android::media::audio::common::AudioUuid;
using aidl::qti::effects::CxBundle;
using aidl::qti::effects::kCxEffectHwDesc;
using aidl::qti::effects::kCxEffectHwUUID;
using aidl::qti::effects::kCxEffectProxyUUID;
using aidl::qti::effects::kCxEffectSwDesc;
using aidl::qti::effects::kCxEffectSwUUID;

bool isUuidSupported(const AudioUuid* uuid) {
    return (*uuid == kCxEffectSwUUID || *uuid == kCxEffectHwUUID ||
            *uuid == kCxEffectProxyUUID);
}

extern "C" binder_exception_t createEffect(const AudioUuid* uuid,
                                           std::shared_ptr<IEffect>* instanceSpp) {
    if (uuid == nullptr || !isUuidSupported(uuid)) {
        LOG(ERROR) << __func__ << "uuid not supported";
        return EX_ILLEGAL_ARGUMENT;
    }
    if (instanceSpp) {
        *instanceSpp = ndk::SharedRefBase::make<CxBundle>(*uuid);
        LOG(DEBUG) << __func__ << " instance " << instanceSpp->get() << " created";
        return EX_NONE;
    } else {
        LOG(ERROR) << __func__ << " invalid input parameter!";
        return EX_ILLEGAL_ARGUMENT;
    }
}

extern "C" binder_exception_t queryEffect(const AudioUuid* uuid, Descriptor* _aidl_return) {
    if (uuid == nullptr || _aidl_return == nullptr || !isUuidSupported(uuid)) {
        LOG(ERROR) << __func__ << "uuid not supported";
        return EX_ILLEGAL_ARGUMENT;
    }
    if (*uuid == kCxEffectHwUUID) {
        *_aidl_return = kCxEffectHwDesc;
    } else {
        *_aidl_return = kCxEffectSwDesc;
        // report the requested UUID when created with the proxy UUID alias
        _aidl_return->common.id.uuid = *uuid;
    }
    return EX_NONE;
}

extern "C" binder_exception_t releaseEffect(const AudioUuid* uuid) {
    if (uuid == nullptr || !isUuidSupported(uuid)) {
        LOG(ERROR) << __func__ << "uuid not supported";
        return EX_ILLEGAL_ARGUMENT;
    }
    return EX_NONE;
}

namespace aidl::qti::effects {

CxBundle::CxBundle(const AudioUuid& uuid) {
    LOG(DEBUG) << __func__ << toString(uuid);
    if (uuid == kCxEffectHwUUID) {
        mDescriptor = &kCxEffectHwDesc;
        mEffectName = &kCxEffectHwName;
    } else {
        // SW sub effect and the proxy UUID alias share the pass-through impl
        mDescriptor = &kCxEffectSwDesc;
        mEffectName = &kCxEffectSwName;
    }
}

ndk::ScopedAStatus CxBundle::getDescriptor(Descriptor* _aidl_return) {
    LOG(VERBOSE) << __func__ << (*mDescriptor).toString();
    *_aidl_return = *mDescriptor;
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus CxBundle::setParameterSpecific(const Parameter::Specific& /*specific*/) {
    // this effect has no parameter
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus CxBundle::getParameterSpecific(const Parameter::Id& /*id*/,
                                                  Parameter::Specific* /*specific*/) {
    // this effect has no parameter
    return ndk::ScopedAStatus::ok();
}

RetCode CxBundle::releaseContext() {
    if (mImplContext) {
        mImplContext.reset();
    }
    return RetCode::SUCCESS;
}

// Processing method running in the EffectWorker thread: pass-through, the
// input samples are copied to the output buffer without modification.
IEffect::Status CxBundle::effectProcessImpl(float* in, float* out, int samples) {
    memcpy(out, in, samples * sizeof(float));
    return {STATUS_OK, samples, samples};
}

} // namespace aidl::qti::effects
```

## E. audio_effects_config.xml

```xml
<?xml version="1.0" encoding="UTF-8"?>
<!--
Copyright (c) 2023-2024 Qualcomm Innovation Center, Inc. All rights reserved.
SPDX-License-Identifier: BSD-3-Clause-Clear
-->
<audio_effects_conf version="2.0" xmlns="http://schemas.android.com/audio/audio_effects_conf/v2_0">

    <libraries>
        <library name="bundle" path="libbundleaidl.so"/>
        。。。
        <library name="ozoaidl" path="libozoaidl.so"/>
        <library name="miwns_processing" path="libmiwndnsprocessingaidl.so"/>
        <library name="misoundfx" path="libmisoundfx_aidl.so"/>
        <library name="mispatializer" path="libspatializeraidl.so"/>
        <library name="lvacfs_processing" path="liblvacfsprocessingaidl.so"/>
         <!--DOLBY DAP-->
        <library name="dap_hw" path="libhwdapaidl.so"/>
        <library name="dvl" path="libdlbvolaidl.so"/>
        <!--DOLBY SPATIALIZER-->
        <library name="spatializer" path="libswspatializeraidl.so"/>
        <!--DOLBY GAME-->
        <library name="gamedap" path="libswgamedapaidl.so"/>
        <library name="cx_bundle" path="libcx_bundle.so"/>
    </libraries>

    <effects>
        <effectProxy name="bassboost" uuid="14804144-a5ee-4d24-aa88-0002a5d5c51b">
            <libsw library="bundle" uuid="8631f300-72e2-11df-b57e-0002a5d5c51b"/>
            <libhw library="offload_bundle" uuid="2c4a8c24-1581-487f-94f6-0002a5d5c51b"/>
        </effectProxy>
        ...
        ...
        <effectProxy name="reverb_env_ins" uuid="b707403a-a1c1-4291-9573-0002a5d5c51b">
            <libsw library="reverb" uuid="c7a511a0-a3bb-11df-860e-0002a5d5c51b"/>
            <libhw library="offload_bundle" uuid="eb64ea04-973b-43d2-8f5e-0002a5d5c51b"/>
        </effectProxy>
        <effectProxy name="reverb_pre_aux" uuid="1b78f587-6d1c-422e-8b84-0002a5d5c51b">
            <libsw library="reverb" uuid="f29a1400-a3bb-11df-8ddc-0002a5d5c51b"/>
            <libhw library="offload_bundle" uuid="6987be09-b142-4b41-9056-0002a5d5c51b"/>
        </effectProxy>
        <effectProxy name="reverb_pre_ins" uuid="f3e178d2-ebcb-408e-8357-0002a5d5c51b">
            <libsw library="reverb" uuid="172cdf00-a3bc-11df-a72f-0002a5d5c51b"/>
            <libhw library="offload_bundle" uuid="aa2bebf6-47cf-4613-9bca-0002a5d5c51b"/>
        </effectProxy>
        <effectProxy name="visualizer" uuid="1d0a1a53-7d5d-48f2-8e71-27fbd10d842c">
            <libsw library="visualizer_sw" uuid="d069d9e0-8329-11df-9168-0002a5d5c51b"/>
            <libhw library="visualizer_hw" uuid="7a8044a0-1a71-11e3-a184-0002a5d5c51b"/>
        </effectProxy>
        <effect name="downmix" library="downmix" uuid="93f04452-e4fe-41cc-91f9-e475b6d1d69f"/>

        <effect name="noise_suppression" library="ozoaidl" uuid="7e384a3b-7850-4a64-a097-884250d8a737"/>
        <effect name="miwns" library="miwns_processing" uuid="7e384a3b-7850-4a64-a097-884250d8a837"/>
        <effect name="misoundfx" library="misoundfx" uuid="5b8e36a5-144a-4c38-b1d7-0002a5d5c51b"/>
        <effect name="mispatializer" library="mispatializer" uuid="bb8c97a8-cc6c-11ec-9d64-0242ac120002"/>
        <effect name="dap_hw" library="dap_hw" uuid="9d4921da-8225-4f29-aefa-39537a04bcaa"/>
        <effect name="dlb_music_listener" library="dvl" uuid="40f66c8b-5aa5-4345-8919-53ec431aaa98"/>
        <effect name="dlb_ring_listener" library="dvl" uuid="21d14087-558a-4f21-94a9-5002dce64bce"/>
        <effect name="dlb_alarm_listener" library="dvl" uuid="6aff229c-30c6-4cc8-9957-dbfe5c1bd7f6"/>
        <effect name="lvacfs" library="lvacfs_processing" uuid="7e384a3b-7850-4a64-a097-884250d8a838"/>
        <!--DOLBY SPATIALIZER-->
        <effect name="spatializer" library="spatializer" uuid="ccd4cf09-a79d-46c2-9aae-06a1698d6c8f"/>
        <!--DOLBY GAME-->
        <effect name="gamedap" library="gamedap" uuid="3783c334-d3a0-4d13-874f-0032e5fb80e2"/>
        <!--DOLBY END-->

        <effectProxy name="cx_effect" uuid="19970602-abcd-abcd-8888-19970602abcd">
            <libsw library="cx_bundle" uuid="19970602-abcd-abcd-8888-abcd19970602" type="ec7178ec-e5e1-4432-a3f4-4657e6795210"/>
            <libhw library="cx_bundle" uuid="19970602-abcd-abcd-8888-abcd19921101" type="ec7178ec-e5e1-4432-a3f4-4657e6795210"/>
        </effectProxy>
    </effects>

    <postprocess>
        <stream type="music">
            <!-- <apply effect="music_helper"/> -->
            <apply effect="dlb_music_listener"/>
        </stream>
        <!-- <stream type="ring">
            <apply effect="ring_helper"/>
        </stream>
        <stream type="alarm">
            <apply effect="alarm_helper"/>
        </stream>
        <stream type="voice_call">
            <apply effect="voice_helper"/>
        </stream>
        <stream type="notification">
            <apply effect="notification_helper"/>
        </stream> -->
    </postprocess>
    <preprocess>
        <stream type="voice_communication">
            <apply effect="aec"/>
            <apply effect="ns"/>
        </stream>
    </preprocess>
</audio_effects_conf>
```

## F. AudioEffectClient.java

```java
package com.mi.kws_system.algoes;

import android.media.audiofx.AudioEffect;
//import android.media.AudioDeviceAttributes;
import android.util.Log;

import java.lang.reflect.Constructor;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;
import java.util.UUID;

/**
 * 反射调用 @UnsupportedAppUsage 的 AudioEffect(UUID, UUID, int, int) 构造器，
 * 创建第三方 effect 并挂到 AudioTrack 的 audio session 上。
 * 需要平台签名（platform key），否则 hidden API 反射可能被拦。
 *
 * VENDOR-AOSP Code:  https://gerrit.pt.mioffice.cn/c/platform/hardware/qcom/audio-ar/+/10984842
 */
public class AudioEffectClient
{
    // VENDOR-AOSP Code:  https://gerrit.pt.mioffice.cn/c/platform/hardware/qcom/audio-ar/+/10984842
    // VENDOR-AOSP Code:  https://gerrit.pt.mioffice.cn/c/platform/hardware/qcom/audio-ar/+/10984842
    // VENDOR-AOSP Code:  https://gerrit.pt.mioffice.cn/c/platform/hardware/qcom/audio-ar/+/10984842

    private static final String  TAG = "CX_AudioEffect";

    // AudioEffect.EFFECT_TYPE_NULL 是 @TestApi，SDK 编译不可见，硬编码其值
    private static final UUID EFFECT_UUID_INITIALIZER =
            UUID.fromString("ec7178ec-e5e1-4432-a3f4-4657e6795210");

    // 第三方 effect 的 UUID（必须已注册在 /vendor/etc/audio_effects.xml）
    private static final UUID VENDOR_FX_UUID =
        UUID.fromString("19970602-abcd-abcd-8888-19970602abcd");

    private AudioEffect mEffect;
    private Method mSetParamInt;    // setParameter(int, int)
    private Method mGetParamInt;    // getParameter(int, int[])
    private Method mCommand;        // command(int, byte[], byte[])

    /** 供 native_process 初始化失败时区分：effect 库未加载 / UUID 不存在 */
    public static class EffectCreateException extends Exception {
        EffectCreateException(String msg, Throwable cause) { super(msg, cause); }
    }

    /**
     * @param sessionId AudioTrack.getAudioSessionId()，或 0 表示全局输出 mix
     * @param priority  控制权优先级，高者获得控制权（hasControl()）
     */
    public void attach(int sessionId, int priority) {
        if (mEffect != null) return;
        ListEffects();

        Log.d(TAG, "attach sessionId=" + sessionId + " to AOSP Effect");

        try {
            // 1. 反射 4 参构造器（@UnsupportedAppUsage, 灰名单）
            Constructor<AudioEffect> ctor = AudioEffect.class.getDeclaredConstructor(
                    UUID.class, UUID.class, int.class, int.class);
            ctor.setAccessible(true);

            // type 传 EFFECT_TYPE_NULL：三方 effect 一般只按 uuid 匹配
            // 若 xml 里声明了标准 type（如 EFFECT_TYPE_EQUALIZER）可传对应常量
            mEffect = ctor.newInstance(EFFECT_UUID_INITIALIZER, VENDOR_FX_UUID, priority, sessionId);
            // 2. 反射 setParameter/getParameter/command（也是 @hide）
            mSetParamInt = AudioEffect.class.getMethod("setParameter", int.class, int.class);
            mGetParamInt = AudioEffect.class.getMethod("getParameter", int.class,
                    int[].class);
            mCommand = AudioEffect.class.getMethod("command",
                    int.class, byte[].class, byte[].class);

            mEffect.setEnabled(true);

        } catch (NoSuchMethodException | IllegalAccessException e) {
            Log.e(TAG, "reflect AudioEffect failed", e);
        } catch (InvocationTargetException e) {
            // 构造器内部抛的异常被包装，拆出来看真实原因：
            //  IllegalArgumentException   -> "Effect type not supported" (UUID 未注册)
            //  UnsupportedOperationException -> "Effect library not loaded"
            Throwable cause = e.getCause() != null ? e.getCause() : e;
            Log.e(TAG, "create effect failed: " + cause, cause);
        } catch (InstantiationException e) {
            Log.e(TAG, "InstantiationException failed: " + e);
        }
    }

    /** 设置 int 型参数（三方 effect 的私有参数 id 问供应商要） */
    public int setParam(int paramId, int value) {
        Log.d(TAG, "setParam : " + paramId + " " + value);
        try {
            return (int) mSetParamInt.invoke(mEffect, paramId, value);
        } catch (Exception e) {
            throw new RuntimeException(e);
        }
    }

    /** 读 int 型参数 */
    public int getParam(int paramId) {
        Log.d(TAG, "getParam : " + paramId + " " );
        try {
            int[] out = new int[1];
            mGetParamInt.invoke(mEffect, paramId, out);
            return out[0];
        } catch (Exception e) {
            throw new RuntimeException(e);
        }
    }
    /** 发原始 effect_param_t 命令（多参数/byte[] 参数走这个） */
    public int command(int cmdCode, byte[] cmd, byte[] reply) {
        Log.d(TAG, "command : " + cmdCode + " " );
        try {
            return (int) mCommand.invoke(mEffect, cmdCode, cmd, reply);
        } catch (Exception e) {
            throw new RuntimeException(e);
        }
    }

    public void detach() {
        if (mEffect != null) {
            mEffect.setEnabled(false);
            mEffect.release();
            mEffect = null;
        }
    }

    public AudioEffect get() { return mEffect; }
    public boolean hasControl() { return mEffect != null && mEffect.hasControl(); }

    public void ListEffects(){
        for (AudioEffect.Descriptor d : AudioEffect.queryEffects()) {
            Log.d(TAG,d.name + "(" + d.toString()  + ")  type=" + d.type + " uuid=" + d.uuid);
        }
    }
}
```
