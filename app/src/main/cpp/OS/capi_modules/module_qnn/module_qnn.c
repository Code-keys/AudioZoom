//
// Created by mi on 2026/6/12.
//

#include "module_qnn.h"
/* ======================================================================== */
/**
   @file module_qnn.c

   C source file to manage module related function calls
 */

/* =========================================================================
   Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
   SPDX-License-Identifier: BSD-3-Clause
   ========================================================================= */

/*------------------------------------------------------------------------
 * Include files and Macro definitions
 * -----------------------------------------------------------------------*/
#include "module_qnn.h"

/* Helper Function to get LPAI Backend Interface */
static module_qnn_result_t  module_qnn_get_lpai_interface(qnn_data_t *p_qnn_data)
{
    module_qnn_result_t result = MODULE_QNN_RET_SUCCESS;
    qnn_result_t qnn_result  = QNN_SUCCESS;

    const QnnInterface_t **providerlist = NULL;
    uint32_t num_providers = 0;

    qnn_result = QnnInterface_getProviders(&providerlist, &num_providers);
    if (QNN_SUCCESS != qnn_result)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Failed to retrieve QNN providers list", qnn_result);
        return MODULE_QNN_RET_FAIL;
    }

    if (providerlist == NULL)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO,"QNN interface provider list is NULL");
        return MODULE_QNN_NULL_REF;
    }

    if (num_providers == 0 )
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO," QNN interface provider List has 0 providers");
        return MODULE_QNN_RET_BAD_PARAM;
    }

    uint32_t index = 0;
    for (uint32_t i = 0; i < num_providers; i++)
    {
        if (providerlist[i]->backendId == QNN_BACKEND_ID_LPAI)
        {
            p_qnn_data->lpai_interface = providerlist[i]->QNN_INTERFACE_VER_NAME;
            index = i;
            break;
        }
    }

    // error check if lpai backend was Not found
    if (providerlist[index]->backendId != QNN_BACKEND_ID_LPAI)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO,"Unable to find LPAI Backend interface");
        return MODULE_QNN_RET_FAIL;
    }
    return result;
}

/* Helper Function to retrieve to get QNN System Interface*/
static module_qnn_result_t  module_qnn_get_qnn_system_interface(qnn_data_t *p_qnn_data)
{
    module_qnn_result_t result = MODULE_QNN_RET_SUCCESS;
    qnn_result_t qnn_result  = QNN_SUCCESS;

    const QnnSystemInterface_t **providerlist = NULL;
    uint32_t num_providers = 0;

    qnn_result = QnnSystemInterface_getProviders(&providerlist, &num_providers);
    if (QNN_SUCCESS != result)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Fail to retrieve QNN System Interface providers list", qnn_result);
        return MODULE_QNN_RET_FAIL;
    }

    if (providerlist == NULL)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "QNN System Interface providers list is NULL");
        return MODULE_QNN_NULL_REF;
    }

    if (num_providers == 0 )
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO," QNN System Interface providers list has 0 providers");
        return MODULE_QNN_RET_BAD_PARAM;
    }
    p_qnn_data->qnn_system_interface = providerlist[0]->QNN_SYSTEM_INTERFACE_VER_NAME;
    return result;
}

/* Helper Function to get buffer alignment requirements*/
static module_qnn_result_t module_qnn_get_buffer_alignment_requirement(qnn_data_t *p_qnn_data)
{
    module_qnn_result_t        result     = MODULE_QNN_RET_SUCCESS;
    qnn_result_t   qnn_result = QNN_SUCCESS;

    QnnLpaiBackend_BufferAlignmentReq_t bufferAlignmentReq = {0};
    QnnLpaiBackend_CustomProperty_t customBackendProp = { .option = QNN_LPAI_BACKEND_GET_PROP_ALIGNMENT_REQ,
            .property = &bufferAlignmentReq};

    QnnBackend_Property_t backendProp = {  .option = QNN_BACKEND_PROPERTY_OPTION_CUSTOM,
            .customProperty = &customBackendProp};

    QnnBackend_Property_t *backendPropPtrs[2] = {0};
    backendPropPtrs[0] = &backendProp;

    qnn_result =  p_qnn_data->lpai_interface.backendGetProperty(p_qnn_data->backend_h, backendPropPtrs);
    if (qnn_result != QNN_SUCCESS)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, " Failed to get buffer Alignment requirements !!", qnn_result);
        return MODULE_QNN_RET_FAIL;
    }
    p_qnn_data->buffer_size_alignment =   bufferAlignmentReq.sizeAlignment;
    p_qnn_data->buffer_start_addr_alignment =  bufferAlignmentReq.startAddrAlignment;

    MQNN_DBG(p_qnn_data, DBG_HIGH_PRIO, "p_qnn_data->buffer_size_alignment = %d ,"
                                        "p_qnn_data->buffer_start_addr_alignment = % d",
             p_qnn_data->buffer_size_alignment,
             p_qnn_data->buffer_start_addr_alignment );

    return result;
}

/* Function to Create and initialize Qnn-Lpai instance */
module_qnn_result_t module_qnn_init(qnn_data_t *p_qnn_data, uint32_t heap_id)
{

    module_qnn_result_t result = MODULE_QNN_RET_SUCCESS;
    qnn_result_t qnn_result = QNN_SUCCESS;
    if (!p_qnn_data)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Invalid input parameter");
        return MODULE_QNN_NULL_REF;
    }

    if (MODULE_QNN_STATE_NULL != p_qnn_data->state)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Cur state = %d, expected MODULE_QNN_STATE_NULL", p_qnn_data->state);
        return MODULE_QNN_RET_BAD_STATE;
    }
    memset(p_qnn_data, 0x00, sizeof(qnn_data_t));

    // Get Lpai Interface
    result = module_qnn_get_lpai_interface(p_qnn_data);
    if (result != MODULE_QNN_RET_SUCCESS)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Failed to get LPAI Backend Interface !!", result);
        return MODULE_QNN_RET_FAIL;
    }

    //get Qnn System Interface
    result = module_qnn_get_qnn_system_interface(p_qnn_data);
    if (result != MODULE_QNN_RET_SUCCESS)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Failed to get Qnn System Interface !!", result);
        return MODULE_QNN_RET_FAIL;
    }

    //Create LPAI Backend
    qnn_result =  p_qnn_data->lpai_interface.backendCreate(NULL, NULL, &p_qnn_data->backend_h);
    if (qnn_result != QNN_SUCCESS)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Failed to create LPAI Backend !!", qnn_result);
        return MODULE_QNN_RET_FAIL;
    }
    MQNN_DBG(p_qnn_data, DBG_HIGH_PRIO, " Successfully Created LPAI Backend!!");

    //buffer alignment requirements
    result =  module_qnn_get_buffer_alignment_requirement(p_qnn_data);
    if (result != MODULE_QNN_RET_SUCCESS)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Failed to get buffer alignment requirements!!", result);
        return MODULE_QNN_RET_FAIL;
    }

    p_qnn_data->heap_id  = heap_id;

    /* Update state to initialized */
    p_qnn_data->state = MODULE_QNN_STATE_INIT;

    MQNN_DBG(p_qnn_data, DBG_HIGH_PRIO, "Initialized successfully");
    return MODULE_QNN_RET_SUCCESS;
}


