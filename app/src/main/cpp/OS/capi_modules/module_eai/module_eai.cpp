//
// Created by mi on 2026/6/12.
//

#include "module_eai.h"

static uint32_t MLA_FRAMES_PER_SECOND=100;

//Memory type
#define SCRATCH_BUFFER_MEM_TYPE (POSAL_IS_ISLAND_HEAP_ID(p_eai_data->heap_id)?EAI_MEM_TYPE_TCM:EAI_MEM_TYPE_DDR)
#define PERSISTENT_BUFFER_MEM_TYPE (POSAL_IS_ISLAND_HEAP_ID(p_eai_data->heap_id)?EAI_MEM_TYPE_TCM:EAI_MEM_TYPE_DDR)
#define MODEL_BUFFER_MEM_TYPE (POSAL_IS_ISLAND_HEAP_ID(p_eai_data->heap_id)?EAI_MEM_TYPE_TCM:EAI_MEM_TYPE_DDR)

/* Create and initialize eAI util instance */
module_eai_result_t w_module_eai_init(eai_data_t *p_eai_data,
                                      uint32_t heap_id, uint32_t mla_usage, uint32_t reuse_scratch,
                                      uint8_t fps)
{
    if (!p_eai_data) {
        MEAI_DBG(p_eai_data, DBG_ERROR_PRIO, "Invalid input parameter");
        return MODULE_EAI_RET_NULL_REF;
    }

    if (MODULE_EAI_STATE_NULL != p_eai_data->state) {
        MEAI_DBG(p_eai_data, DBG_ERROR_PRIO,
                 "Cur state = %d, expected MODULE_EAI_STATE_NULL",
                 p_eai_data->state);
        return MODULE_EAI_RET_BAD_STATE;
    }

    memset(p_eai_data, 0x00, sizeof(eai_data_t));

    p_eai_data->heap_id = heap_id;
    p_eai_data->mla_enable = mla_usage;

    MLA_FRAMES_PER_SECOND = fps;

    MEAI_DBG(p_eai_data, DBG_ERROR_PRIO, "Received mla_enable = %d",
             p_eai_data->mla_enable);

    p_eai_data->init_flags |= POSAL_IS_ISLAND_HEAP_ID(p_eai_data->heap_id)?EAI_INIT_FLAGS_LPI:0;

    /* Update state to initialized */
    p_eai_data->state = MODULE_EAI_STATE_INIT;

    MEAI_DBG(p_eai_data, DBG_HIGH_PRIO, "Initialized successfully");

    return MODULE_EAI_RET_SUCCESS;
}

module_eai_result_t w_module_eai_set_persist_config(eai_data_t *p_eai_data,
                                                    bool_t persistent)
{
    module_eai_result_t result = MODULE_EAI_RET_SUCCESS;

    if (!p_eai_data) {
        MEAI_DBG(p_eai_data, DBG_ERROR_PRIO, "Invalid input parameter");
        return MODULE_EAI_RET_NULL_REF;
    }

    if (MODULE_EAI_STATE_INIT != p_eai_data->state) {
        MEAI_DBG(p_eai_data, DBG_ERROR_PRIO,
                 "Cur state = %d, expected MODULE_EAI_STATE_INIT",
                 p_eai_data->state);
        return MODULE_EAI_RET_BAD_STATE;
    }

    p_eai_data->is_model_persistent = persistent;

    MEAI_DBG(p_eai_data, DBG_HIGH_PRIO,
             "Set model persistent to %d", p_eai_data->is_model_persistent);

    return result;
}

static module_eai_result_t w_module_eai_get_eai_port_info(
        eai_data_t *p_eai_data, uint32_t input_or_output,
        size_t *count, size_t *sizes)
{
    EAI_RESULT eai_result = EAI_SUCCESS;
    eai_ports_info_t ports_info;
    eai_tensor_size_info_t tensor_size_info;

    ports_info.input_or_output = input_or_output;
    ports_info.size = 0;
    *count = 0;

    eai_result = eai_get_property(p_eai_data->eaih,
                                  EAI_PROP_PORTS_NUM, &ports_info);
    if (eai_result != EAI_SUCCESS) {
        MEAI_DBG(p_eai_data, DBG_ERROR_PRIO,
                 "Fail to get eai property EAI_PROP_PORTS_NUM(%d)",
                 EAI_PROP_PORTS_NUM);
        return MODULE_EAI_RET_FAIL;
    }

    if (ports_info.size > MAX_MODEL_INOUT_COUNT) {
        MEAI_DBG(p_eai_data, DBG_ERROR_PRIO,
                 "Invalid port num received %u(Max allowed %u)",
                 ports_info.size, MAX_MODEL_INOUT_COUNT);
        return MODULE_EAI_RET_FAIL;
    }

    MEAI_DBG(p_eai_data, DBG_HIGH_PRIO,
             "%s port count is %d",
             input_or_output?"Output":"Input", ports_info.size);
    *count = ports_info.size;

    for (uint32_t i = 0; i < *count; i++) {
        tensor_size_info.input_or_output = input_or_output;
        tensor_size_info.index = (uint32_t)i;
        tensor_size_info.size = 0;
        eai_result = eai_get_property(p_eai_data->eaih,
                                      EAI_PROP_TENSOR_SIZE_INFO, &tensor_size_info);
        if (eai_result != EAI_SUCCESS)
        {
            MEAI_DBG(p_eai_data, DBG_ERROR_PRIO,
                     "Fail to get eai property EAI_PROP_TENSOR_SIZE_INFO(%d)",
                     EAI_PROP_TENSOR_SIZE_INFO);
            return MODULE_EAI_RET_FAIL;
        }
        sizes[i] = tensor_size_info.size;
        MEAI_DBG(p_eai_data, DBG_HIGH_PRIO, "%s Tensor %d, size = %d",
                 input_or_output?"Output":"Input", i, tensor_size_info.size);
    }

    return MODULE_EAI_RET_SUCCESS;
}

