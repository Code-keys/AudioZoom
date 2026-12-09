# Native build for libzerochat-jni.so — audio-only VoE stack of the legacy
# standalone WebRTC tree (stable r5300), built with NDK r26d clang.
#
# The WebRTC sources this compiles are vendored in ./webrtc/ — the audio
# closure copied out of the parent tree so the app is self-contained. The
# tree's per-directory Android.mk files are not usable (they include a
# missing android-webrtc.mk and link AOSP-only libs), so sources are listed
# explicitly here. Video is excluded entirely: no libyuv, no libvpx.

cmake_minimum_required(VERSION 3.10)
project(zerochat-jni C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 14)
add_compile_options(-w -fvisibility=hidden)

# ---------------------------------------------------------------------------
# Include root: the vendored tree lives at ./webrtc next to this file. In-tree
# sources use #include "webrtc/..."; symlink the vendored root as
# <build>/include_root/webrtc so those resolve exactly as they did against
# the full tree.
# ---------------------------------------------------------------------------
set(WEBRTC_SRC "${CMAKE_CURRENT_SOURCE_DIR}/webrtc")
if(NOT EXISTS "${WEBRTC_SRC}/voice_engine")
    message(FATAL_ERROR "WEBRTC_SRC resolved to ${WEBRTC_SRC}, which is not the vendored webrtc tree")
endif()
set(INCLUDE_ROOT "${CMAKE_CURRENT_BINARY_DIR}/include_root")
file(MAKE_DIRECTORY "${INCLUDE_ROOT}")
file(REMOVE "${INCLUDE_ROOT}/webrtc")   # stale link from a previous configure
file(CREATE_LINK "${WEBRTC_SRC}" "${INCLUDE_ROOT}/webrtc" SYMBOLIC)

include_directories(
        ${CMAKE_CURRENT_SOURCE_DIR}/libzt/

        "${INCLUDE_ROOT}"
        "${WEBRTC_SRC}"
        "${WEBRTC_SRC}/modules/interface"
        "${WEBRTC_SRC}/modules/audio_device/include"
        "${WEBRTC_SRC}/modules/audio_device/android"
        "${WEBRTC_SRC}/modules/audio_device/dummy"
        "${WEBRTC_SRC}/modules/audio_coding/main/interface"
        "${WEBRTC_SRC}/modules/audio_coding/neteq/interface"
        "${WEBRTC_SRC}/modules/audio_coding/neteq4/interface"
        "${WEBRTC_SRC}/modules/audio_coding/codecs/isac/main/interface"
        "${WEBRTC_SRC}/modules/audio_coding/codecs/isac/fix/interface"
        "${WEBRTC_SRC}/modules/audio_coding/codecs/ilbc/interface"
        "${WEBRTC_SRC}/modules/audio_coding/codecs/cng/include"
        "${WEBRTC_SRC}/modules/audio_coding/codecs/g711/include"
        "${WEBRTC_SRC}/modules/audio_coding/codecs/g722/include"
        "${WEBRTC_SRC}/modules/audio_coding/codecs/pcm16b/include"
        "${WEBRTC_SRC}/common_audio/resampler/include"
        "${WEBRTC_SRC}/common_audio/signal_processing/include"
        "${WEBRTC_SRC}/common_audio/vad/include"
        "${WEBRTC_SRC}/system_wrappers/interface"
        "${WEBRTC_SRC}/system_wrappers/source/spreadsortlib"
        "${WEBRTC_SRC}/modules/media_file/interface"
        "${WEBRTC_SRC}/modules/audio_conference_mixer/interface"
        "${WEBRTC_SRC}/modules/rtp_rtcp/interface"
        "${WEBRTC_SRC}/test/channel_transport")

add_definitions(
        -DWEBRTC_LINUX
        -DWEBRTC_ANDROID
        -DWEBRTC_ANDROID_OPENSLES
        -DWEBRTC_THREAD_RR
        -DWEBRTC_CLOCK_TYPE_REALTIME
        -DWEBRTC_NS_FLOAT
        -DNETEQ_VOICEENGINE_CODECS)
# WEBRTC_POSIX is derived from WEBRTC_ANDROID in typedefs.h.
# Deliberately NOT defined: WEBRTC_MODULE_UTILITY_VIDEO (no video),
# WEBRTC_AUDIOPROC_DEBUG_DUMP (no protobuf), WEBRTC_CODEC_OPUS* (no libopus).
if(ANDROID_ABI STREQUAL "armeabi-v7a")
    add_definitions(-DWEBRTC_ARCH_ARM -DWEBRTC_ARCH_ARM_V7)
endif()