/*  Function to set sound model as persistent */
module_qnn_result_t module_qnn_set_persist_config(qnn_data_t *p_qnn_data, bool_t persistent)
{
    module_qnn_result_t result = MODULE_QNN_RET_SUCCESS;

    if (!p_qnn_data)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Invalid input parameter");
        return MODULE_QNN_NULL_REF;
    }

    if (MODULE_QNN_STATE_INIT != p_qnn_data->state)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Cur state = %d, expected MODULE_QNN_STATE_INIT", p_qnn_data->state);
        return MODULE_QNN_RET_BAD_STATE;
    }
    p_qnn_data->is_model_persistent = persistent;

    MQNN_DBG(p_qnn_data, DBG_HIGH_PRIO, "Set model persistent to %d", p_qnn_data->is_model_persistent);
    return result;
}


// Helper function to convert datatype to size in bytes
static uint32_t get_datatype_size(Qnn_DataType_t datatype)
{
    switch (datatype)
    {
        case QNN_DATATYPE_BOOL_8:
        case QNN_DATATYPE_INT_8:
        case QNN_DATATYPE_UINT_8:
        case QNN_DATATYPE_SFIXED_POINT_8:
        case QNN_DATATYPE_UFIXED_POINT_8:
            return sizeof(int8_t);
        case QNN_DATATYPE_INT_16:
        case QNN_DATATYPE_UINT_16:
        case QNN_DATATYPE_SFIXED_POINT_16:
        case QNN_DATATYPE_UFIXED_POINT_16:
            return sizeof(int16_t);
        case QNN_DATATYPE_INT_32:
        case QNN_DATATYPE_UINT_32:
        case QNN_DATATYPE_SFIXED_POINT_32:
        case QNN_DATATYPE_UFIXED_POINT_32:
            return sizeof(int32_t);
        case QNN_DATATYPE_INT_64:
        case QNN_DATATYPE_UINT_64:
            return sizeof(int64_t);
        default:
            return 0; // Return 0 for unsupported types
    }
}

/*Helper function to calculate Tensor size
* For scalar tensor, with rank 0; applicable only where reset boolean tensor is used
*/
static uint32_t calculate_tensor_size(Qnn_Tensor_t * tensor)
{
    uint32_t rank =  tensor->v1.rank;
    Qnn_DataType_t dataType = tensor->v1.dataType;
    uint32_t size  = 0;
    size = get_datatype_size(dataType);

    // To handle Invalid QNN datatype
    if (size == 0)
    {
        return 0; // Return 0 to indicate error
    }

    // To handle scalar tensor, with rank 0
    if (rank == 0)
    {
        return size;
    }

    uint32_t* dimensions = tensor->v1.dimensions;
    for (uint32_t i = 0; i < rank; i++)
    {
        size *= dimensions[i];
    }
    return size;
}


/* Helper Function to reset input output tensors*/
static module_qnn_result_t reset_input_output_info(qnn_data_t *p_qnn_data)
{
    module_qnn_result_t        result     = MODULE_QNN_RET_SUCCESS;
    for (int i = 0; i < p_qnn_data->input_count; i++)
    {
        Qnn_Tensor_t tensor = p_qnn_data->input_tensors[i];
        if (tensor.v1.clientBuf.data)
        {
            posal_memory_aligned_free(tensor.v1.clientBuf.data);
            tensor.v1.clientBuf.data = NULL;
        }
    }
    if (p_qnn_data->input_tensors)
    {
        posal_memory_free(p_qnn_data->input_tensors);
        p_qnn_data->input_tensors = NULL;
    }

    for (int i = 0; i < p_qnn_data->output_count; i++)
    {
        Qnn_Tensor_t tensor = p_qnn_data->output_tensors[i];
        if (tensor.v1.clientBuf.data)
        {
            posal_memory_aligned_free(tensor.v1.clientBuf.data);
            tensor.v1.clientBuf.data = NULL;
        }
    }

    if (p_qnn_data->output_tensors)
    {
        posal_memory_free(p_qnn_data->output_tensors);
        p_qnn_data->output_tensors = NULL;
    }

    memset(p_qnn_data->input_tensors_size, 0x00, sizeof(p_qnn_data->input_tensors_size));
    p_qnn_data->input_count = 0;

    memset(p_qnn_data->output_tensors_size, 0x00, sizeof(p_qnn_data->output_tensors_size));
    p_qnn_data->output_count = 0;
    return result;
}