module_eai_result_t reset_input_output_info(eai_data_t *p_eai_data)
{
    EAI_RESULT eai_result = EAI_SUCCESS;
    module_eai_result_t result = MODULE_EAI_RET_SUCCESS;

    memset(p_eai_data->input_size, 0x00, sizeof(p_eai_data->input_size));
    memset(p_eai_data->input_type, 0x00, sizeof(p_eai_data->input_type));
    memset(p_eai_data->inputs_buffer_info, 0x00,
           sizeof(p_eai_data->inputs_buffer_info));
    memset(p_eai_data->output_size, 0x00, sizeof(p_eai_data->output_size));
    memset(p_eai_data->output_type, 0x00, sizeof(p_eai_data->output_type));
    memset(p_eai_data->outputs_buffer_info, 0x00,
           sizeof(p_eai_data->outputs_buffer_info));
    memset(&(p_eai_data->batch_info), 0x00, sizeof(eai_batch_info_t));

    for (int i = 0; i < p_eai_data->input_count; i++) {
        if (p_eai_data->input_addr[i]) {
            posal_memory_aligned_free(p_eai_data->input_addr[i]);
            p_eai_data->input_addr[i] = NULL;
        }
    }
    for (int i = 0; i < p_eai_data->output_count; i++) {
        if (p_eai_data->output_addr[i]) {
            posal_memory_aligned_free(p_eai_data->output_addr[i]);
            p_eai_data->output_addr[i] = NULL;
        }
    }

    p_eai_data->input_count = 0;
    p_eai_data->output_count = 0;

    bail:
    return result;
}