# ---------------------------------------------------------------------------
# Sources. Paths relative to WEBRTC_SRC unless noted. Excluded everywhere:
# *_unittest*, test/ dirs, *_mips.c, all *.S and *_neon.* / *_sse*.c/cc
# (generic C fallbacks are used on every ABI).
# ---------------------------------------------------------------------------

# JNI glue (app-local copies of media_demo/jni, patched).
set(JNI_SRCS
        ${CMAKE_CURRENT_SOURCE_DIR}/jni/jni_helpers.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/jni/on_load.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/jni/voice_engine_jni.cc)

# system_wrappers/source (posix + android only)
set(WEBRTC_SRCS
        system_wrappers/source/aligned_malloc.cc
        system_wrappers/source/atomic32_posix.cc
        system_wrappers/source/clock.cc
        system_wrappers/source/condition_variable.cc
        system_wrappers/source/condition_variable_posix.cc
        system_wrappers/source/cpu_features.cc
        system_wrappers/source/cpu_features_android.c
        system_wrappers/source/cpu_info.cc
        system_wrappers/source/critical_section.cc
        system_wrappers/source/critical_section_posix.cc
        system_wrappers/source/data_log_c.cc
        system_wrappers/source/data_log_no_op.cc
        system_wrappers/source/event.cc
        system_wrappers/source/event_posix.cc
        system_wrappers/source/event_tracer.cc
        system_wrappers/source/file_impl.cc
        system_wrappers/source/list_no_stl.cc
        system_wrappers/source/logcat_trace_context.cc
        system_wrappers/source/logging.cc
        system_wrappers/source/rw_lock.cc
        system_wrappers/source/rw_lock_generic.cc
        system_wrappers/source/rw_lock_posix.cc
        system_wrappers/source/sleep.cc
        system_wrappers/source/sort.cc
        system_wrappers/source/thread.cc
        system_wrappers/source/thread_posix.cc
        system_wrappers/source/tick_util.cc
        system_wrappers/source/trace_impl.cc
        system_wrappers/source/trace_posix.cc
        system_wrappers/source/android/cpu-features.c

        # common_audio
        common_audio/audio_util.cc
        common_audio/resampler/push_resampler.cc
        common_audio/resampler/push_sinc_resampler.cc
        common_audio/resampler/resampler.cc
        common_audio/resampler/sinc_resampler.cc
        common_audio/vad/webrtc_vad.c
        common_audio/vad/vad_core.c
        common_audio/vad/vad_filterbank.c
        common_audio/vad/vad_gmm.c
        common_audio/vad/vad_sp.c

        # common_video — only the two libyuv-free files, needed by the
        # FilePlayer/FileRecorder interfaces in modules/utility.
        common_video/i420_video_frame.cc
        common_video/plane.cc

        # modules/rtp_rtcp/source
        modules/rtp_rtcp/source/bitrate.cc
        modules/rtp_rtcp/source/dtmf_queue.cc
        modules/rtp_rtcp/source/fec_receiver_impl.cc
        modules/rtp_rtcp/source/forward_error_correction.cc
        modules/rtp_rtcp/source/forward_error_correction_internal.cc
        modules/rtp_rtcp/source/producer_fec.cc
        modules/rtp_rtcp/source/receive_statistics_impl.cc
        modules/rtp_rtcp/source/rtcp_receiver.cc
        modules/rtp_rtcp/source/rtcp_receiver_help.cc
        modules/rtp_rtcp/source/rtcp_sender.cc
        modules/rtp_rtcp/source/rtcp_utility.cc
        modules/rtp_rtcp/source/rtp_format_vp8.cc
        modules/rtp_rtcp/source/rtp_header_extension.cc
        modules/rtp_rtcp/source/rtp_header_parser.cc
        modules/rtp_rtcp/source/rtp_packet_history.cc
        modules/rtp_rtcp/source/rtp_payload_registry.cc
        modules/rtp_rtcp/source/rtp_receiver_audio.cc
        modules/rtp_rtcp/source/rtp_receiver_impl.cc
        modules/rtp_rtcp/source/rtp_receiver_strategy.cc
        modules/rtp_rtcp/source/rtp_receiver_video.cc
        modules/rtp_rtcp/source/rtp_rtcp_impl.cc
        modules/rtp_rtcp/source/rtp_sender.cc
        modules/rtp_rtcp/source/rtp_sender_audio.cc
        modules/rtp_rtcp/source/rtp_sender_video.cc
        modules/rtp_rtcp/source/rtp_utility.cc
        modules/rtp_rtcp/source/ssrc_database.cc
        modules/rtp_rtcp/source/tmmbr_help.cc
        modules/rtp_rtcp/source/vp8_partition_aggregator.cc

        # pacing: referenced by rtp_sender.cc (paced_sender_->Enabled())
        modules/pacing/paced_sender.cc

        # audio codecs (no opus/amr/celt/g729/g722.1/gsmfr/speex — stubs in ACM)
        modules/audio_coding/codecs/cng/webrtc_cng.c
        modules/audio_coding/codecs/cng/cng_helpfuns.c
        modules/audio_coding/codecs/g711/g711.c
        modules/audio_coding/codecs/g711/g711_interface.c
        modules/audio_coding/codecs/g722/g722_encode.c
        modules/audio_coding/codecs/g722/g722_decode.c
        modules/audio_coding/codecs/g722/g722_interface.c
        modules/audio_coding/codecs/pcm16b/pcm16b.c

        # neteq4 core (C++ rewrite used by acm2)
        modules/audio_coding/neteq4/accelerate.cc
        modules/audio_coding/neteq4/audio_decoder.cc
        modules/audio_coding/neteq4/audio_decoder_impl.cc
        modules/audio_coding/neteq4/audio_multi_vector.cc
        modules/audio_coding/neteq4/audio_vector.cc
        modules/audio_coding/neteq4/background_noise.cc
        modules/audio_coding/neteq4/buffer_level_filter.cc
        modules/audio_coding/neteq4/comfort_noise.cc
        modules/audio_coding/neteq4/decision_logic.cc
        modules/audio_coding/neteq4/decision_logic_fax.cc
        modules/audio_coding/neteq4/decision_logic_normal.cc
        modules/audio_coding/neteq4/decoder_database.cc
        modules/audio_coding/neteq4/delay_manager.cc
        modules/audio_coding/neteq4/delay_peak_detector.cc
        modules/audio_coding/neteq4/dsp_helper.cc
        modules/audio_coding/neteq4/dtmf_buffer.cc
        modules/audio_coding/neteq4/dtmf_tone_generator.cc
        modules/audio_coding/neteq4/expand.cc
        modules/audio_coding/neteq4/merge.cc
        modules/audio_coding/neteq4/neteq.cc
        modules/audio_coding/neteq4/neteq_impl.cc
        modules/audio_coding/neteq4/normal.cc
        modules/audio_coding/neteq4/packet_buffer.cc
        modules/audio_coding/neteq4/payload_splitter.cc
        modules/audio_coding/neteq4/post_decode_vad.cc
        modules/audio_coding/neteq4/preemptive_expand.cc
        modules/audio_coding/neteq4/random_vector.cc
        modules/audio_coding/neteq4/rtcp.cc
        modules/audio_coding/neteq4/statistics_calculator.cc
        modules/audio_coding/neteq4/sync_buffer.cc
        modules/audio_coding/neteq4/timestamp_scaler.cc
        modules/audio_coding/neteq4/time_stretch.cc

        # acm1 (main/source) — AudioCodingModule::Create instantiates
        # acm1::AudioCodingModuleImpl which drives the legacy C NetEQ.
        modules/audio_coding/main/source/acm_amr.cc
        modules/audio_coding/main/source/acm_amrwb.cc
        modules/audio_coding/main/source/acm_celt.cc
        modules/audio_coding/main/source/acm_cng.cc
        modules/audio_coding/main/source/acm_codec_database.cc
        modules/audio_coding/main/source/acm_dtmf_detection.cc
        modules/audio_coding/main/source/acm_dtmf_playout.cc
        modules/audio_coding/main/source/acm_g722.cc
        modules/audio_coding/main/source/acm_g7221.cc
        modules/audio_coding/main/source/acm_g7221c.cc
        modules/audio_coding/main/source/acm_g729.cc
        modules/audio_coding/main/source/acm_g7291.cc
        modules/audio_coding/main/source/acm_generic_codec.cc
        modules/audio_coding/main/source/acm_gsmfr.cc
        modules/audio_coding/main/source/acm_ilbc.cc
        modules/audio_coding/main/source/acm_isac.cc
        modules/audio_coding/main/source/acm_neteq.cc
        modules/audio_coding/main/source/acm_opus.cc
        modules/audio_coding/main/source/acm_pcm16b.cc
        modules/audio_coding/main/source/acm_pcma.cc
        modules/audio_coding/main/source/acm_pcmu.cc
        modules/audio_coding/main/source/acm_red.cc
        modules/audio_coding/main/source/acm_resampler.cc
        modules/audio_coding/main/source/acm_speex.cc
        modules/audio_coding/main/source/audio_coding_module_impl.cc

        # acm2 helpers (acm2:: namespace; ACM Create pulls ACMCodecDB etc.)
        modules/audio_coding/main/acm2/acm_amr.cc
        modules/audio_coding/main/acm2/acm_amrwb.cc
        modules/audio_coding/main/acm2/acm_celt.cc
        modules/audio_coding/main/acm2/acm_cng.cc
        modules/audio_coding/main/acm2/acm_codec_database.cc
        modules/audio_coding/main/acm2/acm_dtmf_playout.cc
        modules/audio_coding/main/acm2/acm_g722.cc
        modules/audio_coding/main/acm2/acm_g7221.cc
        modules/audio_coding/main/acm2/acm_g7221c.cc
        modules/audio_coding/main/acm2/acm_g729.cc
        modules/audio_coding/main/acm2/acm_g7291.cc
        modules/audio_coding/main/acm2/acm_generic_codec.cc
        modules/audio_coding/main/acm2/acm_gsmfr.cc
        modules/audio_coding/main/acm2/acm_ilbc.cc
        modules/audio_coding/main/acm2/acm_isac.cc
        modules/audio_coding/main/acm2/acm_opus.cc
        modules/audio_coding/main/acm2/acm_pcm16b.cc
        modules/audio_coding/main/acm2/acm_pcma.cc
        modules/audio_coding/main/acm2/acm_pcmu.cc
        modules/audio_coding/main/acm2/acm_receiver.cc
        modules/audio_coding/main/acm2/acm_red.cc
        modules/audio_coding/main/acm2/acm_resampler.cc
        modules/audio_coding/main/acm2/acm_speex.cc
        modules/audio_coding/main/acm2/audio_coding_module.cc
        modules/audio_coding/main/acm2/audio_coding_module_impl.cc
        modules/audio_coding/main/acm2/call_statistics.cc
        modules/audio_coding/main/acm2/initial_delay_manager.cc
        modules/audio_coding/main/acm2/nack.cc

        # audio_conference_mixer
        modules/audio_conference_mixer/source/audio_conference_mixer_impl.cc
        modules/audio_conference_mixer/source/audio_frame_manipulator.cc
        modules/audio_conference_mixer/source/level_indicator.cc
        modules/audio_conference_mixer/source/time_scheduler.cc

        # audio_device: base + dummy + android (OpenSL ES path)
        modules/audio_device/audio_device_buffer.cc
        modules/audio_device/audio_device_generic.cc
        modules/audio_device/audio_device_impl.cc
        modules/audio_device/audio_device_utility.cc
        modules/audio_device/dummy/audio_device_dummy.cc
        modules/audio_device/dummy/audio_device_utility_dummy.cc
        modules/audio_device/android/audio_device_utility_android.cc
        modules/audio_device/android/audio_manager_jni.cc
        modules/audio_device/android/audio_record_jni.cc
        modules/audio_device/android/audio_track_jni.cc
        modules/audio_device/android/fine_audio_buffer.cc
        modules/audio_device/android/low_latency_event_posix.cc
        modules/audio_device/android/opensles_common.cc
        modules/audio_device/android/opensles_input.cc
        modules/audio_device/android/opensles_output.cc
        modules/audio_device/android/single_rw_fifo.cc

        # audio_processing: float NS, generic C (no sse2/neon/mips)
        modules/audio_processing/aec/echo_cancellation.c
        modules/audio_processing/aec/aec_core.c
        modules/audio_processing/aec/aec_rdft.c
        modules/audio_processing/aec/aec_resampler.c
        modules/audio_processing/aecm/echo_control_mobile.c
        modules/audio_processing/aecm/aecm_core.c
        modules/audio_processing/aecm/aecm_core_c.c
        modules/audio_processing/agc/analog_agc.c
        modules/audio_processing/agc/digital_agc.c
        modules/audio_processing/ns/noise_suppression.c
        modules/audio_processing/ns/ns_core.c
        modules/audio_processing/utility/delay_estimator.c
        modules/audio_processing/utility/delay_estimator_wrapper.c
        modules/audio_processing/utility/fft4g.c
        modules/audio_processing/utility/ring_buffer.c
        modules/audio_processing/audio_buffer.cc
        modules/audio_processing/audio_processing_impl.cc
        modules/audio_processing/echo_cancellation_impl.cc
        modules/audio_processing/echo_control_mobile_impl.cc
        modules/audio_processing/gain_control_impl.cc
        modules/audio_processing/high_pass_filter_impl.cc
        modules/audio_processing/level_estimator_impl.cc
        modules/audio_processing/noise_suppression_impl.cc
        modules/audio_processing/processing_component.cc
        modules/audio_processing/splitting_filter.cc
        modules/audio_processing/voice_detection_impl.cc

        # media_file
        modules/media_file/source/avi_file.cc
        modules/media_file/source/media_file_impl.cc
        modules/media_file/source/media_file_utility.cc

        # utility (no video files — WEBRTC_MODULE_UTILITY_VIDEO off)
        modules/utility/source/audio_frame_operations.cc
        modules/utility/source/coder.cc
        modules/utility/source/file_player_impl.cc
        modules/utility/source/file_recorder_impl.cc
        modules/utility/source/helpers_android.cc
        modules/utility/source/process_thread_impl.cc
        modules/utility/source/rtp_dump_impl.cc

        # voice_engine
        voice_engine/channel.cc
        voice_engine/channel_manager.cc
        voice_engine/dtmf_inband.cc
        voice_engine/dtmf_inband_queue.cc
        voice_engine/level_indicator.cc
        voice_engine/monitor_module.cc
        voice_engine/output_mixer.cc
        voice_engine/output_mixer_internal.cc
        voice_engine/shared_data.cc
        voice_engine/statistics.cc
        voice_engine/transmit_mixer.cc
        voice_engine/utility.cc
        voice_engine/voe_audio_processing_impl.cc
        voice_engine/voe_base_impl.cc
        voice_engine/voe_call_report_impl.cc
        voice_engine/voe_codec_impl.cc
        voice_engine/voe_dtmf_impl.cc
        voice_engine/voe_encryption_impl.cc
        voice_engine/voe_external_media_impl.cc
        voice_engine/voe_file_impl.cc
        voice_engine/voe_hardware_impl.cc
        voice_engine/voe_neteq_stats_impl.cc
        voice_engine/voe_network_impl.cc
        voice_engine/voe_rtp_rtcp_impl.cc
        voice_engine/voe_video_sync_impl.cc
        voice_engine/voe_volume_control_impl.cc
        voice_engine/voice_engine_impl.cc

        # test/channel_transport: raw POSIX UDP used by the JNI TransportImpl
        test/channel_transport/channel_transport.cc
        test/channel_transport/udp_socket_manager_posix.cc
        test/channel_transport/udp_socket_manager_wrapper.cc
        test/channel_transport/udp_socket_posix.cc
        test/channel_transport/udp_socket_wrapper.cc
        test/channel_transport/udp_transport_impl.cc)

