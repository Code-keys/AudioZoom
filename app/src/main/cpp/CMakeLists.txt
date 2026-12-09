cmake_minimum_required(VERSION 3.22.1)
project("kws_system" C CXX ASM)
enable_language( ASM )

# For Debug
set(DEBUG "
/home/mi/Android/android-ndk-r26d/./toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-addr2line \
        -Cfie ./app/build/intermediates/merged_native_libs/debug/out/lib/arm64-v8a/libkws_system.so 0000000000083d44
")

add_compile_options(-Wimplicit-function-declaration)

find_library( log-lib log )

include_directories( ./
        audiopop_s32

        AFE-DSP
        AFE-DSP/aec/
        AFE-DSP/anc/
        AFE-DSP/agc/
        AFE-DSP/vad/
        AFE-DSP/beam/
        AFE-DSP/doa/
        AFE-DSP/doa/src
        AFE-DSP/iir_resampler/

        ${CMAKE_CURRENT_SOURCE_DIR}/AI-AV-SDK/
        ${CMAKE_CURRENT_SOURCE_DIR}/AI-AV-SDK/FFT
        ${CMAKE_CURRENT_SOURCE_DIR}/AI-AV-SDK/iir
        ${CMAKE_CURRENT_SOURCE_DIR}/AI-AV-SDK/FFT/fftifft
        ${CMAKE_CURRENT_SOURCE_DIR}/AI-AV-SDK/FFT/fftw3
        ${CMAKE_CURRENT_SOURCE_DIR}/AI-AV-SDK/FFT/kiss_fft

        ${CMAKE_CURRENT_SOURCE_DIR}/AI-AV-SDK/OpenCV-3.4.20/include
        ${CMAKE_CURRENT_SOURCE_DIR}/AI-AV-SDK/ffmpeg/include

        ${CMAKE_CURRENT_SOURCE_DIR}/AI-AV-SDK/ncnn-20230517/include
        ${CMAKE_CURRENT_SOURCE_DIR}/AI-AV-SDK/tflite-2.9.0/include
        ${CMAKE_CURRENT_SOURCE_DIR}/AI-AV-SDK/onnxruntime-1.17.1
#        ${CMAKE_CURRENT_SOURCE_DIR}/AI-AV-SDK/onnxruntime-1.17.1/includes
        ${CMAKE_CURRENT_SOURCE_DIR}/AI-AV-SDK/sherpa-onnx-v1.12.14-linux-aarch64-jni/include
        ${CMAKE_CURRENT_SOURCE_DIR}/AI-AV-SDK/mage_2.1.12/include

        ${CMAKE_CURRENT_SOURCE_DIR}/sherpa_demos
        ${CMAKE_CURRENT_SOURCE_DIR}/speechenhance
        ${CMAKE_CURRENT_SOURCE_DIR}/seaAudio_mage
        ${CMAKE_CURRENT_SOURCE_DIR}/effect_det_onnx

        ${CMAKE_CURRENT_SOURCE_DIR}/PaddleOCR
        ${CMAKE_CURRENT_SOURCE_DIR}/yolov8_ncnn
        ${CMAKE_CURRENT_SOURCE_DIR}/face_detect_tflite
)

set(DSP_APPSRC

        AFE-DSP/IIR.cpp
        AFE-DSP/HRIR.cpp
        AFE-DSP/DRC.c
        AFE-DSP/DCR.c

        AFE-DSP/beam/anc_beam.c
        AFE-DSP/aec/classic_aec.c
        AFE-DSP/agc/agc_process.c
        AFE-DSP/doa/doa_fftw3.cpp
#        AFE-DSP/doa/doa_stream.c
#        AFE-DSP/doa/src/doa_core.c
#        AFE-DSP/doa/src/doa_fft.c
#        AFE-DSP/doa/doa_stream_demo.c

        AFE-DSP/aec/webrtc_aec.c
        AFE-DSP/anc/webrtc_ns.cpp
        AFE-DSP/anc/webrtc_ns_s16.cpp
        AFE-DSP/vad/webrtc_vad.c
        AFE-DSP/agc/webrtc_agc.c

        AI-AV-SDK//FFT/vFFT.c
        AI-AV-SDK//FFT/kiss_fft/kiss_fft.c
        AI-AV-SDK//FFT/kiss_fft/kiss_fftr.c
        AI-AV-SDK//FFT/fftifft/fft_ifft.c
        AI-AV-SDK//FFT/fftw3/stft_istft.c

        AI-AV-SDK/iir/Biquad.cpp
        AI-AV-SDK/iir/Butterworth.cpp
        AI-AV-SDK/iir/Cascade.cpp
        AI-AV-SDK/iir/ChebyshevI.cpp
        AI-AV-SDK/iir/ChebyshevII.cpp
        AI-AV-SDK/iir/Custom.cpp
        AI-AV-SDK/iir/PoleFilter.cpp
        AI-AV-SDK/iir/RBJ.cpp
)
set(AI_APPSRC
        #/mage_wrapper.cpp
        face_detect_tflite/face-detect.c
        effect_det_onnx/onnx_effect_det.cpp
        effect_det_onnx/onnx_infer.cpp
        effect_det_onnx/ort_infer.cpp
        speechenhance/deepfilternet.cpp
        yolov8_ncnn/ncnn_wrapper.h
)
set(SHERPA_APPSRC
        sherpa_demos/speech_enhance-gtcrn.c
        sherpa_demos/vprint-speaker_identification.c
        sherpa_demos/asr_whisper.cpp
        sherpa_demos/asr_wenet_ctc.cpp
        sherpa_demos/asr_wenet_ctc.c
        sherpa_demos/vad-ten.cpp
        sherpa_demos/kws_system.cpp
        sherpa_demos/kws_system.c
        sherpa_demos/kokoro-tts-zh-en.c

                ${CMAKE_CURRENT_SOURCE_DIR}/seaAudio_mage/RecordCnn.cpp
)

set(Mage_DIR ${CMAKE_CURRENT_SOURCE_DIR}/AI-AV-SDK/mage_2.1.12/cmake/ )
find_package(Mage REQUIRED)
#add_library(RecordCNN SHARED
#        ${CMAKE_CURRENT_SOURCE_DIR}/seaAudio_mage/RecordCnn.cpp
#)
#target_link_libraries(RecordCNN    PRIVATE
#        ${log-lib}
#        ${CMAKE_CURRENT_SOURCE_DIR}/AI-AV-SDK/mage_2.1.12/lib/libmage.so
#        ${CMAKE_CURRENT_SOURCE_DIR}/AI-AV-SDK/mage_2.1.12/3rdparty/libc++_shared.so
#)


include_directories( ${CMAKE_SOURCE_DIR}/PaddleOCR/ )
set(OCR_CV_SRC
        ${CMAKE_SOURCE_DIR}/PaddleOCR/ppocr_api.cpp
        ${CMAKE_SOURCE_DIR}/PaddleOCR/text_angle_cls.cpp
        ${CMAKE_SOURCE_DIR}/PaddleOCR/text_det.cpp
        ${CMAKE_SOURCE_DIR}/PaddleOCR/text_rec.cpp
)
set(OCR_CV_LIBS
        ${CMAKE_SOURCE_DIR}/AI-AV-SDK/OpenCV-3.4.20/${ANDROID_ABI}/libopencv_core.a
        ${CMAKE_SOURCE_DIR}/AI-AV-SDK/OpenCV-3.4.20/${ANDROID_ABI}/libopencv_highgui.a
        ${CMAKE_SOURCE_DIR}/AI-AV-SDK/OpenCV-3.4.20/${ANDROID_ABI}/libopencv_imgproc.a )




include_directories(
        OS/FreeRTOS/
        OS/FreeRTOS/include
        OS/FreeRTOS/KERNEL/include
        OS/FreeRTOS/KERNEL/portable/MemMang

        OS/FreeRTOS/KERNEL/portable/ThirdParty/GCC/Posix
)
set(RTOS_SRC
        OS/FreeRTOS/main_blink.c

        OS/FreeRTOS/KERNEL/event_groups.c
        OS/FreeRTOS/KERNEL/tasks.c
        OS/FreeRTOS/KERNEL/timers.c
        OS/FreeRTOS/KERNEL/list.c
        OS/FreeRTOS/KERNEL/queue.c
        OS/FreeRTOS/KERNEL/stream_buffer.c

        OS/FreeRTOS/KERNEL/portable/MemMang/heap_4.c

#        FreeRTOS/KERNEL/portable/GCC/ARM_CM3/port.c
#        FreeRTOS/KERNEL/portable/GCC/ARM_CM3/portasm.c

        OS/FreeRTOS/KERNEL/portable/ThirdParty/GCC/Posix/port.c
        OS/FreeRTOS/KERNEL/portable/ThirdParty/GCC/Posix/utils/wait_for_event.c
)
add_library(RTOS_LIBS SHARED ${RTOS_SRC} )




add_library(kws_system SHARED
        sharpa_jni_sw.cpp
        sharpa_jni_hw.cpp

        utils.cpp ring_buffer.cpp codec_audio.cpp

        audiopop_s32/detect_zero_padding_signal_fp_neon.c

        ${DSP_APPSRC}
        ${AI_APPSRC}
        ${SHERPA_APPSRC}
)
target_link_libraries(kws_system    PRIVATE
        ${log-lib}

        RTOS_LIBS

        ${Mage_LIBS}

        ${CMAKE_CURRENT_SOURCE_DIR}/AI-AV-SDK/FFT/fftw3/libfftw3.a

        ${CMAKE_CURRENT_SOURCE_DIR}/AI-AV-SDK/ffmpeg/libs/libavcodec.so
        ${CMAKE_CURRENT_SOURCE_DIR}/AI-AV-SDK/ffmpeg/libs/libavformat.so
        ${CMAKE_CURRENT_SOURCE_DIR}/AI-AV-SDK/ffmpeg/libs/libavutil.so
        ${CMAKE_CURRENT_SOURCE_DIR}/AI-AV-SDK/ffmpeg/libs/libswresample.so

        ${CMAKE_CURRENT_SOURCE_DIR}/AI-AV-SDK/tflite-2.9.0/arm64-v8a/libtensorflowlite_jni.so
        #  onnxruntime/libonnxruntime.so.1.16.0
        ${CMAKE_CURRENT_SOURCE_DIR}/AI-AV-SDK/sherpa-onnx-v1.12.14-linux-aarch64-jni/lib/libonnxruntime.so

        ${CMAKE_CURRENT_SOURCE_DIR}/AI-AV-SDK/sherpa-onnx-v1.12.14-linux-aarch64-jni/lib/libsherpa-onnx-c-api.so
        ${CMAKE_CURRENT_SOURCE_DIR}/AI-AV-SDK/sherpa-onnx-v1.12.14-linux-aarch64-jni/lib/libsherpa-onnx-cxx-api.so

        ${CMAKE_CURRENT_SOURCE_DIR}/AI-AV-SDK/mage_2.1.12/lib/libmage.so
        ${CMAKE_CURRENT_SOURCE_DIR}/AI-AV-SDK/mage_2.1.12/3rdparty/libc++_shared.so
        ${CMAKE_CURRENT_SOURCE_DIR}/AI-AV-SDK/mage_2.1.12/3rdparty/mace/mace1.1.1/cpu+gpu/libmace_wrapper.so
        ${CMAKE_CURRENT_SOURCE_DIR}/AI-AV-SDK/mage_2.1.12/3rdparty/mnn/mnn2.7.1/cpu+gpu/libmnn_wrapper.so

#        ${CMAKE_CURRENT_SOURCE_DIR}/mage_2.1.12/lib/libmemory_profiler.so

#        ${CMAKE_CURRENT_SOURCE_DIR}/mage_2.1.12/3rdparty/snpe/snpe2.33/libSnpeHtpPrepare.so
#        ${CMAKE_CURRENT_SOURCE_DIR}/mage_2.1.12/3rdparty/snpe/snpe2.33/libSnpeHtpV81Stub.so
#        ${CMAKE_CURRENT_SOURCE_DIR}/mage_2.1.12/3rdparty/snpe/snpe2.33/libSnpeHtpV73Stub.so
#        ${CMAKE_CURRENT_SOURCE_DIR}/mage_2.1.12/3rdparty/snpe/snpe2.33/libSNPE.so
)