module_eai_result_t w_module_eai_update_inout_tensors(eai_data_t *p_eai_data)
{
    size_t i;
    eai_tensor_info_t tensor_info;
    EAI_RESULT eai_result = EAI_SUCCESS;
    module_eai_result_t result = MODULE_EAI_RET_SUCCESS;

    if (!p_eai_data) {
        MEAI_DBG(p_eai_data, DBG_ERROR_PRIO, "Invalid input parameter");
        return MODULE_EAI_RET_NULL_REF;
    }

    // Get number of input ports and their sizes
    result = w_module_eai_get_eai_port_info(p_eai_data, 0,
                                            &(p_eai_data->input_count), p_eai_data->input_size);
    if (result != MODULE_EAI_RET_SUCCESS) {
        MEAI_DBG(p_eai_data, DBG_ERROR_PRIO,
                 "Fail to get Input port details, error %d", result);
        result = MODULE_EAI_RET_FAIL;
        goto bail;
    }

    // Get each input tensor information
    tensor_info.input_or_output = 0;
    for (i = 0; i < p_eai_data->input_count; i++) {
        tensor_info.index = (uint32_t) i;

        eai_result = eai_get_property(p_eai_data->eaih,
                                      EAI_PROP_TENSOR_INFO, &tensor_info);
        if (eai_result != EAI_SUCCESS) {
            MEAI_DBG(p_eai_data, DBG_ERROR_PRIO,
                     "Fail to get eai property EAI_PROP_TENSOR_INFO(%d)",
                     EAI_PROP_TENSOR_INFO);
            result = MODULE_EAI_RET_FAIL;
            goto bail;
        }
        p_eai_data->input_type[i] = tensor_info.element_type;
        p_eai_data->input_addr[i] = tensor_info.address;

        MEAI_DBG(p_eai_data, DBG_HIGH_PRIO, "%s Tensor %d Info:",
                 tensor_info.input_or_output?"Output":"Input", tensor_info.index);
        MEAI_DBG(p_eai_data, DBG_HIGH_PRIO, "  Tensor address      : 0x%08p",
                 tensor_info.address);
        MEAI_DBG(p_eai_data, DBG_HIGH_PRIO, "  Tensor element_type : %u",
                 tensor_info.element_type);
        MEAI_DBG(p_eai_data, DBG_HIGH_PRIO, "  Tensor tensor_size  : %u",
                 tensor_info.tensor_size);
        MEAI_DBG(p_eai_data, DBG_HIGH_PRIO, "  Tensor num_dims     : %u",
                 tensor_info.num_dims);
        for (int j = 0; j < tensor_info.num_dims; j++) {
            MEAI_DBG(p_eai_data, DBG_HIGH_PRIO, "    [%d] dim %u, stride %u",
                     j, tensor_info.dims[j], tensor_info.stride[j]);
        }
    }

    // Get number of output ports and their sizes
    result = w_module_eai_get_eai_port_info(p_eai_data, 1,
                                            &(p_eai_data->output_count), p_eai_data->output_size);
    if (result != MODULE_EAI_RET_SUCCESS) {
        MEAI_DBG(p_eai_data, DBG_ERROR_PRIO,
                 "Fail to get Output port details, error %d", result);
        result = MODULE_EAI_RET_FAIL;
        goto bail;
    }

    // Get each output tensor information
    tensor_info.input_or_output = 1;
    for (i = 0; i < p_eai_data->output_count; i++) {
        tensor_info.index = (uint32_t) i;

        eai_result = eai_get_property(p_eai_data->eaih,
                                      EAI_PROP_TENSOR_INFO, &tensor_info);
        if (eai_result != EAI_SUCCESS) {
            MEAI_DBG(p_eai_data, DBG_ERROR_PRIO,
                     "Fail to get eai property EAI_PROP_TENSOR_INFO(%d)",
                     EAI_PROP_TENSOR_INFO);
            result = MODULE_EAI_RET_FAIL;
            goto bail;
        }
        p_eai_data->output_type[i] = tensor_info.element_type;
        p_eai_data->output_addr[i] = tensor_info.address;

        MEAI_DBG(p_eai_data, DBG_HIGH_PRIO, "%s Tensor %d Info:",
                 tensor_info.input_or_output?"Output":"Input", tensor_info.index);
        MEAI_DBG(p_eai_data, DBG_HIGH_PRIO, "  Tensor address      : 0x%08p",
                 tensor_info.address);
        MEAI_DBG(p_eai_data, DBG_HIGH_PRIO, "  Tensor element_type : %u",
                 tensor_info.element_type);
        MEAI_DBG(p_eai_data, DBG_HIGH_PRIO, "  Tensor tensor_size  : %u",
                 tensor_info.tensor_size);
        MEAI_DBG(p_eai_data, DBG_HIGH_PRIO, "  Tensor num_dims     : %u",
                 tensor_info.num_dims);
        for (int j = 0; j < tensor_info.num_dims; j++) {
            MEAI_DBG(p_eai_data, DBG_HIGH_PRIO, "    [%d] dim %u, stride %u",
                     j, tensor_info.dims[j], tensor_info.stride[j]);
        }
    }

    // Allocate input/output buffers if scratch reuse if false
    for (i = 0; i < p_eai_data->input_count; i++) {
        p_eai_data->input_addr[i] = (uint8_t *) posal_memory_aligned_malloc(
                p_eai_data->input_size[i],
                DEFAULT_IO_MEMORY_ALIGNMENT, p_eai_data->heap_id);
        if (!p_eai_data->input_addr[i]) {
            MEAI_DBG(p_eai_data, DBG_ERROR_PRIO,
                     "Fail to allocate memory for input buffer");
            result = MODULE_EAI_RET_FAIL;
            goto bail;
        }
    }

    for (i = 0; i < p_eai_data->output_count; i++) {
        p_eai_data->output_addr[i] = (uint8_t *) posal_memory_aligned_malloc(
                p_eai_data->output_size[i],
                DEFAULT_IO_MEMORY_ALIGNMENT, p_eai_data->heap_id);
        if (!p_eai_data->output_addr[i]) {
            MEAI_DBG(p_eai_data, DBG_ERROR_PRIO,
                     "Fail to allocate memory for input buffer");
            result = MODULE_EAI_RET_FAIL;
            goto bail;
        }
    }

    // set up buffer info and batch info for eAI
    p_eai_data->batch_info.num_inputs = p_eai_data->input_count;
    for (i = 0; i < p_eai_data->input_count; i++) {
        p_eai_data->inputs_buffer_info[i].index = i;
        p_eai_data->inputs_buffer_info[i].addr = p_eai_data->input_addr[i];
        p_eai_data->inputs_buffer_info[i].buffer_size =
                (uint32_t) p_eai_data->input_size[i];
        p_eai_data->inputs_buffer_info[i].element_type =
                (uint32_t) p_eai_data->input_type[i];
    }
    p_eai_data->batch_info.num_outputs = p_eai_data->output_count;
    for (i = 0; i < p_eai_data->output_count; i++) {
        p_eai_data->outputs_buffer_info[i].index = i;
        p_eai_data->outputs_buffer_info[i].addr = p_eai_data->output_addr[i];
        p_eai_data->outputs_buffer_info[i].buffer_size =
                (uint32_t) p_eai_data->output_size[i];
        p_eai_data->outputs_buffer_info[i].element_type =
                (uint32_t) p_eai_data->output_type[i];
    }
    p_eai_data->batch_info.inputs = p_eai_data->inputs_buffer_info;
    p_eai_data->batch_info.outputs = p_eai_data->outputs_buffer_info;

    return MODULE_EAI_RET_SUCCESS;

    bail:
    /* Reset all input/output pointers */
    reset_input_output_info(p_eai_data);
    return result;
}

module_eai_result_t w_module_eai_store_model(eai_data_t *p_eai_data,
                                             uint8_t *model_ptr, uint32_t model_size)
{

    if (!p_eai_data || !model_ptr || !model_size) {
        MEAI_DBG(p_eai_data, DBG_ERROR_PRIO, "Invalid input arguments");
        return MODULE_EAI_RET_BAD_PARAM;
    }

    if (MODULE_EAI_STATE_INIT != p_eai_data->state) {
        MEAI_DBG(p_eai_data, DBG_ERROR_PRIO,
                 "Cur state = %d, expected MODULE_EAI_STATE_INIT",
                 p_eai_data->state);
        return MODULE_EAI_RET_BAD_STATE;
    }

    if (p_eai_data->is_model_persistent) {
        /* Model is persistent, do not allocate memory for model */
        p_eai_data->model = model_ptr;
    } else {
        /* Allocate model memory and copy the model */
        p_eai_data->model = (uint8_t *)posal_memory_aligned_malloc(model_size,
                                                                   DEFAULT_IO_MEMORY_ALIGNMENT, p_eai_data->heap_id);
        memscpy(p_eai_data->model, model_size, model_ptr, model_size);
    }
    p_eai_data->model_size = model_size;

    /* Change the state to model recevied */
    p_eai_data->state = MODULE_EAI_STATE_MODEL_RVCD;

    return MODULE_EAI_RET_SUCCESS;

}