/* Helper function to allocate memory for input output tensors */
static module_qnn_result_t module_qnn_allocate_tensors(qnn_data_t *p_qnn_data)
{
    module_qnn_result_t  result = MODULE_QNN_RET_SUCCESS;

    if (!p_qnn_data)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Invalid input parameter");
        return MODULE_QNN_NULL_REF;
    }

    //Allocate memory for input tensors ( use POSAL APIs for Audio PD only)
    Qnn_Tensor_t *input_buffer  = NULL;
    Qnn_Tensor_t **inputs = &input_buffer;
    *(inputs) = (Qnn_Tensor_t*)posal_memory_malloc( sizeof(Qnn_Tensor_t) * p_qnn_data->input_count,  p_qnn_data->heap_id);

    if (*inputs == NULL)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Fail to allocate memory for input buffer");
        result = MODULE_QNN_RET_FAIL;
        goto bail;
    }
    memcpy(*inputs, p_qnn_data->input_tensors, sizeof(Qnn_Tensor_t) * p_qnn_data->input_count);

    Qnn_Tensor_t* input = *inputs;
    for (int i = 0; i < p_qnn_data->input_count; i++)
    {
        Qnn_Tensor_t* tensor = &input[i];
        tensor->v1.memType = QNN_TENSORMEMTYPE_RAW;
        p_qnn_data->input_tensors_size[i] = calculate_tensor_size(tensor);

        // to handle invalid input size.
        if (p_qnn_data->input_tensors_size[i] == 0)
        {
            MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Invalid Input Tensor size,");
            result = MODULE_QNN_RET_FAIL;
            goto bail;
        }

        tensor->v1.clientBuf.data = (uint8_t *)posal_memory_aligned_malloc(p_qnn_data->input_tensors_size[i],
                                                                           p_qnn_data->buffer_start_addr_alignment,
                                                                           p_qnn_data->heap_id);

        if (!tensor->v1.clientBuf.data)
        {
            MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Fail to allocate memory for input's clientBuf");
            result = MODULE_QNN_RET_FAIL;
            goto bail;
        }
        tensor->v1.clientBuf.dataSize = p_qnn_data->input_tensors_size[i];

        //Display attributes of each input tensors
        MQNN_DBG(p_qnn_data, DBG_HIGH_PRIO, "************  input_%d info *********** ,", i);
        MQNN_DBG(p_qnn_data, DBG_HIGH_PRIO, "input[%d]'s address  = %p", i, tensor);
        MQNN_DBG(p_qnn_data, DBG_HIGH_PRIO, "input[%d]'s name  = %s", i, tensor->v1.name);
        MQNN_DBG(p_qnn_data, DBG_HIGH_PRIO, "input[%d]'s dataFormat  = %d", i, tensor->v1.dataFormat);
        MQNN_DBG(p_qnn_data, DBG_HIGH_PRIO, "input[%d]'s ID  = %d", i, tensor->v1.id);
        MQNN_DBG(p_qnn_data, DBG_HIGH_PRIO, "input[%d]'s clientbuffer address = %p", i, tensor->v1.clientBuf.data);
        MQNN_DBG(p_qnn_data, DBG_HIGH_PRIO, "input[%d]'s clientbuffer Datasize (in bytes) = %d", i, tensor->v1.clientBuf.dataSize);
        MQNN_DBG(p_qnn_data, DBG_HIGH_PRIO, "input[%d]'s rank = %d", i, tensor->v1.rank);

        if (tensor->v1.rank != 0)
        {
            uint32_t* dimensions = tensor->v1.dimensions;
            for (int j = 0; j < tensor->v1.rank; j++)
            {
                MQNN_DBG(p_qnn_data, DBG_HIGH_PRIO, "input[%d]'s dimension[%d] = %d",
                         i, j, (uint32_t)dimensions[j]);
            }
        }

    }
    p_qnn_data->input_tensors = input_buffer;


    //Allocate memory for output tensors ( use POSAL APIs for Audio PD only)
    Qnn_Tensor_t *output_buffer  = NULL;
    Qnn_Tensor_t **outputs = &output_buffer;
    *(outputs) = (Qnn_Tensor_t*)posal_memory_malloc(sizeof(Qnn_Tensor_t) * p_qnn_data->output_count,  p_qnn_data->heap_id);

    if (*outputs == NULL)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Fail to allocate memory for output buffer");
        result = MODULE_QNN_RET_FAIL;
        goto bail;
    }
    memcpy(*outputs, p_qnn_data->output_tensors, sizeof(Qnn_Tensor_t) * p_qnn_data->output_count);

    Qnn_Tensor_t* output = *outputs;
    for (int i = 0; i < p_qnn_data->output_count; i++)
    {
        Qnn_Tensor_t* tensor = &output[i];
        tensor->v1.memType = QNN_TENSORMEMTYPE_RAW;
        p_qnn_data->output_tensors_size[i] = calculate_tensor_size(tensor);

        // to handle invalid output size.
        if (p_qnn_data->output_tensors_size[i] == 0)
        {
            MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Invalid Output Tensor size,");
            result = MODULE_QNN_RET_FAIL;
            goto bail;
        }
        tensor->v1.clientBuf.data = (uint8_t *)posal_memory_aligned_malloc(  p_qnn_data->output_tensors_size[i],
                                                                             p_qnn_data->buffer_start_addr_alignment,
                                                                             p_qnn_data->heap_id);
        if (!tensor->v1.clientBuf.data)
        {
            MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Fail to allocate memory for output clientBuf");
            result = MODULE_QNN_RET_FAIL;
            goto bail;
        }
        tensor->v1.clientBuf.dataSize = p_qnn_data->output_tensors_size[i];

        //Display attributes of each output  tensors
        MQNN_DBG(p_qnn_data, DBG_HIGH_PRIO, "************  output_%d info *********** ,", i);
        MQNN_DBG(p_qnn_data, DBG_HIGH_PRIO, "output[%d]'s address  = %p", i, tensor);
        MQNN_DBG(p_qnn_data, DBG_HIGH_PRIO, "output[%d]'s name  = %s", i, tensor->v1.name);
        MQNN_DBG(p_qnn_data, DBG_HIGH_PRIO, "output[%d]'s dataFormat  = %d", i, tensor->v1.dataFormat);
        MQNN_DBG(p_qnn_data, DBG_HIGH_PRIO, "output[%d]'s ID  = %d", i, tensor->v1.id);
        MQNN_DBG(p_qnn_data, DBG_HIGH_PRIO, "output[%d]'s clientbuffer address = %p", i, tensor->v1.clientBuf.data);
        MQNN_DBG(p_qnn_data, DBG_HIGH_PRIO, "output[%d]'s clientbuffer Datasize (in bytes) = %d", i, tensor->v1.clientBuf.dataSize);
        MQNN_DBG(p_qnn_data, DBG_HIGH_PRIO, "output[%d]'s rank = %d", i, tensor->v1.rank);

        if (tensor->v1.rank != 0)
        {
            uint32_t* dimensions = tensor->v1.dimensions;
            for (int j = 0; j < tensor->v1.rank; j++)
            {
                MQNN_DBG(p_qnn_data, DBG_HIGH_PRIO, "output[%d]'s dimension[%d] = %d",
                         i, j, (uint32_t)dimensions[j]);
            }
        }
    }
    p_qnn_data->output_tensors = output_buffer;
    return MODULE_QNN_RET_SUCCESS;

    bail:
    if (result != MODULE_QNN_RET_SUCCESS)
    {
        if (input_buffer != NULL)
        {
            posal_memory_free(input_buffer);
        }
        /* Reset all input/output pointers */
        reset_input_output_info(p_qnn_data);
    }
    return result;
}


/* Function to update input output tensors */
module_qnn_result_t module_qnn_update_inout_tensors(qnn_data_t *p_qnn_data)
{
    module_qnn_result_t      result = MODULE_QNN_RET_SUCCESS;

    // Retrive Graph Input Output info
    p_qnn_data->input_count = p_qnn_data->graph_info->graphInfoV1.numGraphInputs;
    p_qnn_data->input_tensors = p_qnn_data->graph_info->graphInfoV1.graphInputs;
    p_qnn_data->output_count = p_qnn_data->graph_info->graphInfoV1.numGraphOutputs;
    p_qnn_data->output_tensors = p_qnn_data->graph_info->graphInfoV1.graphOutputs;

    MQNN_DBG(p_qnn_data, DBG_HIGH_PRIO, "No. of input tensors = %d", p_qnn_data->input_count);
    MQNN_DBG(p_qnn_data, DBG_HIGH_PRIO, "No. of output tensors = %d", p_qnn_data->output_count);

    result = module_qnn_allocate_tensors(p_qnn_data);
    if (result != MODULE_QNN_RET_SUCCESS)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Failed to allocate input/output tensors !!, error = %d", result);
        return MODULE_QNN_RET_FAIL;
    }

    return MODULE_QNN_RET_SUCCESS;
}

