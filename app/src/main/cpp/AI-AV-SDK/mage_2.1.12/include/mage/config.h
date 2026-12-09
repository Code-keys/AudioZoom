/** @brief      : config header
 *  @file       : config.h
 *  @author     : duxinpeng@xiaomi.com
 *  @version    : 1.0.0
 *  @Copyright  : Copyright 2021 Xiaomi Mobile Software Co., Ltd. All Rights reserved.
 */

#ifndef MAGE_CONFIG_H__
#define MAGE_CONFIG_H__

// !!! WARNING !!! AUTO-GENERATED FILE!
//  PLEASE DO NOT MODIFY IT

#if !defined(ANDROID)
#  define ANDROID
#  define ANDROID_ABI          "arm64-v8a"
#  define ANDROID_STL          "c++_shared"
#  define ANDROID_PLATFORM     "android-23"
#endif // ANDROID

#define MAGE_ARM82

/* #undef MAGE_API_EXPORTS */
/* #undef MAGE_SHARED_LIBRARY */

#define MAGE_CXX_STANDARD_11

/* #undef MAGE_RELEASE */

#define MAGE_BUILD_HOST
/* #undef MAGE_BUILD_WIN */
/* #undef MAGE_BUILD_LINUX */
/* #undef MAGE_BUILD_EMBEDDED_LINUX */
#define MAGE_BUILD_ANDROID

/* #undef MAGE_BUILD_HEXAGON */
/* #undef MAGE_BUILD_XPLORER */
/* #undef MAGE_BUILD_XTENSA */

/* #undef MAGE_ENABLE_ASAN */

/* #undef MAGE_ENABLE_OPENCL */
/* #undef CL_TARGET_OPENCL_VERSION */
/* #undef CL_HPP_TARGET_OPENCL_VERSION */
/* #undef MAGE_ENABLE_HEXAGON */
/* #undef MAGE_ENABLE_XTENSA */

#define MAGE_ENABLE_NN
#define MAGE_ENABLE_NN_LITE
#endif // MAGE_CONFIG_H__