module_eai_result_t w_module_eai_release_model(eai_data_t *p_eai_data)
{
    if (!p_eai_data) {
        MEAI_DBG(p_eai_data, DBG_ERROR_PRIO, "Invalid input arguments");
        return MODULE_EAI_RET_BAD_PARAM;
    }

    if (MODULE_EAI_STATE_MODEL_RVCD != p_eai_data->state) {
        MEAI_DBG(p_eai_data, DBG_ERROR_PRIO,
                 "Cur state = %d, expected MODULE_EAI_STATE_MODEL_RVCD",
                 p_eai_data->state);
        return MODULE_EAI_RET_BAD_STATE;
    }

    /* Allocate model memory and copy the model */
    if (p_eai_data->model) {
        if (!(p_eai_data->is_model_persistent)) {
            /* Release the memory only if we allocated for it */
            posal_memory_aligned_free(p_eai_data->model);
        }
        p_eai_data->model = NULL;
    }
    p_eai_data->model_size = 0;

    /* Change the state to init */
    p_eai_data->state = MODULE_EAI_STATE_INIT;

    return MODULE_EAI_RET_SUCCESS;
}

module_eai_result_t w_module_eai_get_model_info(eai_data_t *p_eai_data)
{
    EAI_RESULT eai_result = EAI_SUCCESS;
    module_eai_result_t result = MODULE_EAI_RET_SUCCESS;
    eai_rt_info_t rt_info;
    eai_model_meta_info_t eai_model_meta_info;

    /* get eNPU context if MLA is enabled */
    eai_result = eai_get_property(p_eai_data->eaih, EAI_PROP_MODEL_META_INFO,
                                  &eai_model_meta_info);
    if (eai_result != EAI_SUCCESS) {
        MEAI_DBG(p_eai_data, DBG_ERROR_PRIO,
                 "Fail to get MODEL_META_INFO : err = %d", eai_result);
        result = MODULE_EAI_RET_FAIL;
        goto bail;
    }

    // get EAI version
    eai_result = eai_get_property(p_eai_data->eaih, EAI_PROP_EAIRT_INFO, &rt_info);

    //model_type 0: fixed, 1: float
    p_eai_data->mla_supported = (eai_model_meta_info.model_type == 0 && eai_model_meta_info.enpu_ver >= 2);

    MEAI_DBG(p_eai_data, DBG_ERROR_PRIO, "target enpu ver : %u", eai_model_meta_info.enpu_ver);
    MEAI_DBG(p_eai_data, DBG_ERROR_PRIO, "enpu supported  : %u", p_eai_data->mla_supported);
    MEAI_DBG(p_eai_data, DBG_ERROR_PRIO, "eai version     : %d.%d : %s %s Build",
             (int)rt_info.version.major,
             (int)rt_info.version.minor,
             rt_info.flags & EAI_RT_INFO_FLAG_32BIT ? "32b" : "64b",
             rt_info.flags & EAI_RT_INFO_FLAG_FIXEDPOINT ? "Fixed Point" : "Floating Point");

    bail:
    return result;
}