/* Function to store QNN model */
module_qnn_result_t module_qnn_store_model(qnn_data_t *p_qnn_data, uint8_t *model_ptr, uint32_t model_size)
{
    if (!p_qnn_data || !model_ptr || !model_size)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Invalid input arguments");
        return MODULE_QNN_RET_BAD_PARAM;
    }

    if (MODULE_QNN_STATE_INIT != p_qnn_data->state)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Cur state = %d, expected MODULE_QNN_STATE_INIT", p_qnn_data->state);
        return MODULE_QNN_RET_BAD_STATE;
    }

    /* Allocate model memory and copy the model */

    p_qnn_data->binary_buffer = (uint8_t *)posal_memory_aligned_malloc(model_size,  p_qnn_data->buffer_start_addr_alignment, p_qnn_data->heap_id);
    if (!p_qnn_data->binary_buffer)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Failed to allocate memory for binary_buffer");
        return MODULE_QNN_RET_FAIL;
    }

    memscpy(p_qnn_data->binary_buffer, model_size, model_ptr, model_size);
    p_qnn_data->binary_size = model_size;

    MQNN_DBG(p_qnn_data, DBG_HIGH_PRIO, "p_qnn_data->binary_buffer address = %p ,"
                                        "p_qnn_data->binary_size = %d",
             p_qnn_data->binary_buffer,
             p_qnn_data->binary_size);

    /* Change the state to model received */
    p_qnn_data->state = MODULE_QNN_STATE_MODEL_RVCD;
    return MODULE_QNN_RET_SUCCESS;
}


/* Helper function to release QNN model */
static module_qnn_result_t module_qnn_release_model(qnn_data_t *p_qnn_data)
{
    if (!p_qnn_data)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Invalid input arguments");
        return MODULE_QNN_RET_BAD_PARAM;
    }
    if (MODULE_QNN_STATE_MODEL_RVCD != p_qnn_data->state)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Cur state = %d, expected MODULE_QNN_STATE_MODEL_RVCD", p_qnn_data->state);
        return MODULE_QNN_RET_BAD_STATE;
    }

    /* Free binary buffer memory */
    if (p_qnn_data->binary_buffer)
    {
        posal_memory_aligned_free(p_qnn_data->binary_buffer);
        p_qnn_data->binary_buffer = NULL;
    }
    p_qnn_data->binary_size = 0;

    /* Change the state to init */
    p_qnn_data->state = MODULE_QNN_STATE_INIT;
    return MODULE_QNN_RET_SUCCESS;
}

/* Helper function to get model info */
static module_qnn_result_t module_qnn_get_model_info(qnn_data_t *p_qnn_data)
{
    qnn_result_t  qnn_result = QNN_SUCCESS;
    module_qnn_result_t   result     = MODULE_QNN_RET_SUCCESS;

    p_qnn_data->rt_ver = (Qnn_ApiVersion_t)QNN_API_VERSION_INIT;
    qnn_result = p_qnn_data->lpai_interface.backendGetApiVersion(&p_qnn_data->rt_ver);
    if (qnn_result != QNN_SUCCESS)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Fail to get LPAI Backend API version : err = %d", qnn_result);
        return MODULE_QNN_RET_FAIL;
    }
    MQNN_DBG(p_qnn_data,  DBG_MED_PRIO, "QNN Core API version  : %u . %u  . %d" ,
             p_qnn_data->rt_ver.coreApiVersion.major,
             p_qnn_data->rt_ver.coreApiVersion.minor,
             p_qnn_data->rt_ver.coreApiVersion.patch);

    MQNN_DBG(p_qnn_data,  DBG_MED_PRIO, "LPAI Backend API version  : %u . %u . %d" ,
             p_qnn_data->rt_ver.backendApiVersion.major,
             p_qnn_data->rt_ver.backendApiVersion.minor,
             p_qnn_data->rt_ver.backendApiVersion.patch);

    return result;
}

/* function to set core affinity*/
module_qnn_result_t module_qnn_set_core_affinity(qnn_data_t *p_qnn_data)
{
    module_qnn_result_t result     = MODULE_QNN_RET_SUCCESS;
    qnn_result_t qnn_result = QNN_SUCCESS;

    if (!p_qnn_data)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Invalid input arguments");
        return MODULE_QNN_RET_BAD_PARAM;
    }

    // Set core Affinity
    QnnLpaiGraph_CustomConfig_t core_affinity= { .option = QNN_LPAI_GRAPH_SET_CFG_CORE_AFFINITY,
            .config = &(QnnLpaiGraph_CoreAffinity_t)
                    {QNN_LPAI_GRAPH_CORE_AFFINITY_SOFT, 0}
    };

    QnnGraph_Config_t custom_config = {.option = QNN_GRAPH_CONFIG_OPTION_CUSTOM,
            .customConfig = &core_affinity};

    QnnGraph_Config_t *graph_configs[2] = {0};
    graph_configs[0] = &custom_config;

    qnn_result  =  p_qnn_data->lpai_interface.graphSetConfig(p_qnn_data->graph_h,
                                                             (const QnnGraph_Config_t **)graph_configs);
    if (qnn_result != QNN_SUCCESS)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Fail to set core affinity : err = %d", qnn_result);
        return MODULE_QNN_RET_FAIL;
    }
    MQNN_DBG(p_qnn_data, DBG_HIGH_PRIO, "CORE AFFINITY set successfully");

    return result;
}

/* Function to set client perf configs */
module_qnn_result_t module_qnn_set_client_perf_config(qnn_data_t *p_qnn_data)
{
    module_qnn_result_t result = MODULE_QNN_RET_SUCCESS;
    qnn_result_t  qnn_result = QNN_SUCCESS;

    if (!p_qnn_data)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Invalid input arguments");
        return MODULE_QNN_RET_BAD_PARAM;
    }
    // Set client perf config
    QnnLpaiGraph_CustomConfig_t custom_graph_config = {.option = QNN_LPAI_GRAPH_SET_CFG_PERF_CFG,
            .config = &(QnnLpaiGraph_PerfCfg_t){
                    MLA_FRAMES_PER_SECOND,
                    MLA_FTRT_RATIO,
                    QNN_LPAI_GRAPH_CLIENT_PERF_TYPE_NON_REAL_TIME}
    };

    QnnGraph_Config_t custom_config = {.option = QNN_GRAPH_CONFIG_OPTION_CUSTOM,
            .customConfig = &custom_graph_config};

    QnnGraph_Config_t *graph_configs[2] = {0};
    graph_configs[0] = &custom_config;

    qnn_result  =  p_qnn_data->lpai_interface.graphSetConfig(p_qnn_data->graph_h,
                                                             (const QnnGraph_Config_t **)graph_configs);
    if (qnn_result != QNN_SUCCESS)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Fail to set client perf config : err = %d", qnn_result);
        return  MODULE_QNN_RET_FAIL;
    }
    MQNN_DBG(p_qnn_data, DBG_HIGH_PRIO, "CLIENT PERF CONFIG set successfully");
    return result;
}

