# ===================================================================================
#  The Mage makefile configuration file
#
#             ** File generated automatically, do not modify **
#
#  Usage from an external project:
#    At the beginning of your Android.mk, add these lines:
#
#    include $(Mage_INSTALL_PATH)/mk/Mage.mk
#
#    Then you can use the Mage library in your project.
#
#    LOCAL_STATIC_LIBRARIES := mage      # for static library
#
#    LOCAL_STATIC_LIBRARIES := mage_opencl_library  # for shared library if Mage_ENABLE_OPENCL is ON
#    LOCAL_SHARED_LIBRARIES := mage      # for shared library
#
#    This file will define the following variables:
#      - Mage_LIB                      : The Mage library name
#
#    Advanced variables:
#      - Mage_ANDROID_ABI              : Mage android abi, reserve
#      - Mage_ANDROID_PLATFORM         : Mage android platrorm, reserve
#      - Mage_ENABLE_ARM82             : Mage enable ARMv8.2 support
#      - Mage_ENABLE_OPENCL            : Mage enable OpenCL support
#      - Mage_SHARED_LIBRARY           : Use Mage as shared library
#      - Mage_INSTALL_PATH             : Mage location
#
# ===================================================================================

Mage_INSTALL_PATH := $(call my-dir)/..

Mage_ANDROID_ABI :=  arm64-v8a
Mage_ANDROID_PLATFORM := android-23
Mage_ENABLE_ARM82 := ON
Mage_ENABLE_OPENCL := OFF
Mage_SHARED_LIBRARY := OFF
Mage_LIB := mage

include $(CLEAR_VARS)
LOCAL_MODULE := mage
LOCAL_SRC_FILES := $(wildcard $(Mage_INSTALL_PATH)/lib/libmage.*)
LOCAL_EXPORT_C_INCLUDES := $(Mage_INSTALL_PATH)/include
LOCAL_EXPORT_LDLIBS := -llog

ifeq ($(Mage_ENABLE_OPENCL), ON)
    LOCAL_EXPORT_C_INCLUDES += $(Mage_INSTALL_PATH)/include/3rdparty/opencl
endif

ifeq ($(Mage_SHARED_LIBRARY), ON)
    include $(PREBUILT_SHARED_LIBRARY)
else
    include $(PREBUILT_STATIC_LIBRARY)
endif

ifeq ($(Mage_ENABLE_OPENCL), ON)
    ifeq ($(Mage_SHARED_LIBRARY), ON)
        include $(CLEAR_VARS)
        LOCAL_MODULE := mage_opencl_library
        LOCAL_SRC_FILES := $(Mage_INSTALL_PATH)/lib/libmage_opencl_library.a
        LOCAL_EXPORT_C_INCLUDES := $(Mage_INSTALL_PATH)/include/3rdparty/opencl
        include $(PREBUILT_STATIC_LIBRARY)
    endif
endif
