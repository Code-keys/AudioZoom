//
// Created by mi on 2026/6/12.
//

#ifndef KWS_SYSTEM_MODULE_EAI_H
#define KWS_SYSTEM_MODULE_EAI_H

/* ======================================================================== */
/**
   @file module_eai_utils.h

   Header file to implement keyword detection.
 */

/*==============================================================================
  Copyright (c) 2020 Qualcomm Technologies, Inc.
  All rights reserved. Qualcomm Proprietary and Confidential.
==============================================================================*/

#ifndef MODULE_EAI_UTILS_H_
#define MODULE_EAI_UTILS_H_

#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "ar_defs.h"
#include "ar_msg.h"
#include "posal_memory.h"

#include "../../../../../../eai/runtime/v7/api/eai.h"

#ifdef __cplusplus
extern "C"
{
#endif

#ifndef FLAGS_USE_NPU
#define FLAGS_USE_NPU 1
#endif
#ifndef EAI_VERSION
#define EAI_VERSION 3
#endif

// forward declaration of function in test_utils.c
size_t memscpy(void* dst, size_t dst_size, const void* src, size_t src_size);

/* Configurable Macros */
#if (FLAGS_USE_NPU == 1)
#  define MLA_USAGE              1
#else // #if (FLAGS_USE_NPU == 1)
#  define MLA_USAGE              0
#endif // #if (FLAGS_USE_NPU == 1)

#define DEFAULT_SCRATCH_REUSE          1
#define DEFAULT_ENABLE_IO_BUF_REG      0

#define MAX_MODEL_INOUT_COUNT          1
#define DUMMY_EAI_MODEL_ID             0x00001234
#define DEFAULT_IO_MEMORY_ALIGNMENT    256

#define SCRATCH_BUFFER_ALIGNMENT       16
#define PERSISTENT_BUFFER_ALIGNMENT    16

/* Faster than real time processing request: multiples of 0.1 factors
 * Eg: 10 = 1.0, 23 = 2.3, 35 = 3.5, etc */
#define MLA_FTRT_RATIO 10

/* Number of frames per second
 * Eg: 100 = 10ms frame size */
#define MLA_FRAMES_PER_SECOND_XATX 5
#define MLA_FRAMES_PER_SECOND_CUSTOM 20

/* Debug Defines */
/* Detection module debug message */
#define MEAI_MSG_PREFIX "module_eai[0x%X]: "

#define MEAI_DBG(ID, xx_ss_mask, xx_fmt, ...) \
    AR_MSG(xx_ss_mask, MEAI_MSG_PREFIX xx_fmt, ID, ##__VA_ARGS__)

/* Different macro for island debug messages, will be useful when
 * doing static integration via ADSP build */
#define MEAI_DBG_ISLAND(ID, xx_ss_mask, xx_fmt, ...) \
      AR_MSG(xx_ss_mask, MEAI_MSG_PREFIX xx_fmt, ID, ##__VA_ARGS__)

typedef enum module_eai_result {
    MODULE_EAI_RET_SUCCESS = 0,
    MODULE_EAI_RET_FAIL,
    MODULE_EAI_RET_BAD_PARAM,
    MODULE_EAI_RET_NULL_REF,
    MODULE_EAI_RET_NOMEM,
    MODULE_EAI_RET_BAD_STATE,
} module_eai_result_t;

typedef enum module_eai_state {
    MODULE_EAI_STATE_NULL = 0,
    MODULE_EAI_STATE_INIT,
    MODULE_EAI_STATE_MODEL_RVCD,
    MODULE_EAI_STATE_MODEL_LOADED,
    MODULE_EAI_STATE_READY,
} module_eai_state_t;

typedef struct eai_data_t {

    uint32_t heap_id;
    eaih_t eaih;
    uint32_t mla_enable;
    uint32_t mla_supported;
    uint32_t init_flags;

    module_eai_state_t state;

    uint8_t *scratch_mem;
    uint32_t scratch_mem_size;
    uint32_t scratch_mem_type;

    uint8_t *persistent_mem;
    uint32_t persistent_mem_size;
    uint32_t persistent_mem_type;

    bool_t is_model_persistent;
    uint8_t *model;
    uint32_t model_size;

    size_t input_count;
    size_t input_size[MAX_MODEL_INOUT_COUNT];
    uint32_t input_type[MAX_MODEL_INOUT_COUNT];
    uint8_t *input_addr[MAX_MODEL_INOUT_COUNT];
    size_t output_count;
    size_t output_size[MAX_MODEL_INOUT_COUNT];
    uint32_t output_type[MAX_MODEL_INOUT_COUNT];
    uint8_t *output_addr[MAX_MODEL_INOUT_COUNT];
    eai_batch_info_t batch_info;
    eai_buffer_info_t inputs_buffer_info[MAX_MODEL_INOUT_COUNT];
    eai_buffer_info_t outputs_buffer_info[MAX_MODEL_INOUT_COUNT];

    uint32_t eai_input_offset;

    eai_mla_affinity_t mla_affinity_info;
} eai_data_t;

#define GET_MODULE_EAI_STATE(p_eai_data)  ((p_eai_data)->state)
#define GET_MODULE_EAI_MODEL_SIZE(p_eai_data)  ((p_eai_data)->model_size)


module_eai_result_t w_module_eai_init(eai_data_t *p_eai_data, uint32_t heap_id, uint32_t mla_usage, uint32_t reuse_scratch, uint8_t fps);
module_eai_result_t w_module_eai_set_persist_config(eai_data_t *p_eai_data, bool_t persistent);
module_eai_result_t w_module_eai_store_model(eai_data_t *p_eai_data, uint8_t *model_ptr, uint32_t model_size);
module_eai_result_t w_module_eai_load_model(eai_data_t *p_eai_data);
module_eai_result_t w_module_eai_store_and_load_model(eai_data_t *p_eai_data, uint32_t model_id, uint8_t *model_ptr, uint32_t model_size);
module_eai_result_t w_module_eai_update_inout_tensors(eai_data_t *p_eai_data);
module_eai_result_t w_module_eai_execute(eai_data_t *p_eai_data, uint8_t *input, uint32_t input_len, uint8_t *output, uint32_t output_len);
module_eai_result_t w_module_eai_unload_model(eai_data_t *p_eai_data);
module_eai_result_t w_module_eai_unload_and_release_model(eai_data_t *p_eai_data);
module_eai_result_t w_module_eai_deinit(eai_data_t *p_eai_data);

#ifdef __cplusplus
}
#endif

#endif /* MODULE_EAI_UTILS_H_ */



#endif //KWS_SYSTEM_MODULE_EAI_H