/* Helper Function to get scratch memory size*/
static module_qnn_result_t module_qnn_get_scratch_mem_size(qnn_data_t * p_qnn_data,
                                                           uint32_t *scratch_mem_size)
{
    qnn_result_t         qnn_result = QNN_SUCCESS;
    module_qnn_result_t  result     = MODULE_QNN_RET_SUCCESS;
    if (!p_qnn_data)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Invalid input arguments");
        return MODULE_QNN_RET_BAD_PARAM;
    }
    QnnGraph_Property_t custom_prop = {.option = QNN_GRAPH_PROPERTY_OPTION_CUSTOM,
            .customProperty =  &(QnnLpaiGraph_CustomProperty_t)
                    { QNN_LPAI_GRAPH_GET_PROP_SCRATCH_MEM_SIZE,
                      scratch_mem_size}};

    QnnGraph_Property_t *scratch_props[2] = {0};
    scratch_props[0] = &custom_prop;
    qnn_result  = p_qnn_data->lpai_interface.graphGetProperty(p_qnn_data->graph_h,
                                                              (QnnGraph_Property_t **)scratch_props);

    if (qnn_result != QNN_SUCCESS)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Failed to get scratch memory size : "
                                             "graphGetProperty 's error = %d", qnn_result);
        return MODULE_QNN_RET_FAIL;
    }
    return result;
}

/* Function to set scratch memory comfigs*/
module_qnn_result_t module_qnn_set_scratch_config(qnn_data_t * p_qnn_data,
                                                  uint32_t * scratch_mem_size,
                                                  uint8_t * scratch_mem)
{
    qnn_result_t         qnn_result = QNN_SUCCESS;
    module_qnn_result_t  result     = MODULE_QNN_RET_SUCCESS;
    if (!p_qnn_data)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Invalid input arguments");
        return MODULE_QNN_RET_BAD_PARAM;
    }
    QnnLpaiGraph_Mem_t scratch_memory = {  .memType = SCRATCH_BUFFER_MEM_TYPE,
            .size = *scratch_mem_size,
            .addr = scratch_mem};

    QnnLpaiGraph_CustomConfig_t custom_scratch_config = {.option = QNN_LPAI_GRAPH_SET_CFG_SCRATCH_MEM,
            .config = &scratch_memory};

    QnnGraph_Config_t custom_config = {.option = QNN_GRAPH_CONFIG_OPTION_CUSTOM,
            .customConfig = &custom_scratch_config };

    QnnGraph_Config_t *scratch_configs[2] = {0};
    scratch_configs[0] = &custom_config;

    qnn_result  = p_qnn_data->lpai_interface.graphSetConfig( p_qnn_data->graph_h,
                                                             (const QnnGraph_Config_t **)scratch_configs);
    if (qnn_result != QNN_SUCCESS)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO,   "Fail to set scratch memory config : "
                                               "graphSetConfig's error = %d", qnn_result);
        return MODULE_QNN_RET_FAIL;
    }
    MQNN_DBG(p_qnn_data, DBG_HIGH_PRIO, "Scratch memory configuration updated successfully");
    return result;
}

/* Helper function to get persistent  memory size*/
static module_qnn_result_t module_qnn_get_persistent_mem_size(qnn_data_t * p_qnn_data,
                                                              uint32_t *persistent_mem_size )
{
    qnn_result_t         qnn_result = QNN_SUCCESS;
    module_qnn_result_t  result     = MODULE_QNN_RET_SUCCESS;
    if (!p_qnn_data)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Invalid input arguments");
        return MODULE_QNN_RET_BAD_PARAM;
    }
    QnnGraph_Property_t custom_prop = {.option = QNN_GRAPH_PROPERTY_OPTION_CUSTOM,
            .customProperty = &(QnnLpaiGraph_CustomProperty_t )
                    {  QNN_LPAI_GRAPH_GET_PROP_PERSISTENT_MEM_SIZE,
                       persistent_mem_size}};

    QnnGraph_Property_t *persistent_props[2] = {0};
    persistent_props[0] = &custom_prop;

    qnn_result  = p_qnn_data->lpai_interface.graphGetProperty(p_qnn_data->graph_h,
                                                              (QnnGraph_Property_t **)persistent_props);

    if (qnn_result != QNN_SUCCESS)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO,   "Failed to get persistent memory size , error = %d", qnn_result);
        return MODULE_QNN_RET_FAIL;
    }
    return result;
}

/* Function to set persistent memory configs*/
module_qnn_result_t module_qnn_set_persistent_config(qnn_data_t * p_qnn_data,
                                                     uint32_t * persistent_mem_size,
                                                     uint8_t * persistent_mem)
{
    qnn_result_t         qnn_result = QNN_SUCCESS;
    module_qnn_result_t  result     = MODULE_QNN_RET_SUCCESS;
    if (!p_qnn_data)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Invalid input arguments");
        return MODULE_QNN_RET_BAD_PARAM;
    }

    QnnLpaiGraph_Mem_t persistent_memory = {  .memType = PERSISTENT_BUFFER_MEM_TYPE,
            .size = *persistent_mem_size,
            .addr =  persistent_mem};

    QnnLpaiGraph_CustomConfig_t custom_persistent_config = { .option = QNN_LPAI_GRAPH_SET_CFG_PERSISTENT_MEM,
            .config = &persistent_memory};

    QnnGraph_Config_t  custom_config = {.option = QNN_GRAPH_CONFIG_OPTION_CUSTOM,
            .customConfig = &custom_persistent_config};

    QnnGraph_Config_t *persistent_configs[2] = {0};
    persistent_configs[0] = &custom_config;

    qnn_result  = p_qnn_data->lpai_interface.graphSetConfig( p_qnn_data->graph_h,
                                                             (const QnnGraph_Config_t **)persistent_configs);
    if (qnn_result != QNN_SUCCESS)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO,   "Fail to set persistent memory config , error = %d", qnn_result);
        return MODULE_QNN_RET_FAIL;
    }
    MQNN_DBG(p_qnn_data, DBG_HIGH_PRIO, "Persistence memory configuration updated successfully");
    return result;
}