module_eai_result_t w_module_eai_load_model(eai_data_t *p_eai_data)
{
    EAI_RESULT eai_result = EAI_SUCCESS;
    module_eai_result_t result = MODULE_EAI_RET_SUCCESS;
    //EAI_MLA_USAGE_TYPE mla_usage = EAI_MLA_USAGE_TYPE_NO;

    //const char *tcm_pool =
    //        POSAL_IS_ISLAND_HEAP_ID(p_eai_data->heap_id)?"AUDIO_ISLAND_LPASS_TCM_POOL":NULL;

    if (!p_eai_data) {
        MEAI_DBG(p_eai_data, DBG_ERROR_PRIO, "Invalid input arguments");
        return MODULE_EAI_RET_BAD_PARAM;
    }

    if (MODULE_EAI_STATE_MODEL_RVCD != p_eai_data->state) {
        MEAI_DBG(p_eai_data, DBG_ERROR_PRIO,
                 "Cur state = %d, expected MODULE_EAI_STATE_MODEL_RVCD",
                 p_eai_data->state);
        return MODULE_EAI_RET_BAD_STATE;
    }

    eai_memory_info_t model_buffer = {0};
    model_buffer.addr = p_eai_data->model;
    model_buffer.memory_size = p_eai_data->model_size;
    model_buffer.memory_type = MODEL_BUFFER_MEM_TYPE;
    //eai_result = eai_init_ex(&(p_eai_data->eaih), p_eai_data->model,
    //        p_eai_data->model_size, p_eai_data->init_flags, tcm_pool);
    eai_result = eai_init(&(p_eai_data->eaih), &model_buffer, p_eai_data->init_flags);
    if (EAI_SUCCESS != eai_result) {
        MEAI_DBG(p_eai_data, DBG_ERROR_PRIO,
                 "eai_init_ex failed with error %d", eai_result);
        result = MODULE_EAI_RET_FAIL;
        goto bail;
    }
    MEAI_DBG(p_eai_data, DBG_HIGH_PRIO, "eai_init completed successfully.");

    /* Model loaded successfully, move the loaded state now,
     * so if something fails here after we know we have to unload the model */
    p_eai_data->state = MODULE_EAI_STATE_MODEL_LOADED;

#if (FLAGS_USE_NPU == 1)
    eai_client_perf_config_t client_perf_config;
    client_perf_config.fps        = MLA_FRAMES_PER_SECOND;
    client_perf_config.ftrt_ratio = MLA_FTRT_RATIO;
#if EAI_VERSION > 2
    client_perf_config.priority = EAI_CLIENT_PRIORITY_DEFAULT;
#endif
    eai_result = eai_set_property(p_eai_data->eaih, EAI_PROP_CLIENT_PERF_CFG,
                                  &client_perf_config);
    if (eai_result != EAI_SUCCESS) {
        MEAI_DBG(p_eai_data, DBG_ERROR_PRIO,
                 "module_eai_load_model: Failed to set CLIENT_PERF_CFG : err = %d", eai_result);
        result = MODULE_EAI_RET_FAIL;
        goto bail;
    }
    MEAI_DBG(p_eai_data, DBG_HIGH_PRIO, "CLIENT_PERF_CFG set successfully");
#endif // #if (FLAGS_USE_NPU == 1)

    result = w_module_eai_get_model_info(p_eai_data);
    if (MODULE_EAI_RET_SUCCESS != result) {
        MEAI_DBG(p_eai_data, DBG_ERROR_PRIO,
                 "Fail to get eAI model info, error %d", result);
        goto bail;
    }

/*
    if (p_eai_data->mla_enable) {
        if (!p_eai_data->mla_supported) {
            MEAI_DBG(p_eai_data, DBG_ERROR_PRIO, "Received mla_enable TRUE from client,"
                    " but runtime does not support MLA, MLA will not be enabled.");
        }
        else {
#if (FLAGS_USE_NPU == 1)
            mla_usage = EAI_MLA_USAGE_TYPE_YES;
#else
            MEAI_DBG(p_eai_data, DBG_ERROR_PRIO, "Received mla_enable TRUE from client,"
                    " but module is not compiled with \"USE_ENPU=1\", MLA will not be enabled.");
#endif // #if (FLAGS_USE_NPU == 1)
        }
    }

    eai_result = eai_set_property(p_eai_data->eaih,
            EAI_PROP_MLA_USAGE, &mla_usage);
    if (EAI_SUCCESS != eai_result) {
        MEAI_DBG(p_eai_data, DBG_ERROR_PRIO,
                "Fail to set MLA Usage(%d), err = %d", mla_usage, eai_result);
        result = MODULE_EAI_RET_FAIL;
        goto bail;
    }
    MEAI_DBG(p_eai_data, DBG_HIGH_PRIO, "eai_set_prop(EAI_PROP_MLA_USAGE, %d) "
            "completed successfully", mla_usage);

#if EAI_VERSION > 2
    uint32_t            num_enpu_cores = 0;
    eai_mla_core_info_t core_info;
    eai_result = eai_get_property(p_eai_data->eaih, EAI_PROP_MLA_NUM, &num_enpu_cores);

    MEAI_DBG(p_eai_data, DBG_HIGH_PRIO, "EAI_PROP_MLA_NUM: %lu", num_enpu_cores);

    for (uint32_t i = 0; i < num_enpu_cores; i++)
    {
       core_info.id = i;
       eai_result   = eai_get_property(p_eai_data->eaih, EAI_PROP_MLA_CORE_INFO, &core_info);
       MEAI_DBG(p_eai_data, DBG_HIGH_PRIO,
              "core_info: id: %lu, version: 0x%lx, mac: %lu",
              core_info.id,
              core_info.version,
              core_info.mac);
    }

    p_eai_data->mla_affinity_info.affinity = EAI_MLA_AFFINITY_HARD;

    if (p_eai_data->mla_enable)
    {
        eai_result =
           eai_set_property(p_eai_data->eaih, EAI_PROP_MLA_AFFINITY, &p_eai_data->mla_affinity_info);
        MEAI_DBG(p_eai_data, DBG_HIGH_PRIO,
               "module_eai_load_model: EAI_PROP_MLA_AFFINITY: affinity: %u - core_selection: %u",
               p_eai_data->mla_affinity_info.affinity,
               p_eai_data->mla_affinity_info.core_selection);
    }
#endif
*/

/*
    eai_result = eai_preapply(p_eai_data->eaih);
    if (EAI_SUCCESS != eai_result) {
        MEAI_DBG(p_eai_data, DBG_ERROR_PRIO,
                "eai_preapply failed with error %d", eai_result);
        result = MODULE_EAI_RET_FAIL;
        goto bail;
    }
    MEAI_DBG(p_eai_data, DBG_HIGH_PRIO, "eai_preapply completed successfully.");
*/

    /* Get, Allocate and Set scratch memory */
    eai_memory_info_t pmem_info = {0};
    eai_result = eai_get_property(p_eai_data->eaih,
                                  EAI_PROP_SCRATCH_MEM, &pmem_info);
    if (eai_result != EAI_SUCCESS) {
        MEAI_DBG(p_eai_data, DBG_ERROR_PRIO,
                 "Fail to get EAI_PROP_SCRATCH_MEM(%d), error = %d",
                 EAI_PROP_SCRATCH_MEM, eai_result);
        result = MODULE_EAI_RET_FAIL;
        goto bail;
    }

    p_eai_data->scratch_mem_size = pmem_info.memory_size;
    pmem_info.memory_type = SCRATCH_BUFFER_MEM_TYPE;
    p_eai_data->scratch_mem_type = SCRATCH_BUFFER_MEM_TYPE;
    MEAI_DBG(p_eai_data, DBG_HIGH_PRIO,
             "Allocating %u bytes of scratch memory", p_eai_data->scratch_mem_size);
    p_eai_data->scratch_mem = (uint8_t *)
            // posal_memory_malloc(p_eai_data->scratch_mem_size, p_eai_data->heap_id);
            posal_memory_aligned_malloc(p_eai_data->scratch_mem_size,
                                        SCRATCH_BUFFER_ALIGNMENT, p_eai_data->heap_id);

    pmem_info.addr = p_eai_data->scratch_mem;

    eai_result = eai_set_property(p_eai_data->eaih,
                                  EAI_PROP_SCRATCH_MEM, &pmem_info);
    if (eai_result != EAI_SUCCESS) {
        MEAI_DBG(p_eai_data, DBG_ERROR_PRIO,
                 "Fail to set EAI_PROP_SCRATCH_MEM(%d), error = %d",
                 EAI_PROP_SCRATCH_MEM, eai_result);
        result = MODULE_EAI_RET_FAIL;
        goto bail;
    }

    MEAI_DBG(p_eai_data, DBG_HIGH_PRIO, "Scratch memory updated successfully");

    /* Get, Allocate and Set scratch memory */
    eai_result = eai_get_property(p_eai_data->eaih,
                                  EAI_PROP_PERSISTENT_MEM, &pmem_info);
    if (eai_result != EAI_SUCCESS) {
        MEAI_DBG(p_eai_data, DBG_ERROR_PRIO,
                 "Fail to get EAI_PROP_PERSISTENT_MEM(%d), error = %d",
                 EAI_PROP_SCRATCH_MEM, eai_result);
        result = MODULE_EAI_RET_FAIL;
        goto bail;
    }

    p_eai_data->persistent_mem_size = pmem_info.memory_size;
    pmem_info.memory_type = PERSISTENT_BUFFER_MEM_TYPE;
    p_eai_data->persistent_mem_type = PERSISTENT_BUFFER_MEM_TYPE;
    MEAI_DBG(p_eai_data, DBG_HIGH_PRIO,
             "Allocating %u bytes of persistent memory", p_eai_data->persistent_mem_size);
    p_eai_data->persistent_mem = (uint8_t *)
            posal_memory_aligned_malloc(p_eai_data->persistent_mem_size,
                                        PERSISTENT_BUFFER_ALIGNMENT, p_eai_data->heap_id);

    pmem_info.addr = p_eai_data->persistent_mem;

    eai_result = eai_set_property(p_eai_data->eaih,
                                  EAI_PROP_PERSISTENT_MEM, &pmem_info);
    if (eai_result != EAI_SUCCESS) {
        MEAI_DBG(p_eai_data, DBG_ERROR_PRIO,
                 "Fail to set EAI_PROP_PERSISTENT_MEM(%d), error = %d",
                 EAI_PROP_PERSISTENT_MEM, eai_result);
        result = MODULE_EAI_RET_FAIL;
        goto bail;
    }

    MEAI_DBG(p_eai_data, DBG_HIGH_PRIO, "Persistent memory updated successfully");

    eai_result = eai_apply(p_eai_data->eaih);
    if (EAI_SUCCESS != eai_result) {
        MEAI_DBG(p_eai_data, DBG_ERROR_PRIO,
                 "eai_apply failed with error %d", eai_result);
        result = MODULE_EAI_RET_FAIL;
        goto bail;
    }
    MEAI_DBG(p_eai_data, DBG_HIGH_PRIO, "eai_apply completed successfully.");

    result = w_module_eai_update_inout_tensors(p_eai_data);
    if (MODULE_EAI_RET_SUCCESS != result) {
        MEAI_DBG(p_eai_data, DBG_ERROR_PRIO,
                 "Fail to setup input/output tensor, error = %d", result);
        result = MODULE_EAI_RET_FAIL;
        goto bail;
    }

    /* we can process the data now, move to ready state */
    p_eai_data->state = MODULE_EAI_STATE_READY;

    return MODULE_EAI_RET_SUCCESS;

    bail:
    if (MODULE_EAI_STATE_MODEL_LOADED == p_eai_data->state) {

        /* Unload the model */
        MEAI_DBG(p_eai_data, DBG_ERROR_PRIO,
                 "Load model failed, unloading eAI model");
        result = w_module_eai_unload_model(p_eai_data);
        if (MODULE_EAI_RET_SUCCESS != result) {
            MEAI_DBG(p_eai_data, DBG_ERROR_PRIO,
                     "Fail to unload model, error %d", result);
            return MODULE_EAI_RET_FAIL;
        }
    }

    return result;
}