# Anchor the hand-written relative entries to the vendored tree root.
# (Globbed sets below already yield absolute paths.)
list(TRANSFORM WEBRTC_SRCS PREPEND "${WEBRTC_SRC}/")

# Globbed C sets where the directory is single-platform homogeneous:
# signal_processing (generic C only) and ilbc / neteq (pure C dirs).
file(GLOB SPL_SRCS "${WEBRTC_SRC}/common_audio/signal_processing/*.c")
list(FILTER SPL_SRCS EXCLUDE REGEX "_mips\\.c$")
list(APPEND WEBRTC_SRCS ${SPL_SRCS})

file(GLOB ILBC_SRCS "${WEBRTC_SRC}/modules/audio_coding/codecs/ilbc/*.c")
list(APPEND WEBRTC_SRCS ${ILBC_SRCS})

file(GLOB ISAC_FIX_SRCS "${WEBRTC_SRC}/modules/audio_coding/codecs/isac/fix/source/*.c")
list(FILTER ISAC_FIX_SRCS EXCLUDE REGEX "_neon\\.c$")
list(APPEND WEBRTC_SRCS ${ISAC_FIX_SRCS})

file(GLOB ISAC_MAIN_SRCS "${WEBRTC_SRC}/modules/audio_coding/codecs/isac/main/source/*.c")
list(APPEND WEBRTC_SRCS ${ISAC_MAIN_SRCS})

file(GLOB NETEQ_SRCS "${WEBRTC_SRC}/modules/audio_coding/neteq/*.c")
list(APPEND WEBRTC_SRCS ${NETEQ_SRCS})

# ---------------------------------------------------------------------------
add_library(zerochat-jni SHARED
        jni/zt_jni.cpp
    ${JNI_SRCS} ${WEBRTC_SRCS}
)

# Several 2013-era C files rely on implicit declarations (pre-C99 style) for
# string.h/unistd.h entry points; clang 15+ (NDK r26d) makes that a hard error.
# Force-include the headers for all C sources instead of patching each file.
set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -include string.h -include unistd.h -D_GNU_SOURCE")
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -include cstring -include unistd.h")

target_link_libraries(zerochat-jni log OpenSLES m ${CMAKE_CURRENT_SOURCE_DIR}/libzt/libzt.so)