/* Function to set graph priority*/
module_qnn_result_t module_qnn_set_priority_config(qnn_data_t * p_qnn_data)
{

    qnn_result_t         qnn_result = QNN_SUCCESS;
    module_qnn_result_t  result     = MODULE_QNN_RET_SUCCESS;
    if (!p_qnn_data)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Invalid input arguments");
        return MODULE_QNN_RET_BAD_PARAM;
    }

    QnnGraph_Config_t custom_config =   {  .option   = QNN_GRAPH_CONFIG_OPTION_PRIORITY,
            .priority = QNN_PRIORITY_DEFAULT};

    QnnGraph_Config_t *graph_configs[2] = {0};
    graph_configs[0] = &custom_config;

    qnn_result = p_qnn_data->lpai_interface.graphSetConfig( p_qnn_data->graph_h,
                                                            (const QnnGraph_Config_t **)graph_configs);
    if (qnn_result != QNN_SUCCESS)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO,   "Fail to set graph priority , error = %d", qnn_result);
        return MODULE_QNN_RET_FAIL;
    }
    MQNN_DBG(p_qnn_data, DBG_HIGH_PRIO, "Graph Priority has been set successfully.");
    return result;
}

/* Function to load QNN model*/
module_qnn_result_t module_qnn_load_model(qnn_data_t *p_qnn_data)
{
    qnn_result_t         qnn_result = QNN_SUCCESS;
    module_qnn_result_t  result     = MODULE_QNN_RET_SUCCESS;
    if (!p_qnn_data)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Invalid input arguments");
        return MODULE_QNN_RET_BAD_PARAM;
    }

    if (MODULE_QNN_STATE_MODEL_RVCD != p_qnn_data->state)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Cur state = %d, expected MODULE_QNN_STATE_MODEL_RVCD", p_qnn_data->state);
        return MODULE_QNN_RET_BAD_STATE;
    }

    //Create context from serialized binary
    QnnContext_Config_t context_config = { .option = QNN_CONTEXT_CONFIG_PERSISTENT_BINARY,
            .isPersistentBinary = 1};
    QnnContext_Config_t *context_configs[2]  = {0};
    context_configs[0] = &context_config;

    qnn_result =  p_qnn_data->lpai_interface.contextCreateFromBinary(p_qnn_data->backend_h,
                                                                     NULL,
                                                                     (const QnnContext_Config_t**)(context_configs),
                                                                     p_qnn_data->binary_buffer,
                                                                     p_qnn_data->binary_size,
                                                                     &p_qnn_data->context_h,
                                                                     NULL);

    if (qnn_result != QNN_SUCCESS)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Failed to created context from a stored binary", qnn_result);
        return    MODULE_QNN_RET_FAIL;
    }
    MQNN_DBG(p_qnn_data, DBG_HIGH_PRIO, " Successfully created context from a stored binary");

    // Create qnn system context
    result = p_qnn_data->qnn_system_interface.systemContextCreate(&p_qnn_data->qnn_system_context_h);
    if (result != MODULE_QNN_RET_SUCCESS)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Failed to create qnn system context,  error = %d", result);
        return MODULE_QNN_RET_FAIL;
    }
    MQNN_DBG(p_qnn_data, DBG_HIGH_PRIO, " Successfully created qnn system context");

    // get serialized binary buffer info
    result =  p_qnn_data->qnn_system_interface.systemContextGetBinaryInfo( p_qnn_data->qnn_system_context_h,
                                                                           p_qnn_data->binary_buffer,
                                                                           p_qnn_data->binary_size,
                                                                           &p_qnn_data->binary_info,
                                                                           &p_qnn_data->binary_info_Size);

    if (result != MODULE_QNN_RET_SUCCESS)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Failed to get serialized binary buffer info !!, error = %d", result);
        return MODULE_QNN_RET_FAIL;
    }

    p_qnn_data->graph_info = p_qnn_data->binary_info->contextBinaryInfoV1.graphs;
    p_qnn_data->graph_name = p_qnn_data->graph_info->graphInfoV1.graphName;
    MQNN_DBG(p_qnn_data, DBG_HIGH_PRIO, "Graph Name = %s  ", p_qnn_data->graph_name);

    // retrieve graph handle  (assuming one graph per context binary)
    qnn_result =  p_qnn_data->lpai_interface.graphRetrieve(  p_qnn_data->context_h,
                                                             p_qnn_data->graph_name,
                                                             &p_qnn_data->graph_h);

    if (qnn_result != QNN_SUCCESS)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Failed to retrieve graph!!", qnn_result);
        return    MODULE_QNN_RET_FAIL;
    }

    /* Model loaded successfully, move the loaded state now,
     * so if something fails here after we know we have to unload the model */
    p_qnn_data->state = MODULE_QNN_STATE_MODEL_LOADED;

    result = module_qnn_get_model_info(p_qnn_data);
    if (MODULE_QNN_RET_SUCCESS != result)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Fail to get model info, error %d", result);
        goto bail;
    }

    /* Get scratch memory size  */
    p_qnn_data->scratch_mem_size = 0;
    result = module_qnn_get_scratch_mem_size(p_qnn_data, &p_qnn_data->scratch_mem_size);

    if (result != MODULE_QNN_RET_SUCCESS)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO," Fail to get scratch memory size info, error %d", result);
        result = MODULE_QNN_RET_FAIL;
        goto bail;
    }
    // Allocate  scratch memory
    MQNN_DBG(p_qnn_data, DBG_HIGH_PRIO, "Allocating %u bytes of scratch memory", p_qnn_data->scratch_mem_size);
    p_qnn_data->scratch_mem = (uint8_t *)posal_memory_malloc(p_qnn_data->scratch_mem_size, p_qnn_data->heap_id);

    if(p_qnn_data->scratch_mem == NULL)
    {
        MQNN_DBG(p_qnn_data, DBG_HIGH_PRIO, "Failed to allocate scratch  memory", p_qnn_data->scratch_mem_size);
        result = MODULE_QNN_RET_FAIL;
        goto bail;
    }

    // Set scratch memory config
    result = module_qnn_set_scratch_config( p_qnn_data,
                                            &p_qnn_data->scratch_mem_size,
                                            p_qnn_data->scratch_mem);
    if (result != MODULE_QNN_RET_SUCCESS)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Fail to set scratch memory config , error = %d", qnn_result);
        result = MODULE_QNN_RET_FAIL;
        goto bail;
    }

    /* get persistent memory size */

    p_qnn_data->persistent_mem_size = 0;
    result = module_qnn_get_persistent_mem_size(p_qnn_data, &p_qnn_data->persistent_mem_size);
    if (result != MODULE_QNN_RET_SUCCESS)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO," Fail to get persistent memory size info, error %d", result);
        result = MODULE_QNN_RET_FAIL;
        goto bail;
    }
    // Allocate  persistent  memory
    MQNN_DBG(p_qnn_data, DBG_HIGH_PRIO, "Allocating %u bytes of Persistent memory", p_qnn_data->persistent_mem_size);
    p_qnn_data->persistent_mem = (uint8_t *)posal_memory_malloc(p_qnn_data->persistent_mem_size, p_qnn_data->heap_id);

    if(p_qnn_data->persistent_mem == NULL)
    {
        MQNN_DBG(p_qnn_data, DBG_HIGH_PRIO, "Failed to allocate persistent memory", p_qnn_data->persistent_mem_size);
        result = MODULE_QNN_RET_FAIL;
        goto bail;
    }

    // Set persistent memory config
    result = module_qnn_set_persistent_config(p_qnn_data,
                                              &p_qnn_data->persistent_mem_size,
                                              p_qnn_data->persistent_mem);
    if (result != MODULE_QNN_RET_SUCCESS)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Fail to set persistent memory config , error = %d", qnn_result);
        result = MODULE_QNN_RET_FAIL;
        goto bail;
    }