module_eai_result_t w_module_eai_store_and_load_model(eai_data_t *p_eai_data,
                                                      uint32_t model_id, uint8_t *model_ptr, uint32_t model_size)
{
    module_eai_result_t result = MODULE_EAI_RET_SUCCESS;

    if (!p_eai_data) {
        MEAI_DBG(p_eai_data, DBG_ERROR_PRIO, "Invalid input arguments");
        return MODULE_EAI_RET_BAD_PARAM;
    }

    MEAI_DBG(p_eai_data, DBG_HIGH_PRIO, "In %s...", __func__);
    if (MODULE_EAI_STATE_INIT != p_eai_data->state) {
        MEAI_DBG(p_eai_data, DBG_ERROR_PRIO,
                 "Cur state = %d, expected MODULE_EAI_STATE_INIT",
                 p_eai_data->state);
        return MODULE_EAI_RET_BAD_STATE;
    }

    /* Store new eAI model */
    result = w_module_eai_store_model(p_eai_data, model_ptr, model_size);
    if (MODULE_EAI_RET_SUCCESS != result) {
        MEAI_DBG(p_eai_data, DBG_ERROR_PRIO,
                 "Store eAI model failed, err = %d", result);
        return MODULE_EAI_RET_FAIL;
    }

    /* Load eAI model in eAI framework */
    MEAI_DBG(p_eai_data, DBG_HIGH_PRIO, "Loading eAI Model");
    result = w_module_eai_load_model(p_eai_data);
    if (MODULE_EAI_RET_SUCCESS != result) {
        MEAI_DBG(p_eai_data, DBG_ERROR_PRIO,
                 "Fail to load eAI model, err = %d", result);
        MEAI_DBG(p_eai_data, DBG_HIGH_PRIO, "Releasing eAI model...");
        result = w_module_eai_release_model(p_eai_data);
        if (MODULE_EAI_RET_SUCCESS != result) {
            MEAI_DBG(p_eai_data, DBG_ERROR_PRIO,
                     "Fail to release eAI model, err = %d", result);
        }
        return MODULE_EAI_RET_FAIL;
    }

    return result;
}

