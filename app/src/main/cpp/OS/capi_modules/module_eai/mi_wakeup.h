//
// Created by mi on 2026/6/12.
//

#ifndef KWS_SYSTEM_MI_WAKEUP_H
#define KWS_SYSTEM_MI_WAKEUP_H

// MIUI ADD: Audio_XiaoAi

#ifndef capi_mi_wakeup_I_H
#define capi_mi_wakeup_I_H

#ifdef CAPI_STANDALONE

#include "capi_util.h"
#include "ar_error_codes.h"
#else

#include "shared_lib_api.h" // for capi
#include "posal.h"
#include "capi_types.h"

#endif /* CAPI_STANDALONE */

// include files
#include "capi_fwk_extns_ecns.h"
#include "capi_fwk_extns_island.h"
#include "mi_wakeup.h"
#include "mi_wakeup_process.h"
#include "capi_mi_wakeup_imcl_utils.h"
#include "capi_intf_extn_data_port_operation.h"
#include "capi_intf_extn_imcl.h"
#include "capi_intf_extn_metadata.h"
#include "capi_mi_wakeup.h"
#include "imcl_dam_detection_api.h"
#include "stringl.h"
#include "st_buffering.h"
#include "module_eai.h"
#ifdef __cplusplus
extern "C" {
#endif
#include "mi_wakeup_dsp_api.h"
#ifdef __cplusplus
}
#endif

/* Debug log flags */
#define DETECTION_ENGINE_DEBUG

#define INVALID ((int32_t)(-1))

/* This module doesn't require any framework extensions. */
#define DETECTION_ENGINE_NUM_FWK_EXTENSIONS (0)

/* TODO: Update Frame size in msec*/
#define DETECTION_ENGINE_PROCESS_FRAME_SIZE_MS (10)

// Bandwidth numbers
/* TODO: These numbers must be profiled and assigned.*/
#define DETECTION_ENGINE_CODE_BW (0)
#define DETECTION_ENGINE_DATA_BW (0)

/* TODO: update appropriate KPPS value here */
//#define DETECTION_ENGINE_KPPS_REQUIREMENT 10000

/* TODO: update delay in usec*/
#define DETECTION_ENGINE_DEFAULT_DELAY_IN_US (0)

/* TODO: update no of detection client depending upon the usecase */
#define MAX_DETECTION_EVENT_CLIENTS (1)

/*TODO: recurring buffers info */
#define DETECTION_ENGINE_RECURRING_BUF_SIZE 64
#define DETECTION_ENGINE_RECURRING_BUFS_NUMS 2

/* Detection module debug message */
#define DE_MSG_PREFIX "capi_mi_wakeup[0x%X]: "
#define DE_DBG(ID, xx_ss_mask, xx_fmt, ...) AR_MSG(xx_ss_mask, DE_MSG_PREFIX xx_fmt, ID, ##__VA_ARGS__)

/*Deteciton event mode bit mask */
#define EVENT_INFO_CONFIDENNCE_LEVELS     0x00000001
#define EVENT_INFO_KEYWORD_INDICES        0x00000002
#define EVENT_INFO_DETECTION_TIMESTAMP    0x00000004
#define EVENT_INFO_FTRT_LENGTH            0x00000008

#define SAMPLING_RATE (16000)
#define BITS_PER_SAMPLE (16)
#define MI_WAKEUP_KPPS (10000)
#define MI_WAKEUP_DELAY (2000)

/* Capi media format event payload structure */
typedef struct capi_mi_wakeup_media_fmt_v2_t
{
    capi_set_get_media_format_t    header;
    capi_standard_data_format_v2_t format;
    uint16_t                       channel_type[CAPI_MAX_CHANNELS_V2];
} capi_mi_wakeup_media_fmt_v2_t;

/* Capi input port state structure */
typedef struct detection_input_port_info_t
{
    uint32_t                             port_index;
    bool_t                               is_media_fmt_received;
    capi_mi_wakeup_media_fmt_v2_t media_fmt;
} detection_input_port_info_t;