#if (FLAGS_USE_NPU == 1)
    // set client perf config
   result = module_qnn_set_client_perf_config(p_qnn_data);

   if (MODULE_QNN_RET_SUCCESS != result)
   {
      MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Fail to set client perf config , error %d", result);
      goto bail;
   }
   //set core affinity
   result = module_qnn_set_core_affinity(p_qnn_data);
   if (MODULE_QNN_RET_SUCCESS != result)
   {
      MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Fail to set core affinity , error %d", result);
      goto bail;
   }
#endif // #if (FLAGS_USE_NPU == 1)

    // Set graph priority
    result = module_qnn_set_priority_config(p_qnn_data);
    if (MODULE_QNN_RET_SUCCESS != result)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Fail to set graph priority  , error %d", result);
        goto bail;
    }

    /*ONLY LPAI Specific : Finalize graph only after scratch and persistent memory allocation */
    qnn_result = p_qnn_data->lpai_interface.graphFinalize(p_qnn_data->graph_h,NULL, NULL);
    if (QNN_SUCCESS != qnn_result)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "QnnGraph_finalize failed with error %d", qnn_result);
        result = MODULE_QNN_RET_FAIL;
        goto bail;
    }

    result = module_qnn_update_inout_tensors(p_qnn_data);
    if (MODULE_QNN_RET_SUCCESS != result)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Fail to setup input/output tensor, error = %d", result);
        result = MODULE_QNN_RET_FAIL;
        goto bail;
    }

    /* we can process the data now, move to ready state */
    p_qnn_data->state = MODULE_QNN_STATE_READY;

    return MODULE_QNN_RET_SUCCESS;

    bail:
    /* Free allocated memory */
    if (p_qnn_data->scratch_mem != NULL)
    {
        posal_memory_free(p_qnn_data->scratch_mem);
        p_qnn_data->scratch_mem = NULL;
    }

    if (p_qnn_data->persistent_mem != NULL)
    {
        posal_memory_free(p_qnn_data->persistent_mem);
        p_qnn_data->persistent_mem = NULL;
    }

    if (MODULE_QNN_STATE_MODEL_LOADED == p_qnn_data->state)
    {

        /* Unload the model */
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Load model failed, unloading qnn model");
        result = module_qnn_unload_model(p_qnn_data);
        if (MODULE_QNN_RET_SUCCESS != result)
        {
            MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Fail to unload model, error %d", result);
            return MODULE_QNN_RET_FAIL;
        }
    }

    return result;
}

/* Function to store and load QNN model */
module_qnn_result_t module_qnn_store_and_load_model(qnn_data_t *p_qnn_data, uint8_t *model_ptr, uint32_t model_size)
{
    module_qnn_result_t result = MODULE_QNN_RET_SUCCESS;

    if (!p_qnn_data)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Invalid input arguments");
        return MODULE_QNN_RET_BAD_PARAM;
    }

    if (MODULE_QNN_STATE_INIT != p_qnn_data->state)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Cur state = %d, expected MODULE_QNN_STATE_INIT", p_qnn_data->state);
        return MODULE_QNN_RET_BAD_STATE;
    }

    /* Store new qnn model */
    result = module_qnn_store_model(p_qnn_data, model_ptr, model_size);
    if (MODULE_QNN_RET_SUCCESS != result)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Store qnn model failed, err = %d", result);
        return MODULE_QNN_RET_FAIL;
    }

    /* Load qnn model  */
    MQNN_DBG(p_qnn_data, DBG_HIGH_PRIO, "Loading qnn Model");
    result = module_qnn_load_model(p_qnn_data);

    if (MODULE_QNN_RET_SUCCESS != result)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Fail to load qnn model, err = %d", result);
        MQNN_DBG(p_qnn_data, DBG_HIGH_PRIO, "Releasing qnn model...");
        result = module_qnn_release_model(p_qnn_data);
        if (MODULE_QNN_RET_SUCCESS != result)
        {
            MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Fail to release qnn model, err = %d", result);
        }
        return MODULE_QNN_RET_FAIL;
    }
    return result;
}

/* Funtion to execute the finalized graph
* Assuming input is quantized, otherwise data Quantization and
* layout will be required before executing the graph */
module_qnn_result_t module_qnn_execute(qnn_data_t *p_qnn_data,
                                       uint8_t *   input,
                                       uint32_t    input_len,
                                       uint8_t *   output,
                                       uint32_t    output_len)
{
    module_qnn_result_t result  = MODULE_QNN_RET_SUCCESS;
    qnn_result_t qnn_result = QNN_SUCCESS;
    uint32_t  input_offset  = 0;
    uint32_t  input_len_rem = input_len;
    uint32_t  qnn_input_len = p_qnn_data->input_tensors_size[0];


    if (MODULE_QNN_STATE_READY != p_qnn_data->state)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Cur state = %d, expected MODULE_QNN_STATE_READY", p_qnn_data->state);
        return MODULE_QNN_RET_BAD_STATE;
    }

    while (input_len_rem)
    {
        if ((input_len_rem + p_qnn_data->qnn_input_offset) <= qnn_input_len)
        {
            /* We can accomodate whole input here */
            memcpy(  (uint32_t *)p_qnn_data->input_tensors[0].v1.clientBuf.data + p_qnn_data->qnn_input_offset,
                     input,
                     input_len_rem);

            p_qnn_data->qnn_input_offset += input_len_rem;
            input_len_rem = 0;
            /* No need to update input offset as whole input is consumed */
        }
        else
        {
            memcpy( (uint32_t *) p_qnn_data->input_tensors[0].v1.clientBuf.data + p_qnn_data->qnn_input_offset,
                    input + input_offset,
                    qnn_input_len - p_qnn_data->qnn_input_offset);

            input_len_rem -=  qnn_input_len - p_qnn_data->qnn_input_offset;
            input_offset += qnn_input_len - p_qnn_data->qnn_input_offset;
            p_qnn_data->qnn_input_offset += qnn_input_len - p_qnn_data->qnn_input_offset;
        }

        if (qnn_input_len == p_qnn_data->qnn_input_offset)
        {

            p_qnn_data->qnn_input_offset = 0;
            MQNN_DBG_ISLAND(  p_qnn_data, DBG_HIGH_PRIO, "Calling QnnGraph_execute for graph handle %p",
                              p_qnn_data->graph_h);
            //Graph Execute
            qnn_result = p_qnn_data->lpai_interface.graphExecute(p_qnn_data->graph_h,
                                                                 (const Qnn_Tensor_t * )p_qnn_data->input_tensors,
                                                                 p_qnn_data->input_count,
                                                                 p_qnn_data->output_tensors,
                                                                 p_qnn_data->output_count,
                                                                 NULL,
                                                                 NULL);

            if (qnn_result == (Qnn_ErrorHandle_t)QNN_GRAPH_ERROR_EARLY_TERMINATION)
            {
                MQNN_DBG_ISLAND(  ((int)p_qnn_data), DBG_ERROR_PRIO,"QnnGraph_execute terminated early due to "
                                                                    " insufficient data for graph handle %p,   error %d", p_qnn_data->graph_h, qnn_result);
                result = MODULE_QNN_RET_FAIL;
            }
            else if (qnn_result != QNN_SUCCESS)
            {
                MQNN_DBG_ISLAND(  ((int)p_qnn_data), DBG_ERROR_PRIO,"QnnGraph_execute failed for graph handle %p,"
                                                                    " error %d", p_qnn_data->graph_h, qnn_result);
                result = MODULE_QNN_RET_FAIL;
            }
        }
    }
    return result;
}