module_eai_result_t w_module_eai_execute(eai_data_t *p_eai_data,
                                         uint8_t *input, uint32_t input_len,
                                         uint8_t *output, uint32_t output_len)
{
    EAI_RESULT eai_result = EAI_SUCCESS;
    module_eai_result_t result = MODULE_EAI_RET_SUCCESS;

    if (MODULE_EAI_STATE_READY != p_eai_data->state) {
        MEAI_DBG_ISLAND(p_eai_data, DBG_ERROR_PRIO,
                        "Cur state = %d, expected MODULE_EAI_STATE_READY",
                        p_eai_data->state);
        return MODULE_EAI_RET_BAD_STATE;
    }

    if (input_len < p_eai_data->inputs_buffer_info[0].buffer_size) {
        MEAI_DBG_ISLAND(p_eai_data, DBG_HIGH_PRIO, "Input size not enough, skipping eai_util_execute");
        return result;
    }

    /* Currently calling eai_execute() with raw pcm sample data */
    memcpy(p_eai_data->inputs_buffer_info[0].addr, input,
           p_eai_data->inputs_buffer_info[0].buffer_size);
    eai_result = eai_execute(p_eai_data->eaih, &(p_eai_data->batch_info), 1);

    if ((EAI_SUCCESS != eai_result) &&
        (EAI_NEED_MORE != eai_result) &&
        (EAI_HAS_MORE != eai_result)) {
        MEAI_DBG_ISLAND(((int)p_eai_data), DBG_ERROR_PRIO,
                        "eai_util_execute failed, error %d", eai_result);
        return MODULE_EAI_RET_FAIL;
    }

// Make below like to "#if 1" to display output buffer on console or DSP logs.
#if 0
    #define ELEMENT_PER_LINE 16
            MEAI_DBG_ISLAND(p_eai_data, DBG_HIGH_PRIO, "======OUTPUT======");
            for(int i = 0; i < (p_eai_data->output_size[0])/ELEMENT_PER_LINE; i++) {
                char out_str[(ELEMENT_PER_LINE*6) + 1] = {0x00};
                for (int j = 0; j < ELEMENT_PER_LINE; j++) {
                    sprintf(&out_str[j * 6], "0x%02x", (uint8_t) p_eai_data->output_addr[0][i*ELEMENT_PER_LINE + j]);
                    if (!((j == (ELEMENT_PER_LINE - 1)) &&
                                (i == ((p_eai_data->output_size[0])/ELEMENT_PER_LINE - 1)))) {
                        sprintf(&out_str[j * 6] + 4, ",");
                    }
                    if (j != (ELEMENT_PER_LINE - 1))
                        sprintf(&out_str[j * 6] + 5, " ");
                }
                MEAI_DBG_ISLAND(p_eai_data, DBG_HIGH_PRIO, "CHK_LOG[%03d]:%s", i, out_str);
            }

            MEAI_DBG_ISLAND(p_eai_data, DBG_HIGH_PRIO, "======OUTPUT======");
#endif // #ifdef DISPLAY_OUTPUT

    /* TODO: Copy the output data/Take action based on output tensor */
    memcpy(output, p_eai_data->outputs_buffer_info[0].addr, output_len);

    return result;
}

