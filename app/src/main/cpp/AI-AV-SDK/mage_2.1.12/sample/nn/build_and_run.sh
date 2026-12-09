#!/bin/bash

build()
{
    # the install path of mage, you can change it to your own path
    Mage_DIR="${PWD}/../.."

    if [ ! -d ${Mage_DIR} ]; then
        echo "Please check the install path of mage"
        exit 0
    fi

    if [ -z ${ANDROID_NDK_ROOT} ]; then
        echo "Please set ANDROID_NDK_ROOT"
        exit 0
    fi

    mkdir build; cd build

    cmake -DMage_DIR=${Mage_DIR}/cmake \
          -DCMAKE_TOOLCHAIN_FILE=${ANDROID_NDK_ROOT}/build/cmake/android.toolchain.cmake \
          -DANDROID_ABI=arm64-v8a \
          -DANDROID_PLATFORM=android-23 \
          -DANDROID_STL=c++_shared \
          .. && make -j8 install

    cd ..
}

run()
{
    device_path=/data/local/tmp/mage
    data_path="<path-to-dataset>"

    adb shell mkdir -p ${device_path}

    adb push --sync $ANDROID_NDK_ROOT/toolchains/llvm/prebuilt/linux-x86_64/sysroot/usr/lib/aarch64-linux-android/libc++_shared.so ${device_path}
    adb push --sync ../../3rdparty/mnn/mnn2.7.1/cpu+gpu/libmnn_wrapper.so   ${device_path}
    
    adb push --sync ${data_path}                                            ${device_path}
    adb push --sync build/install/nn/sample_nn                              ${device_path}

    adb shell "cd ${device_path}; export LD_LIBRARY_PATH=./:/vendor/lib64/egl:$LD_LIBRARY_PATH; chmod +x sample_nn; ./sample_nn minn_mnn"
}

script_dir=$(cd "$(dirname "$0")"; pwd)
cd "${script_dir}"

# download dataset from url:
# https://cnbj1-fds.api.xiaomi.net/mage2-release/2.1.12/data.zip

build
run