/* Function to unload the model*/
module_qnn_result_t module_qnn_unload_model(qnn_data_t *p_qnn_data)
{
    qnn_result_t  qnn_result       = QNN_SUCCESS;
    module_qnn_result_t result     = MODULE_QNN_RET_SUCCESS;

    if (!p_qnn_data)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Invalid input arguments");
        return MODULE_QNN_RET_BAD_PARAM;
    }

    if ((MODULE_QNN_STATE_MODEL_LOADED != p_qnn_data->state) && (MODULE_QNN_STATE_READY != p_qnn_data->state))
    {
        MQNN_DBG(p_qnn_data,
                 DBG_ERROR_PRIO,
                 "Cur state = %d, expected MODULE_QNN_STATE_MODEL_LOADED/READY",
                 p_qnn_data->state);
        return MODULE_QNN_RET_BAD_STATE;
    }

    /* free Context handle now  */
    if (p_qnn_data->context_h != NULL)
    {
        qnn_result = p_qnn_data->lpai_interface.contextFree(p_qnn_data->context_h, NULL);
        if (QNN_SUCCESS != qnn_result)
        {
            MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Fail to free Context handle");
            return MODULE_QNN_RET_FAIL;
        }
    }

    /* free backend handle now  */
    if (p_qnn_data->backend_h != NULL)
    {
        qnn_result = p_qnn_data->lpai_interface.backendFree(p_qnn_data->backend_h);
        if (QNN_SUCCESS != qnn_result)
        {
            MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Fail to free Backend handle");
            return MODULE_QNN_RET_FAIL;
        }
    }

    /* Free qnn system context */
    if (p_qnn_data->qnn_system_context_h != NULL)
    {
        qnn_result = p_qnn_data->qnn_system_interface.systemContextFree(p_qnn_data->qnn_system_context_h);
        if (QNN_SUCCESS != qnn_result)
        {
            MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Fail to free  Qnn System Context handle");
            return MODULE_QNN_RET_FAIL;
        }
    }

    /* If current state is ready, transition to loaded first  */
    if (MODULE_QNN_STATE_READY == p_qnn_data->state)
    {
        if (p_qnn_data->scratch_mem)
        {
            posal_memory_free(p_qnn_data->scratch_mem);
            p_qnn_data->scratch_mem      = NULL;
            p_qnn_data->scratch_mem_size = 0;
        }

        if (p_qnn_data->persistent_mem)
        {
            posal_memory_free(p_qnn_data->persistent_mem);
            p_qnn_data->persistent_mem      = NULL;
            p_qnn_data->persistent_mem_size = 0;
        }

        result = reset_input_output_info(p_qnn_data);
        if (MODULE_QNN_RET_SUCCESS != result)
        {
            MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Fail to reset input output buffers, %d", result);
            return MODULE_QNN_RET_FAIL;
        }
        p_qnn_data->state = MODULE_QNN_STATE_MODEL_LOADED;
    }
    p_qnn_data->state = MODULE_QNN_STATE_MODEL_RVCD;

    return result;
}


/* Function to unload and release the model*/
module_qnn_result_t module_qnn_unload_and_release_model(qnn_data_t *p_qnn_data)
{
    module_qnn_result_t result = MODULE_QNN_RET_SUCCESS;

    if (!p_qnn_data)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Invalid input arguments");
        return MODULE_QNN_RET_BAD_PARAM;
    }

    if ((MODULE_QNN_STATE_MODEL_LOADED != p_qnn_data->state) && (MODULE_QNN_STATE_READY != p_qnn_data->state) &&
        (MODULE_QNN_STATE_MODEL_RVCD != p_qnn_data->state))
    {
        MQNN_DBG(p_qnn_data,
                 DBG_ERROR_PRIO,
                 "Cur state = %d, expected "
                 "MODULE_QNN_STATE_MODEL_LOADED/READY/MODEL_RCVD",
                 p_qnn_data->state);
        return MODULE_QNN_RET_BAD_STATE;
    }

    if ((MODULE_QNN_STATE_READY == p_qnn_data->state) || (MODULE_QNN_STATE_MODEL_LOADED == p_qnn_data->state))
    {
        result = module_qnn_unload_model(p_qnn_data);
        if (MODULE_QNN_RET_SUCCESS != result)
        {
            MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Fail to unload model, err = %d", result);
            return MODULE_QNN_RET_FAIL;
        }
    }

    if (MODULE_QNN_STATE_MODEL_RVCD == p_qnn_data->state)
    {
        result = module_qnn_release_model(p_qnn_data);
        if (MODULE_QNN_RET_SUCCESS != result)
        {
            MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Fail to release model, err = %d", result);
            return MODULE_QNN_RET_FAIL;
        }
    }
    return result;
}


/* Function for deinit*/
module_qnn_result_t module_qnn_deinit(qnn_data_t *p_qnn_data)
{
    module_qnn_result_t result = MODULE_QNN_RET_SUCCESS;

    if (!p_qnn_data)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Invalid input arguments");
        return MODULE_QNN_RET_BAD_PARAM;
    }
    if (MODULE_QNN_STATE_INIT != p_qnn_data->state)
    {
        MQNN_DBG(p_qnn_data, DBG_ERROR_PRIO, "Cur state = %d, expected MODULE_QNN_STATE_INIT", p_qnn_data->state);
        return MODULE_QNN_RET_BAD_STATE;
    }

    if (p_qnn_data)
    {
        memset(p_qnn_data, 0x00, sizeof(qnn_data_t));
    }
    /* Update state to NULL */
    p_qnn_data->state = MODULE_QNN_STATE_NULL;
    return result;
}