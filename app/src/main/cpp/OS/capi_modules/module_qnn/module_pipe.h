//
// Created by mi on 2026/6/12.
//

#ifndef KWS_SYSTEM_MODULE_PIPE_H
#define KWS_SYSTEM_MODULE_PIPE_H
/*==========================================================================
  Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
  SPDX-License-Identifier: BSD-3-Clause
 * =========================================================================*/

/*
 * @file capi_detection_eai_i.h
 *
 * capi detection eAI internal header file.
 */

/*==========================================================================
 * Edit History :
 * when                     who                      what,where,why
 *---------------        ----------------         -----------------------
 * =========================================================================*/

#ifndef CAPI_DETECTION_EAI_I_H
#define CAPI_DETECTION_EAI_I_H

#ifdef CAPI_STANDALONE

#include "capi_util.h"
#include "ar_error_codes.h"
#else

#include "shared_lib_api.h"
#include "posal.h"
#include "capi_types.h"
#include "stringl.h"
#endif /* CAPI_STANDALONE */

// include files
#include "detection_qnn_api.h"
#include "capi_detection_qnn.h"
#include "capi_fwk_extns_ecns.h"
#include "capi_intf_extn_data_port_operation.h"
#include "capi_intf_extn_imcl.h"
#include "capi_intf_extn_metadata.h"
#include "capi_detection_imcl_utils.h"
#include "imcl_dam_detection_api.h"
#include "module_qnn.h"

#ifdef __cplusplus
extern "C" {
#endif

#ifdef __cplusplus
}
#endif

/* Debug log flags */
#define DETECTION_QNN_DEBUG

#define INVALID ((int32_t)(-1))

/* This module doesn't require any framework extensions. */
#define DETECTION_QNN_NUM_FWK_EXTENSIONS (0)

/* TODO: Update Frame size in msec*/
#define DETECTION_QNN_PROCESS_FRAME_SIZE_MS (10)

// Bandwidth numbers
/* TODO: These numbers must be profiled and assigned.*/
#define DETECTION_QNN_CODE_BW (0)
#define DETECTION_QNN_DATA_BW (35 * 1000)

/* TODO: Approx value, update appropriately */
#define DETECTION_QNN_KPPS_REQUIREMENT (1300)

/* TODO: update delay in usec*/
#define DETECTION_QNN_DEFAULT_DELAY_IN_US (0)

/* TODO: update no of detection client depending upon the usecase */
#define MAX_DETECTION_EVENT_CLIENTS (1)

/*TODO: recurring buffers info */
#define DETECTION_QNN_RECURRING_BUF_SIZE 64
#define DETECTION_QNN_RECURRING_BUFS_NUMS 2

/* Detection module debug message */
#define DE_MSG_PREFIX "CAPI DETECTION QNN[0x%X]: "
#define DE_DBG(ID, xx_ss_mask, xx_fmt, ...) AR_MSG(xx_ss_mask, DE_MSG_PREFIX xx_fmt, ID, ##__VA_ARGS__)
#define DE_DBG_ISLAND(ID, xx_ss_mask, xx_fmt, ...) AR_MSG(xx_ss_mask, DE_MSG_PREFIX xx_fmt, ID, ##__VA_ARGS__)

/* Detection event mode bit mask */
#define EVENT_INFO_CONFIDENNCE_LEVELS 0x00000001

/* Framework Extension Event to trigger Island Exit */
#define FWK_EXTN_EVENT_ID_ISLAND_EXIT 0x0A001058

/* Capi media format event payload structure */
typedef struct capi_detection_qnn_media_fmt_v2_t
{
    capi_set_get_media_format_t    header;
    capi_standard_data_format_v2_t format;
    uint16_t                       channel_type[CAPI_MAX_CHANNELS_V2];
} capi_detection_qnn_media_fmt_v2_t;

/* Capi input port state structure */
typedef struct detection_input_port_info_t
{
    uint32_t                          port_index;
    bool_t                            is_media_fmt_received;
    capi_detection_qnn_media_fmt_v2_t media_fmt;
} detection_input_port_info_t;

/* Structure to hold the recent keyword detection info */
typedef struct keyword_detection_info_t
{
    bool_t                  is_kw_detected;
    confidence_level_info_t confidence_levels;
} keyword_detection_info_t;

typedef struct detection_qnn_global_persist_param_t
{
    bool_t                  is_register;
    bool_t                  is_persistent;
    capi_persistence_type_t mem_type;
    uint32_t                param_size;
    void *                  param_ptr;
} detection_qnn_global_persist_param_t;

/* Module capi handle structure */
typedef struct capi_detection_qnn_t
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

    detection_qnn_global_persist_param_t global_persist_param;
    keyword_detection_info_t             latest_detection_info;

    uint32_t                             event_mode;
    uint32_t                             event_payload_size;
    event_id_detection_engine_generic_info_t *event_payload_ptr;

    detection_input_port_info_t in_port_info[DETECTION_QNN_MAX_INPUT_PORTS];
    /* Input port info structure, currently applicable to one input port. */

    capi_register_event_to_dsp_client_v2_t reg_clients_info[MAX_DETECTION_EVENT_CLIENTS];
    /* KW detection clients registration info. has destination address and token for the events */

    uint32_t                   num_opened_ctrl_ports;
    detection_ctrl_port_info_t ctrl_port_info[DETECTION_QNN_MAX_CONTROL_PORTS];
    /* Control port info structure, currently applicable to one input port. */
    uint32_t threshold_in_bytes;

    uint32_t hist_buffer_duration_msec;
    //TODO: check if this is not needed we can remove this
    uint32_t pre_roll_duration_msec;

    /* qnn related parameters */
    qnn_data_t qnn_data;
} capi_detection_qnn_t;

/********** Capi helper functions **************/
capi_err_t capi_detection_qnn_handle_get_properties(capi_detection_qnn_t *me, capi_proplist_t *proplist_ptr);
capi_err_t capi_detection_qnn_handle_set_properties(capi_detection_qnn_t *me, capi_proplist_t *proplist_ptr);
capi_err_t capi_populate_detection_qnn_info_and_raise_event(capi_detection_qnn_t *me_ptr);
bool_t     capi_detection_qnn_media_fmt_equal(capi_detection_qnn_media_fmt_v2_t *media_fmt_1_ptr,
                                              capi_detection_qnn_media_fmt_v2_t *media_fmt_2_ptr);

/********** Library helper functions **************/
capi_err_t detection_qnn_init_library(capi_detection_qnn_t *me);
capi_err_t detection_qnn_deinit_library(capi_detection_qnn_t *me_ptr);

#endif /* CAPI_DETECTION_QNN_I_H */
#endif //KWS_SYSTEM_MODULE_PIPE_H