/* Structure to hold the recent keyword detection info */
typedef struct keyword_detection_info_t
{
    bool_t                     is_kw_detected;
    bool_t                     waiting_for_ftrt_len;
    confidence_level_info_t    confidence_levels;
    keyword_position_info_t    position;
    detection_timestamp_info_t timestamp;
    ftrt_data_info_t           ftrt_info;
} keyword_detection_info_t;

typedef struct detection_engine_sound_model_t {
    bool_t is_registered_persistent;
    uint32_t sound_model_size;
    void *sound_model_ptr;
} detection_engine_sound_model_t;

/* Module capi handle structure */
typedef struct capi_mi_wakeup_t
{
    const capi_vtbl_t *        vtbl_ptr;
    uint32_t                   miid;
    capi_event_callback_info_t cb_info;
    POSAL_HEAP_ID              heap_id;
    capi_port_num_info_t       num_port_info;
    bool_t                     is_enabled;
    bool_t                     is_calibration_received;
    bool_t                     is_library_init_done;

    uint32_t                   kpps;
    uint32_t                   delay_us;
    uint32_t                   process_counter; /* used only for debugging purpose. can be removed */
    uint32_t                   hist_buffer_duration_msec;
//mi wakeup struct start
    volatile bool_t*           xatx_start_flag;
    volatile bool_t*           xanzn_start_flag;
    volatile bool_t*           custom_start_flag;
    st_buffer_t*               cal_process_buffer;
    posal_mutex_t*             cal_feature_mutex;
    posal_thread_t*            process_thd_id;
    mivw_fft_params_t*         fft_params;
    mivw_feat_params_t*        feat_params;
    mivw_model_params_t*       model_params;
    eai_data_t*                xatx_eai_data;
    eai_data_t*                custom_eai_data;
    bool_t*                    is_dam_gate_on;
//mi wakeup struct end
    detection_engine_sound_model_t sound_model_info;
    keyword_detection_info_t       latest_detection_info;

    uint32_t                                  event_mode;
    uint32_t                                  event_payload_size;
    event_id_detection_engine_generic_info_t *event_payload_ptr;

    detection_input_port_info_t in_port_info[DETECTION_ENGINE_MAX_INPUT_PORTS];
    /* Input port info structure, currently applicable to one input port. */

    capi_register_event_to_dsp_client_v2_t reg_clients_info[MAX_DETECTION_EVENT_CLIENTS];
    /* KW detection clients registration info. has destination address and token for the events */

    uint32_t                   num_opened_ctrl_ports;
    detection_ctrl_port_info_t ctrl_port_info[DETECTION_ENGINE_MAX_CONTROL_PORTS];
    /* Control port info structure, currently applicable to one input port. */
} capi_mi_wakeup_t;

/********** Capi helper functions **************/
capi_err_t capi_mi_wakeup_handle_get_properties(capi_mi_wakeup_t *me, capi_proplist_t *proplist_ptr);
capi_err_t capi_mi_wakeup_handle_set_properties(capi_mi_wakeup_t *me, capi_proplist_t *proplist_ptr);
capi_err_t capi_populate_mi_wakeup_info_and_raise_event(capi_mi_wakeup_t *me_ptr);
bool_t capi_mi_wakeup_media_fmt_equal(capi_mi_wakeup_media_fmt_v2_t *media_fmt_1_ptr,
                                      capi_mi_wakeup_media_fmt_v2_t *media_fmt_2_ptr);
capi_err_t capi_mi_wakeup_init_util(capi_t *_pif, capi_proplist_t *init_set_properties);

/********** Library helper functions **************/
capi_err_t mi_wakeup_init_library(capi_mi_wakeup_t *me);
capi_err_t mi_wakeup_deinit_library(capi_mi_wakeup_t *me_ptr);

#endif /* capi_mi_wakeup_I_H */
// END Audio_XiaoAi


#endif //KWS_SYSTEM_MI_WAKEUP_H
