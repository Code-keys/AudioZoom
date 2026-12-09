//
// Created by mi on 2026/6/12.
//

#ifndef KWS_SYSTEM_MODULE_QNN_H
#define KWS_SYSTEM_MODULE_QNN_H
/* ======================================================================== */
/**
   @file module_qnn.h

   Header file to implement QNN interface for CAPI module.
 */

/*==============================================================================
  Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
  SPDX-License-Identifier: BSD-3-Clause
==============================================================================*/

#ifndef MODULE_QNN_H_
#define MODULE_QNN_H_

#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <dlfcn.h>
#include "ar_defs.h"
#include "ar_msg.h"
#include "posal_memory.h"

#include "QnnGraph.h"
#include "QnnContext.h"
#include "QnnCommon.h"
#include "QnnTypes.h"
#include "QnnBackend.h"
#include "QnnError.h"

#include "QnnSystemContext.h"
#include "QnnContext.h"

#include "QnnLpaiGraph.h"
#include "QnnLpaiBackend.h"
#include "QnnInterface.h"
#include "QnnSystemInterface.h"
#include "QnnLpaiCommon.h"
#include "QnnCommon.h"

#ifdef __cplusplus
extern "C" {
#endif

// forward declaration of function in test_utils.c
size_t memscpy(void *dst, size_t dst_size, const void *src, size_t src_size);

#define MAX_MODEL_INOUT_COUNT 1
#define DUMMY_QNN_MODEL_ID 0x00001234

//Memory type selection based on LPI Flag
#if (FLAGS_LPI_MODE == 1)
#define DEFAULT_BUFFER_MEM_TYPE  QNN_LPAI_MEM_TYPE_TCM
#else
#define DEFAULT_BUFFER_MEM_TYPE QNN_LPAI_MEM_TYPE_DDR
#endif
#define SCRATCH_BUFFER_MEM_TYPE DEFAULT_BUFFER_MEM_TYPE
#define PERSISTENT_BUFFER_MEM_TYPE DEFAULT_BUFFER_MEM_TYPE
#define MODEL_BUFFER_MEM_TYPE DEFAULT_BUFFER_MEM_TYPE

typedef QnnError_Error_t  qnn_result_t;

/* Faster than real time processing request: multiples of 0.1 factors
 * Eg: 10 = 1.0, 23 = 2.3, 35 = 3.5, etc */
#define MLA_FTRT_RATIO 10

/* Number of frames per second
 * Eg: 100 = 10ms frame size */
#define MLA_FRAMES_PER_SECOND 100

/* Debug Defines */
/* Detection module debug message */
#define MQNN_MSG_PREFIX "module_qnn[0x%X]: "

#define MQNN_DBG(ID, xx_ss_mask, xx_fmt, ...) AR_MSG(xx_ss_mask, MQNN_MSG_PREFIX xx_fmt, ID, ##__VA_ARGS__)

/* Different macro for island debug messages, will be useful when
 * doing static integration via ADSP build */
#define MQNN_DBG_ISLAND(ID, xx_ss_mask, xx_fmt, ...) AR_MSG(xx_ss_mask, MQNN_MSG_PREFIX xx_fmt, ID, ##__VA_ARGS__)

typedef enum module_qnn_result
{
    MODULE_QNN_RET_SUCCESS = 0,
    MODULE_QNN_RET_FAIL,
    MODULE_QNN_RET_BAD_PARAM,
    MODULE_QNN_NULL_REF,
    MODULE_QNN_NOMEM,
    MODULE_QNN_RET_BAD_STATE,
} module_qnn_result_t;

typedef enum module_qnn_state
{
    MODULE_QNN_STATE_NULL = 0,
    MODULE_QNN_STATE_INIT,
    MODULE_QNN_STATE_MODEL_RVCD,
    MODULE_QNN_STATE_MODEL_LOADED,
    MODULE_QNN_STATE_READY,
} module_qnn_state_t;

typedef struct qnn_data_t
{
    QNN_INTERFACE_VER_TYPE lpai_interface;
    QNN_SYSTEM_INTERFACE_VER_TYPE qnn_system_interface;

    Qnn_BackendHandle_t backend_h;
    Qnn_ContextHandle_t context_h;
    QnnSystemContext_Handle_t qnn_system_context_h;

    uint8_t * binary_buffer;
    Qnn_ContextBinarySize_t binary_size;
    const QnnSystemContext_BinaryInfo_t * binary_info;

    Qnn_ApiVersion_t rt_ver;

    Qnn_GraphHandle_t graph_h;
    QnnSystemContext_GraphInfo_t * graph_info;

    uint32_t buffer_size_alignment;
    uint32_t buffer_start_addr_alignment;

    uint32_t heap_id;
    uint32_t mla_enable;
    uint32_t mla_supported;
    bool_t   is_model_persistent;
    module_qnn_state_t state;

    const char* graph_name;
    uint64_t binary_info_Size;

    uint8_t *scratch_mem;
    uint32_t scratch_mem_size;
    uint32_t scratch_mem_type;

    uint32_t persistent_mem_size;
    uint32_t persistent_mem_type;
    uint8_t* persistent_mem;

    size_t    input_count;
    size_t    output_count;

    Qnn_Tensor_t *input_tensors;
    Qnn_Tensor_t *output_tensors;

    uint32_t  input_tensors_size[MAX_MODEL_INOUT_COUNT];
    uint32_t  output_tensors_size[MAX_MODEL_INOUT_COUNT];

    uint32_t qnn_input_offset;

} qnn_data_t;


#define GET_MODULE_QNN_STATE(p_qnn_data) ((p_qnn_data)->state)
#define GET_MODULE_QNN_MODEL_SIZE(p_qnn_data) ((p_qnn_data)->model_size)


module_qnn_result_t module_qnn_init(qnn_data_t *p_qnn_data, uint32_t heap_id);
module_qnn_result_t module_qnn_set_persist_config(qnn_data_t *p_qnn_data, bool_t persistent);
module_qnn_result_t module_qnn_store_model(qnn_data_t *p_qnn_data, uint8_t *model_ptr, uint32_t model_size);
module_qnn_result_t module_qnn_load_model(qnn_data_t *p_qnn_data);
module_qnn_result_t module_qnn_store_and_load_model(qnn_data_t *p_qnn_data, uint8_t *model_ptr, uint32_t model_size);
module_qnn_result_t module_qnn_update_inout_tensors(qnn_data_t *p_qnn_data);
module_qnn_result_t module_qnn_execute(qnn_data_t *p_qnn_data,
                                       uint8_t *   input,
                                       uint32_t    input_len,
                                       uint8_t *   output,
                                       uint32_t    output_len);
module_qnn_result_t module_qnn_unload_model(qnn_data_t *p_qnn_data);
module_qnn_result_t module_qnn_unload_and_release_model(qnn_data_t *p_qnn_data);
module_qnn_result_t module_qnn_deinit(qnn_data_t *p_qnn_data);
module_qnn_result_t module_qnn_set_mla_affinity(qnn_data_t *p_qnn_data);
module_qnn_result_t module_qnn_set_client_perf_config(qnn_data_t *p_qnn_data);
module_qnn_result_t module_qnn_set_scratch_config(qnn_data_t * p_qnn_data, uint32_t * scratch_mem_size, uint8_t * scratch_mem);
module_qnn_result_t module_qnn_set_persistent_config(qnn_data_t * p_qnn_data, uint32_t * persistent_mem_size, uint8_t * persistent_mem);
module_qnn_result_t module_qnn_set_priority_config(qnn_data_t * p_qnn_data);

#ifdef __cplusplus
}
#endif

#endif /* MODULE_QNN_H_ */

#endif //KWS_SYSTEM_MODULE_QNN_H