module_eai_result_t w_module_eai_unload_model(eai_data_t *p_eai_data)
{
    EAI_RESULT eai_result = EAI_SUCCESS;
    module_eai_result_t result = MODULE_EAI_RET_SUCCESS;

    if (!p_eai_data) {
        MEAI_DBG(p_eai_data, DBG_ERROR_PRIO, "Invalid input arguments");
        return MODULE_EAI_RET_BAD_PARAM;
    }

    if ((MODULE_EAI_STATE_MODEL_LOADED != p_eai_data->state) &&
        (MODULE_EAI_STATE_READY != p_eai_data->state)) {
        MEAI_DBG(p_eai_data, DBG_ERROR_PRIO,
                 "Cur state = %d, expected MODULE_EAI_STATE_MODEL_LOADED/READY",
                 p_eai_data->state);
        return MODULE_EAI_RET_BAD_STATE;
    }

    /* unload the eai model now  */
    if (p_eai_data->model != NULL) {
        eai_result = eai_deinit(p_eai_data->eaih);
        if (EAI_SUCCESS != eai_result) {
            /* check if we can do if deinit fails,
             * currently ignoring this failure */
            MEAI_DBG(p_eai_data, DBG_ERROR_PRIO,
                     "Fail to deinit eAI instance. This will be ignored");
        }
    }

    /* If current state is ready, transition to loaded first  */
    if ((MODULE_EAI_STATE_READY == p_eai_data->state)
        || (MODULE_EAI_STATE_LOADED == p_eai_data->state)) {
        if (p_eai_data->scratch_mem) {
            // posal_memory_free(p_eai_data->scratch_mem);
            posal_memory_aligned_free(p_eai_data->scratch_mem);
            p_eai_data->scratch_mem = NULL;
            p_eai_data->scratch_mem_size = 0;
        }
        if (p_eai_data->persistent_mem) {
            // posal_memory_free(p_eai_data->persistent_mem);
            posal_memory_aligned_free(p_eai_data->persistent_mem);
            p_eai_data->persistent_mem = NULL;
            p_eai_data->persistent_mem_size = 0;
        }
        result = reset_input_output_info(p_eai_data);
        if (MODULE_EAI_RET_SUCCESS != result) {
            MEAI_DBG(p_eai_data, DBG_ERROR_PRIO,
                     "Fail to reset input output buffers, %d", result);
            return MODULE_EAI_RET_FAIL;
        }
        p_eai_data->state = MODULE_EAI_STATE_MODEL_LOADED;
    }

    p_eai_data->state = MODULE_EAI_STATE_MODEL_RVCD;

    return result;
}

module_eai_result_t w_module_eai_unload_and_release_model(eai_data_t *p_eai_data)
{
    module_eai_result_t result = MODULE_EAI_RET_SUCCESS;

    if (!p_eai_data) {
        MEAI_DBG(p_eai_data, DBG_ERROR_PRIO,
                 "Invalid input arguments");
        return MODULE_EAI_RET_BAD_PARAM;
    }

    if ((MODULE_EAI_STATE_MODEL_LOADED != p_eai_data->state) &&
        (MODULE_EAI_STATE_READY != p_eai_data->state) &&
        (MODULE_EAI_STATE_MODEL_RVCD != p_eai_data->state)) {
        MEAI_DBG(p_eai_data, DBG_ERROR_PRIO,
                 "Cur state = %d, expected "
                 "MODULE_EAI_STATE_MODEL_LOADED/READY/MODEL_RCVD",
                 p_eai_data->state);
        return MODULE_EAI_RET_BAD_STATE;
    }

    if ((MODULE_EAI_STATE_READY == p_eai_data->state) ||
        (MODULE_EAI_STATE_MODEL_LOADED == p_eai_data->state)) {
        result = w_module_eai_unload_model(p_eai_data);
        if (MODULE_EAI_RET_SUCCESS != result) {
            MEAI_DBG(p_eai_data, DBG_ERROR_PRIO,
                     "Fail to unload model, err = %d", result);
            return MODULE_EAI_RET_FAIL;
        }
    }

    if (MODULE_EAI_STATE_MODEL_RVCD == p_eai_data->state) {
        result = w_module_eai_release_model(p_eai_data);
        if (MODULE_EAI_RET_SUCCESS != result) {
            MEAI_DBG(p_eai_data, DBG_ERROR_PRIO,
                     "Fail to release model, err = %d", result);
            return MODULE_EAI_RET_FAIL;
        }
    }

    return result;
}

module_eai_result_t w_module_eai_deinit(eai_data_t *p_eai_data)
{
    module_eai_result_t result = MODULE_EAI_RET_SUCCESS;

    if (!p_eai_data) {
        MEAI_DBG(p_eai_data, DBG_ERROR_PRIO, "Invalid input arguments");
        return MODULE_EAI_RET_BAD_PARAM;
    }

    MEAI_DBG(p_eai_data, DBG_HIGH_PRIO, "In %s...", __func__);
    if (MODULE_EAI_STATE_INIT != p_eai_data->state) {
        MEAI_DBG(p_eai_data, DBG_ERROR_PRIO,
                 "Cur state = %d, expected MODULE_EAI_STATE_INIT",
                 p_eai_data->state);
        return MODULE_EAI_RET_BAD_STATE;
    }

    if (p_eai_data) {
        memset(p_eai_data, 0x00, sizeof(eai_data_t));
    }
    /* Update state to NULL */
    p_eai_data->state = MODULE_EAI_STATE_NULL;

    return result;

}

