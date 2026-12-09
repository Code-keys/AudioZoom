//
// Created by mi on 2026/6/12.
//
/*==========================================================================
  Copyright (c) Qualcomm Technologies, Inc. and/or its subsidiaries.
  SPDX-License-Identifier: BSD-3-Clause
* =========================================================================*/

/*
 * @file capi_detection_qnn.c
 *
 * capi implementation for detection engine example module
 */

/*==============================================================================================
 * Edit History :
 * when                     who                      what,where,why
 *---------------        ----------------         -----------------------

 * =============================================================================================*/

/*----------------------------------------------------------------------------
 * Include Files
 * -------------------------------------------------------------------------*/
#include "capi_detection_qnn_i.h"

/*----------------------------------------------------------------------------
 * Static function declarations
 * -------------------------------------------------------------------------*/
static capi_err_t capi_detection_qnn_process(capi_t *            _pif,
                                             capi_stream_data_t *input[],
                                             capi_stream_data_t *output[]);
static capi_err_t capi_detection_qnn_end(capi_t *_pif);
static capi_err_t capi_detection_qnn_set_param(capi_t *                _pif,
                                               uint32_t                param_id,
                                               const capi_port_info_t *port_info_ptr,
                                               capi_buf_t *            params_ptr);
static capi_err_t capi_detection_qnn_get_param(capi_t *                _pif,
                                               uint32_t                param_id,
                                               const capi_port_info_t *port_info_ptr,
                                               capi_buf_t *            params_ptr);
static capi_err_t capi_detection_qnn_set_properties(capi_t *_pif, capi_proplist_t *props_ptr);
static capi_err_t capi_detection_qnn_get_properties(capi_t *_pif, capi_proplist_t *props_ptr);

static capi_vtbl_t capi_detection_qnn_vtbl = { capi_detection_qnn_process,
                                               capi_detection_qnn_end,
                                               capi_detection_qnn_set_param,
                                               capi_detection_qnn_get_param,
                                               capi_detection_qnn_set_properties,
                                               capi_detection_qnn_get_properties };
/* =========================================================================
 * FUNCTION : capi_detection_qnn_get_static_properties
 *
 * DESCRIPTION:
 *    Returns the following static properties of the module like,
 *
 *       1. CAPI_INIT_MEMORY_REQUIREMENT - This is the size of the capi_detection_QnnLPAI_t handle.
 *          Currently the default is set to DETECTION_QNN_STACK_SIZE_REQUIREMENT i.e 4K.
 *
 *       2. CAPI_IS_INPLACE - Detection is not inplace so returned false for this property.
 *          since it doesn't have any output port.
 *
 *       3. CAPI_REQUIRES_DATA_BUFFERING - Its set to False.
 *
 *       4. CAPI_NUM_NEEDED_FRAMEWORK_EXTENSIONS - Currently no framework extns are
 *          supported.
 *
 *       5. CAPI_NEEDED_FRAMEWORK_EXTENSIONS  - Returns fwk extension Ids.
 *
 *       6. CAPI_INTERFACE_EXTENSIONS -
 *         Interface extensions supported by example detection module -
 *
 *          1. INTF_EXTN_IMCL - Inter module communication extension.
 *               Control port operation extension is needed to know the state of the
 *             control port. Its informs module about the port OPEN, CLOSE, Peer connected
 *             and Peer disconnected states.
 *
 *           NOTE:
 *              If the detection module is customized to handle mutliple ports,
 *            it might have to use INTF_EXTN_DATA_PORT_OPERATION and INTF_EXTN_METADATA
 *            as well.
 * ========================================================================= */
capi_err_t capi_detection_qnn_get_static_properties(capi_proplist_t *init_set_properties,
                                                    capi_proplist_t *static_properties)
{
    capi_err_t result = CAPI_EFAILED;

    if (NULL != static_properties)
    {
        result = capi_detection_qnn_handle_get_properties(NULL, static_properties);
    }
    else
    {
        AR_MSG(DBG_ERROR_PRIO, "CAPI DETECTION QNN LPAI: get static prop bad ptrs");
    }

    return result;
}
/* =========================================================================
 * FUNCTION : capi_detection_qnn_init
 *
 * DESCRIPTION:
 *    This is the first function called by the framework after creating the capi
 *  handle [*_pif]. Module must intialize the handle with init set properties
 *  payload passed by the frame work. Init set properties sets,
 *
 *   1) CAPI_HEAP_ID - which must be used by the module for any dyanmic memory
 *   			  allocations.
 *
 *   2) CAPI_PORT_NUM_INFO - maximum number of input/output ports that can be opened
 *      on the module.
 *
 *   3) CAPI_EVENT_CALLBACK_INFO - sets callback handle for raising module events.
 *
 *   4) CAPI_MODULE_INSTANCE_ID - Module instance ID as assigned in the ACDB graphs.
 *      This is helpul when printing the debug messages.
 * ========================================================================= */
capi_err_t capi_detection_qnn_init(capi_t *_pif, capi_proplist_t *init_set_properties)
{
    capi_err_t result = CAPI_EOK;
    module_qnn_result_t result_t = MODULE_QNN_RET_SUCCESS;

    if (NULL == _pif || (NULL == init_set_properties))
    {
        AR_MSG(DBG_ERROR_PRIO, "CAPI DETECTION QNN LPAI: Error! null pointer.");
        return CAPI_EBADPARAM;
    }

    capi_detection_qnn_t *me_ptr = (capi_detection_qnn_t *)_pif;
    memset(me_ptr, 0, sizeof(capi_detection_qnn_t));

    // apply init time set properties
    result = capi_detection_qnn_handle_set_properties(me_ptr, init_set_properties);
    if (result == CAPI_EUNSUPPORTED)
    {
        // unsupported error must be ignored for init set properties
        result = CAPI_EOK;
    }
    else if (CAPI_FAILED(result)) // for any other failures return error.
    {
        // Free the allocated capi memory
        capi_detection_qnn_end(_pif);
        DE_DBG(me_ptr->miid, DBG_ERROR_PRIO, "Init Failed!");
    }

    // intialize the capi handle.
    me_ptr->vtbl_ptr   = &capi_detection_qnn_vtbl;
    me_ptr->is_enabled = TRUE;

    result_t = module_qnn_init(&(me_ptr->qnn_data), me_ptr->heap_id);
    if (MODULE_QNN_RET_SUCCESS != result_t) {
        DE_DBG(me_ptr->miid, DBG_ERROR_PRIO, "Failed to initialize module_qnn, error %d", result_t);
        return CAPI_EFAILED;
    }

    DE_DBG(me_ptr->miid, DBG_HIGH_PRIO, "init done with result %d", result);

    return result;
}

/* =========================================================================
 * FUNCTION : capi_detection_qnn_set_properties
 *
 * DESCRIPTION:
 *   This function is called by framework to set runtime properties. Currently
 *   only runtime property handled by this module is
 *
 *     1. CAPI_INPUT_MEDIA_FORMAT_V2 -
 *          Media format on input ports. Media format is set only on the input port.
 *        This is a per port operation and valid port info is passed by the framework.
 *
 *     2. CAPI_ALGORITHMIC_RESET -
 *          Perform algorithmic reset during module STOP/START sequence. This is
 *        a per port operation and valid port info is passed by the framework.
 *
 *          Algo reset indicates there is a data discontinuity, alogrithm may
 *        have to be reset depending upon the usecase. Please refer capi documentation
 *        for further information on algo reset.
 *
 *     3. CAPI_PARAM_PERSISTENCE_INFO-
 *          This property registers/deregisters a particular param id as persistent
 *        payload param.
 *
 *        The detection module handles persistent info fo the param id PARAM_ID_DETECTION_ENGINE_SOUND_MODEL.
 *
 *        If is_persistent = TRUE, then any further set_param() to param ID
 *        PARAM_ID_DETECTION_ENGINE_SOUND_MODEL is treated as persistent payloads
 *        and detection module just needs to cache the address of the payload. It
 *        doesn't need to make a copy of the sound model payload.
 *
 *        If registered as is_persistent = FALSE, it means that the latest payload
 *        address received for set_param() of PARAM_ID_DETECTION_ENGINE_SOUND_MODEL is
 *        invalid/freed and module must not access the payload anymore.
 *
 * ========================================================================= */
static capi_err_t capi_detection_qnn_set_properties(capi_t *_pif, capi_proplist_t *props_ptr)
{
    if (NULL == _pif || (NULL == props_ptr))
    {
        AR_MSG(DBG_ERROR_PRIO, "CAPI DETECTION QNN: null pointer error");
        return CAPI_EBADPARAM;
    }

    return capi_detection_qnn_handle_set_properties((capi_detection_qnn_t *)_pif, props_ptr);
}

/* =========================================================================
 * FUNCTION : capi_detection_qnn_get_properties
 *
 * DESCRIPTION:
 *   Returns module properties during runtime. Currently the module doesn't
 * expect any runtime get properties.
 *
 * This example doesn't have output port. If output port support is added then
 * CAPI_OUTPUT_MEDIA_FORMAT_V2 property must be implemented.
 *
 * ========================================================================= */
static capi_err_t capi_detection_qnn_get_properties(capi_t *_pif, capi_proplist_t *props_ptr)
{
    capi_err_t result = CAPI_EOK;
    if (NULL == _pif)
    {
        AR_MSG(DBG_ERROR_PRIO, "CAPI DETECTION QNN : Error!! NULL pointer error");
        return CAPI_EBADPARAM;
    }

    result = capi_detection_qnn_handle_get_properties((capi_detection_qnn_t *)_pif, props_ptr);

    return result;
}

/* =========================================================================
 * FUNCTION : capi_detection_qnn_process

 * DESCRIPTION:

  Process input data and detect the keyword. If the keyword is detected send an event to DSP
  client or send an inter-module-message if the peer module expects detection information.

  Data processing:
  Data is processed in following steps,

   STEP 1 - Check if the necessary conditions are met to process. For example,
      i. Library has been initialized
     ii. Module is enabled.
    iii. Mandatory calibration has been received to continue with the process
     iv. Check if sufficient data is present in input buffers to process. Since
         this module raises threshold, it should always expect threshold amount of
         data except if EOF flag is set.

   STEP 2 - Library process.
      i. Process capi inputs and check if the keyword is detected.

   STEP 3 - Post detection handling.
      i. If Keyword is detected, module can raise event to the DSP client.
     ii. Module can also send detection event to a peer module through IMC

   STEP 4 - Update actual data lengths
      i. Update input and output capi buffer data lengths.
     ii. For inputs, acutal_data_len after process indicates amount of data consumed by the module.
         For output, acutal_data_len retured to framework after process indicates amount of data
         produced. In this example, module has only input so update only input buffer lengths.

 * ========================================================================= */
static capi_err_t capi_detection_qnn_process(capi_t *_pif, capi_stream_data_t *input[], capi_stream_data_t *output[])
{
    capi_err_t               result             = CAPI_EOK;
    capi_detection_qnn_t *me_ptr             = (capi_detection_qnn_t *)_pif;
    const uint32_t           INPUT_PORT_INDEX_0 = 0;
    module_qnn_result_t result_t = MODULE_QNN_RET_SUCCESS;

#ifdef DETECTION_QNN_DEBUG
    DE_DBG(me_ptr->miid, DBG_HIGH_PRIO, "Entering detection engine process");
#endif

    /* =========================================================================
     * STEP 1. Check if the necessary conditions are met to process.
     * ========================================================================= */

    // Return if the module is disabled
    if (!me_ptr->is_enabled)
    {
        DE_DBG(me_ptr->miid, DBG_MED_PRIO, "Module is disabled, nothing to process ");
        return CAPI_EOK;
    }

    /* Module can also check if necessary,
          1. Library has been initialized
          2. Media format is received on the input ports.
          3. Mandatory calibration has been received to continue with the process
          4. Check if sufficient data is present in input buffers to process. Since
             this module raises threshold, it should always expect threshold amount of
             data except if EOF flag is set.
     */
    if ((NULL == input[INPUT_PORT_INDEX_0]) || (NULL == input[INPUT_PORT_INDEX_0]->buf_ptr))
    {
        // sanity check
        DE_DBG(me_ptr->miid, DBG_ERROR_PRIO, "Input buffers are not present, cannot process");
        return CAPI_EFAILED;
    }

//   uint32_t num_bytes_at_input = input[0]->buf_ptr->actual_data_len;
//   if (num_bytes_at_input < me_ptr->threshold_in_bytes)
//   {
//      DE_DBG(me_ptr->miid, DBG_HIGH_PRIO,
//             "Input bytes received is less than threshold. Returning with processing");
//      return CAPI_ENEEDMORE;
//   }

    // Check if input buffer has valid data length
    if (input[0]->buf_ptr[0].actual_data_len == 0)
    {
        DE_DBG(me_ptr->miid, DBG_ERROR_PRIO, "Input buffer has zero length, cannot process");
        return CAPI_EFAILED;
    }

    /* ====================== End of STEP 1 ====================== */

    /* =========================================================================
     * STEP 2. Process data and detect keyword.
     * ========================================================================= */

    /* Calling execute with input data. Currently output data is not used,
     * in actual module output of this execute function should be fed back
     * framework */
    result_t = module_qnn_execute(     &(me_ptr->qnn_data),
                                       (uint8_t *) input[0]->buf_ptr[0].data_ptr,
                                       input[0]->buf_ptr[0].actual_data_len,
                                       NULL,
                                       0);
    if (MODULE_QNN_RET_SUCCESS != result_t)
    {
        DE_DBG_ISLAND(me_ptr->miid, DBG_ERROR_PRIO, "module_qnn_execute failed with error %d",result_t);
        return CAPI_EFAILED;
    }

    me_ptr->process_counter++;
    bool_t is_kw_detected = FALSE;

    /*  TODO: Process input and check if the keyword is detected during this process cycle.
        This example raises a dummy detection event once the process_counter as fixed count.
       Module should ideally call the library with input data and check if the keyword is detected at
       that point. */

    if (me_ptr->process_counter % 800 == 0) /* dummy detection after a fixed process count.*/
    {
        is_kw_detected = TRUE;
        DE_DBG(me_ptr->miid, DBG_HIGH_PRIO, "Marking is_kw_detected to TRUE, should get detection event in app");
    }

    /* If keyword is detected cache all the necessary information needed to raise the detection event*/
    uint32_t keyword_length_in_us = 0;
    if (TRUE == is_kw_detected)
    {
        if (TRUE == me_ptr->latest_detection_info.is_kw_detected)
        {
            DE_DBG(me_ptr->miid,
                   DBG_ERROR_PRIO,
                   "Error! Found a pending detection event, dropping it.");
        }

        me_ptr->latest_detection_info.is_kw_detected = TRUE;

        // TODO: keyword_length_in_us is needed for sending IMC message to DAM. DAM module uses this length
        // to start reading data from the begining of the keyword. This is optional, if history data is not
        // required after detection module can just send zero as the length.
        keyword_length_in_us = 0;

        /* Check and cache confidence level info if event_mode bit is set. */
        if (me_ptr->event_mode & EVENT_INFO_CONFIDENNCE_LEVELS)
        {
            /*TODO: cache confidence level info. Update below fields. */
            me_ptr->latest_detection_info.confidence_levels.number_of_confidence_values = 0;
            me_ptr->latest_detection_info.confidence_levels.confidence_levels[0]        = 0;
        }
    }

    // Return error if process if there is a fatal failure in the process.
    if (CAPI_EOK != result)
    {
        DE_DBG(me_ptr->miid, DBG_ERROR_PRIO, "Detection process failed");
        return CAPI_EFAILED;
    }

    /* ====================== End of STEP 2 ====================== */

    /* =========================================================================
     * STEP 3. Handle detection event.
     * ========================================================================= */

    /* TODO: Send an IMC message to peer module to inform about the detection event
       if necessary.

       Usually detection modules have a control link from detection engine to DAM to control
       the data flow of DAM output. Whenever a keyword is detected, detection engine sends an
       IMC message to DAM module to open the DAMs gate. DAM module in turn opens the output
       port gate and drains buffered data to Read client.

       As a response to GATE_OPEN, DAM module returns the length of buffered data (in bytes)
       to detection engine. DAMs response is received asynchronously, so detection engine has
       two options here -

         1. If Generic detection event is configured to  recieve DETECTION_EVENT_FTRT_INFO bit,
          detection event must wait until it gets FTRT info from DAM module to raise the
          event to DSP client.

         2. If DETECTION_EVENT_FTRT_INFO is not configured in detection event, module can raise
         event to DSP client without waiting for FTRT info from DAM module.
     */
    if (TRUE == is_kw_detected)
    {
        /* Populate flow control param payload. */
        param_id_audio_dam_data_flow_ctrl_t flow_ctrl_cfg;
        flow_ctrl_cfg.is_gate_open      = TRUE;
        flow_ctrl_cfg.read_offset_in_us = keyword_length_in_us; // TODO: update readoffset depending upon the detected KW
        // length.
        flow_ctrl_cfg.num_best_channels = 0; // TODO: update best channels info if needed. This is optional.

        /* Send flow control param to DAM module through control port.*/
        result = capi_detection_qnn_send_flow_ctrl_msg_to_dam(me_ptr, &flow_ctrl_cfg);
    }

    /* If keyword is detected, module needs to send the detection event to the
       DSP clients. Detection module populates the current detection info into the
       event payload and raises the detection event.

       If all the inforamtion regarding the detection is present at the moment then
       the detection event can be raised. But in some cases module has to wait for
       IMC message from DAM module before it sends the detection event.

       IF generic detection event is configured with EVENT_INFO_FTRT_LENGTH then
       module needs to wait for PARAM_ID_AUDIO_DAM_UNREAD_DATA_LENGTH from DAM.
    */
    if (TRUE == is_kw_detected)
    {
        result         = capi_populate_detection_qnn_info_and_raise_event(me_ptr);
        is_kw_detected = FALSE;
    }

    /* ====================== End of STEP 3 ====================== */

    /* =========================================================================
     * STEP 4 - Update input actual data length.
     * ========================================================================= */

    /* TODO: update inputs actual data lengths indicating the amount of data consumed
             on Input input[0]->buf_ptr[0].actual_data_len.
             This module consumes only threshold amount of data. In case if it receives more than threshold, we consume
             the threshold amount of data and return the remaining amount of data
    */

//   input[0]->buf_ptr->actual_data_len = me_ptr->threshold_in_bytes;

    /*
              It can be updated only if the module consumes partial input.
              If module consumes all the input bytes, actual_data_len need not be updated.*/

    /* ====================== End of STEP 4 ====================== */

    return result;
}

/* =========================================================================
 * FUNCTION : capi_detection_qnn_end
 *
 * DESCRIPTION:
 *    Free all the dynamic resources allocated by the module. Do NOT free the
 *  capi handle it will be freed by the framework.
 * ========================================================================= */
static capi_err_t capi_detection_qnn_end(capi_t *_pif)
{
    if (NULL == _pif)
    {
        AR_MSG(DBG_ERROR_PRIO, "CAPI DETECTION QNN: End received bad pointer");
        return CAPI_EBADPARAM;
    }
    capi_detection_qnn_t *me_ptr = (capi_detection_qnn_t *)(_pif);
    module_qnn_state_t state = MODULE_QNN_STATE_NULL;
    module_qnn_result_t result_t = MODULE_QNN_RET_SUCCESS;

    me_ptr->vtbl_ptr                = NULL;

    // Deinitalize detection module library resources
    detection_qnn_deinit_library(me_ptr);

    state = GET_MODULE_QNN_STATE(&(me_ptr->qnn_data));
    if ((MODULE_QNN_STATE_READY == state) || (MODULE_QNN_STATE_MODEL_LOADED == state)|| (MODULE_QNN_STATE_MODEL_RVCD == state))
    {
        result_t = module_qnn_unload_and_release_model(&me_ptr->qnn_data);
        if (MODULE_QNN_RET_SUCCESS != result_t) {
            DE_DBG(me_ptr->miid, DBG_ERROR_PRIO, "Fail to unload model, err = %d", result_t);
            return CAPI_EFAILED;
        }
        state = GET_MODULE_QNN_STATE(&me_ptr->qnn_data);
    }

    if (MODULE_QNN_STATE_INIT == state)
    {
        result_t = module_qnn_deinit(&me_ptr->qnn_data);
        if (MODULE_QNN_RET_SUCCESS != result_t)
        {
            DE_DBG(me_ptr->miid, DBG_ERROR_PRIO, "Fail to deinit qnn module instance, err = %d", result_t);
            return CAPI_EFAILED;
        }
    }

    // Free generic detection event payload ptr
    if (me_ptr->event_payload_ptr)
    {
        posal_memory_free(me_ptr->event_payload_ptr);
        me_ptr->event_payload_ptr = NULL;
    }

    /* TODO: if any event client are not de-registerd, clean up*/

    /* TODO: Free any input or control port related resources here. like scratch buffers
       etc.*/

    DE_DBG(me_ptr->miid, DBG_HIGH_PRIO, "End done");

    return CAPI_EOK;
}

/* =========================================================================
 * FUNCTION : capi_detection_qnn_get_param
 *
 * DESCRIPTION:
 *  Module must return the param configuration based on current state of the module.
 *  Module developer must add case statements for each param ID supported by the module.
 * ========================================================================= */
static capi_err_t capi_detection_qnn_get_param(capi_t *                _pif,
                                               uint32_t                param_id,
                                               const capi_port_info_t *port_info_ptr,
                                               capi_buf_t *            params_ptr)
{
    if (NULL == _pif || NULL == params_ptr)
    {
        AR_MSG(DBG_ERROR_PRIO, "CAPI DETECTION qnn: get param received bad pointers");
        return CAPI_EBADPARAM;
    }

    capi_err_t               result = CAPI_EOK;
    capi_detection_qnn_t *me_ptr = (capi_detection_qnn_t *)(_pif);

    switch (param_id)
    {
        case PARAM_ID_DETECTION_QNN_DUMMY_CFG:
        {
            if (params_ptr->max_data_len < sizeof(param_id_detection_qnn_dummy_cfg_t))
            {
                DE_DBG(me_ptr->miid,
                       DBG_ERROR_PRIO,
                       "get param (%#lx) failed. Size(%ld)",
                       param_id,
                       params_ptr->max_data_len);
                result = CAPI_ENEEDMORE;
                break;
            }

            // populate the get param return payload
            param_id_detection_qnn_dummy_cfg_t *payload_ptr =
                    (param_id_detection_qnn_dummy_cfg_t *)params_ptr->data_ptr;

            /* TODO: populate the payload ptr and update appropriate actual data length */

            // update the actual length of returned payload.
            params_ptr->actual_data_len = 0;

            DE_DBG(me_ptr->miid,
                   DBG_HIGH_PRIO,
                   "get param enable(%ld)",
                   payload_ptr->dummy_payload);

            break;
        }
        default:
        {
            /*Check if the module supports the given get param ID*/
            if (0) // if supported
            {
                /* if the get param is supported copy the return payload to params_ptr->payload_ptr and update the
                   payload size params_ptr->actual_data_len.

                   Make sure that params_ptr->actual_data_len < params_ptr->max_data_len */

                params_ptr->actual_data_len = 0; // populate appropriate value
                result                      = CAPI_EOK;
            }
            else
            {
                DE_DBG(me_ptr->miid, DBG_HIGH_PRIO, "unsupported get param 0x%lx", param_id);
                result = CAPI_EUNSUPPORTED;
                break;
            }
        }
    }

    DE_DBG(me_ptr->miid,
           DBG_HIGH_PRIO,
           "Get param id (%#lx) param size %lu completed with result(%#lx)",
           param_id,
           params_ptr->actual_data_len,
           result);

    return result;
}

/* =========================================================================
 * FUNCTION : capi_detection_qnn_set_param
 *
 * DESCRIPTION:
 *  Calibrates the module with the given set param payload. All the param ID
 * calibrations supported by the module must be handled here. Currently these
 * are the calibrations supported by the module -
 *
 *   1. PARAM_ID_MODULE_ENABLE - This is a realtime calibration param, useful
 *      to enable/disable module runtime.
 *
 *   2. PARAM_ID_DETECTION_QNN_DUMMY_CFG - dummy param to demostrate the
 *      hanlding of a custom param. This is an optional param.
 *
 *   3. PARAM_ID_DETECTION_ENGINE_SOUND_MODEL -
 *        This set the sound model binary for the detection engine. If the module expects
 *      a sound model as part of calibration, then this is a mandatory param. If the module
 *      has a static sound model, then this param may not be needed,
 *
 *      The payload is considered as persistent memory if this param id has been registered
 *      as persistent through CAPI_PARAM_PERSISTENCE_INFO set_property. In this case module
 *      just needs to store the address of the sound model. It doesn't have to do a memcpy.
 *
 *      The payload is considered as non-persistent memory if the param id
 *      PARAM_ID_DETECTION_ENGINE_SOUND_MODEL is registered as non-persistent through
 *      CAPI_PARAM_PERSISTENCE_INFO set property. In this case module needs to copy the sound
 *      model to its local memory, since the memory is not persistent.
 *
 *   4. PARAM_ID_DETECTION_ENGINE_GENERIC_EVENT_CFG -
 *        This sets the event mode bit mask. Each bit selects the type of information
 *      expected as part of generic detection event sent by the detection engine. This is a
 *      mandatory param if the module supports event id EVENT_ID_DETECTION_ENGINE_GENERIC_INFO.
 *
 *      The event id EVENT_ID_DETECTION_ENGINE_GENERIC_INFO supports a variable event payload.
 *      The event payload supports following keyword information.
 *         1. keyword timestamps - EVENT_INFO_DETECTION_TIMESTAMP
 *         2. keyword indicies - EVENT_INFO_KEYWORD_INDICES
 *         3. confidence levels - EVENT_INFO_CONFIDENNCE_LEVELS
 *         4. FTRT data length inforamtion - EVENT_INFO_FTRT_LENGTH
 *
 *      Client can select which of these information is needed in the event payload
 *      through the event_mode bit mask.
 *
 *   5. PARAM_ID_DETECTION_ENGINE_RESET-
 *        Detection engine reset is set by the client when the keyword detection is complete
 *      and necessary history buffering data has been read from DAM module. As a part of reset,
 *      detection engine must send Gate close param to DAM module to stop draning its data and
 *      get back to buffering mode.
 *
 *      This indicatesa also indicates that the module can reset it state and prepare for
 *      a new detection. This is upto module designer to decide if the internal states are
 *      needed to be reset based on the algorithmic behavior. *
 *
 *  Apart from calibration set param handles the interface extensions as well,
 *  THis module currently supports only INTF_EXTN_IMCL.
 *
 *  NOTE:
 *  If this is a multi in/out module it needs to support data port operation extension
 *  as well. If module needs to propagate metadata, it needs to support metadata
 *  propagation extension.
 * ========================================================================= */
static capi_err_t capi_detection_qnn_set_param(capi_t *                _pif,
                                               uint32_t                param_id,
                                               const capi_port_info_t *port_info_ptr,
                                               capi_buf_t *            params_ptr)
{
    if (NULL == _pif || NULL == params_ptr)
    {
        AR_MSG(DBG_ERROR_PRIO, "CAPI DETECTION qnn: set param received bad pointers");
        return CAPI_EBADPARAM;
    }

    capi_err_t result = CAPI_EOK;
    capi_detection_qnn_t *me_ptr = (capi_detection_qnn_t *)(_pif);
    module_qnn_result_t result_t = MODULE_QNN_RET_SUCCESS;
    module_qnn_state_t state = MODULE_QNN_STATE_NULL;

    switch (param_id)
    {
        case PARAM_ID_MODULE_ENABLE:
        {
            if (params_ptr->actual_data_len < sizeof(param_id_module_enable_t))
            {
                DE_DBG(me_ptr->miid, DBG_HIGH_PRIO,
                       "set param (%#lx) failed. expected param_size(%ld), actual_param_size:(%ld)",
                       param_id, sizeof(param_id_module_enable_t), params_ptr->actual_data_len);
                result = CAPI_ENEEDMORE;
                break;
            }

            // Extract param config from set param payload
            param_id_module_enable_t *cfg_ptr = (param_id_module_enable_t *)params_ptr->data_ptr;

            // If the module is disable the process can be simply skipped.
            me_ptr->is_enabled = cfg_ptr->enable;

            DE_DBG(me_ptr->miid, DBG_HIGH_PRIO, "Enabled = %lu ", cfg_ptr->enable);

            break;
        }
        case PARAM_ID_DETECTION_ENGINE_GENERIC_EVENT_CFG:
        {
            if (params_ptr->actual_data_len < sizeof(param_id_detection_engine_generic_event_cfg_t))
            {
                DE_DBG(me_ptr->miid, DBG_ERROR_PRIO,
                       "set param (%#lx) failed. expected param_size(%ld), actual_param_size:(%ld)",
                       param_id, sizeof(param_id_module_enable_t), params_ptr->actual_data_len);
                result = CAPI_ENEEDMORE;
                break;
            }

            // Extract param config from set param payload
            param_id_detection_engine_generic_event_cfg_t *cfg_ptr =
                    (param_id_detection_engine_generic_event_cfg_t *)params_ptr->data_ptr;

            /* Cache the event mode, event mode configures the payload thats expected
               from each detection event of detection engine module. Currently 4 params
               are exposed as part of generic detection info,
                1. Confidence levels
                2. Keyword lengths
                3. Detection Timestamp
                4. FTRT info - Length of the data buffered in DAM. This is useful for
                   the detection event client to create read buffers.

               As part of this configuration, event payload is allocated a head to avoid
               dynamic memory allocation. It only allocated and memeset at this point.
               When the keyword is detection the event payload is populated with appropriate
               information and event is raised, during data process.
                */
            me_ptr->event_mode = cfg_ptr->event_mode;

            /*deallocate memory if already allocated*/
            if (me_ptr->event_payload_ptr != NULL)
            {
                posal_memory_free(me_ptr->event_payload_ptr);
                me_ptr->event_payload_ptr = NULL;
            }

            /* Event payload size, minimum size is event header */
            uint32_t detection_event_size = sizeof(event_id_detection_engine_generic_info_t);

            /*check whether confidence level info need to include in variable payload*/
            if (me_ptr->event_mode & EVENT_INFO_CONFIDENNCE_LEVELS)
            {
                detection_event_size += sizeof(confidence_level_info_t);
                detection_event_size += sizeof(struct detection_event_info_header_t);
            }
            DE_DBG(me_ptr->miid,
                   DBG_HIGH_PRIO,
                   "Event mode = 0x%lx detection_event_size = %lu",
                   me_ptr->event_mode,
                   detection_event_size);

            me_ptr->event_payload_ptr =
                    (event_id_detection_engine_generic_info_t *)posal_memory_malloc(detection_event_size, me_ptr->heap_id);
            if (NULL == me_ptr->event_payload_ptr)
            {
                DE_DBG(me_ptr->miid, DBG_ERROR_PRIO,
                       "Failed to malloc for detection event with size %d", detection_event_size);
                return CAPI_ENOMEMORY;
            }

            me_ptr->event_payload_ptr->payload_size =
                    me_ptr->event_payload_size - sizeof(event_id_detection_engine_generic_info_t);

            me_ptr->event_payload_size = detection_event_size;
            break;
        }
        case PARAM_ID_DETECTION_ENGINE_RESET:
        {
            /* TODO: Engine reset indicates the earlier keyword detection is complete and module
               can reset its internal library states if required. */

            /* This param doesn't have any payload. This is received runtime to reset the state of
               the module. Usually client issues this param to reset after a detection event.

               Currently this module needs to set flow control message to DAM if there is a exist a
               control link to DAM module. Detection module must send gate close command to DAM to
               stop draining data and go back to buffering state. Reset is usually issued once client
               finishes handling the most recent detection event and finished reading the FTRT data
               from DAM module. */

            DE_DBG(me_ptr->miid, DBG_HIGH_PRIO,
                   "Received detection engine reset, sending gate close to DAM");

            /* Populate dam gate control IMC param payload. */
            param_id_audio_dam_data_flow_ctrl_t ctrl_cfg;
            memset(&ctrl_cfg, 0, sizeof(param_id_audio_dam_data_flow_ctrl_t));

            ctrl_cfg.is_gate_open = FALSE;
            result                = capi_detection_qnn_send_flow_ctrl_msg_to_dam(me_ptr, &ctrl_cfg);
            break;
        }
        case PARAM_ID_DETECTION_ENGINE_SOUND_MODEL:
        {
            DE_DBG(me_ptr->miid, DBG_HIGH_PRIO, "In PARAM_ID_DETECTION_ENGINE_SOUND_MODEL");

            DE_DBG(me_ptr->miid, DBG_HIGH_PRIO, "sm_ptr = %p, sm_len = %u", params_ptr->data_ptr, params_ptr->actual_data_len);

            state = GET_MODULE_QNN_STATE(&me_ptr->qnn_data);
            if ((MODULE_QNN_STATE_READY == state) || (MODULE_QNN_STATE_MODEL_LOADED == state)
                || (MODULE_QNN_STATE_MODEL_RVCD == state))
            {
                result_t = module_qnn_unload_and_release_model(&me_ptr->qnn_data);
                if (MODULE_QNN_RET_SUCCESS != result_t)
                {
                    DE_DBG(me_ptr->miid, DBG_ERROR_PRIO, "Fail to unload previous model, err = %d", result_t);
                    return CAPI_EFAILED;
                }
            }
            if ((params_ptr->data_ptr) && (params_ptr->actual_data_len))
            {
                /* Store and Load new qnn model */
                result_t = module_qnn_store_and_load_model(&me_ptr->qnn_data, (uint8_t *) params_ptr->data_ptr, params_ptr->actual_data_len);
                if (MODULE_QNN_RET_SUCCESS != result_t)
                {
                    DE_DBG(me_ptr->miid, DBG_ERROR_PRIO,"Fail to store and Load qnn model, err = %d", result_t);
                    return CAPI_EFAILED;
                }
            }
            break;
        }
        case PARAM_ID_DETECTION_ENGINE_DUMMY_GLOBAL_PERSIST_PARAM:
        {
            if (me_ptr->global_persist_param.is_persistent)
            {
                if (me_ptr->global_persist_param.is_register)
                {
                    /*
                       For the purpose of this module implementation, we don't care which type of perisitent
                       memory the payload resides in. This is because, the module only reads the module anyway, and doesn't
                       edit it.
                    */
                    if (me_ptr->global_persist_param.param_ptr)
                    {
                        DE_DBG(me_ptr->miid,
                               DBG_ERROR_PRIO,
                               "Trying to register a global persistent param %p without deregistering "
                               "earlier model %p",
                               params_ptr->data_ptr,
                               me_ptr->global_persist_param.param_ptr);
                        result = CAPI_EFAILED;
                        break;
                    }

                    me_ptr->global_persist_param.param_ptr  = (void *)params_ptr->data_ptr;
                    me_ptr->global_persist_param.param_size = params_ptr->actual_data_len;

                    DE_DBG(me_ptr->miid,
                           DBG_HIGH_PRIO,
                           "Successfully registered global persistent payload %p of size %lu",
                           params_ptr->data_ptr,
                           params_ptr->actual_data_len);
                }
                else
                {
                    DE_DBG(me_ptr->miid,
                           DBG_HIGH_PRIO,
                           "Received Global persistent payload %p deregister ",
                           me_ptr->global_persist_param.param_ptr);

                    me_ptr->global_persist_param.param_ptr  = NULL;
                    me_ptr->global_persist_param.param_size = 0;
                }
            }
            else
            {
                // Allocate memory and copy the payload for non persistent global parameter.
                if (me_ptr->global_persist_param.param_ptr)
                {
                    posal_memory_free(me_ptr->global_persist_param.param_ptr);
                    me_ptr->global_persist_param.param_ptr = NULL;
                }

                if (NULL == (me_ptr->global_persist_param.param_ptr =
                                     posal_memory_malloc(params_ptr->actual_data_len, me_ptr->heap_id)))
                {
                    // error allocating memory for dummy global param payload
                    DE_DBG(me_ptr->miid,
                           DBG_HIGH_PRIO,
                           "Failed allocating memory for non-persistent dummy global param register "
                           "of size %lu",
                           params_ptr->actual_data_len);
                    return CAPI_ENOMEMORY;
                }
                me_ptr->global_persist_param.param_size = params_ptr->actual_data_len;

                // copy to newly allocated memory
                memscpy(me_ptr->global_persist_param.param_ptr,
                        params_ptr->actual_data_len,
                        params_ptr->data_ptr,
                        params_ptr->actual_data_len);

                DE_DBG(me_ptr->miid,
                       DBG_HIGH_PRIO,
                       "Received non-persistent global param register of size %lu",
                       me_ptr->global_persist_param.param_size);
            }

            break;
        }
        case PARAM_ID_DETECTION_QNN_DUMMY_CFG:
        {
            if (params_ptr->actual_data_len < sizeof(param_id_detection_qnn_dummy_cfg_t))
            {
                DE_DBG(me_ptr->miid,
                       DBG_ERROR_PRIO,
                       "set param (%#lx) failed. expected param_size(%ld), actual_param_size:(%ld)",
                       param_id,
                       sizeof(param_id_detection_qnn_dummy_cfg_t),
                       params_ptr->actual_data_len);
                result = CAPI_ENEEDMORE;
                break;
            }

            // Extract param config from set param payload
            param_id_detection_qnn_dummy_cfg_t *cfg_ptr = (param_id_detection_qnn_dummy_cfg_t *)params_ptr->data_ptr;

            /* TODO: Handle param specific action here */

            DE_DBG(me_ptr->miid,
                   DBG_HIGH_PRIO,
                   "Received dummy_payload 0x%lx ",
                   cfg_ptr->dummy_payload);

            break;
        }
        case PARAM_ID_DETECTION_QNN_BUFFERING_CONFIG:
        {
            if (params_ptr->actual_data_len < sizeof(param_id_detection_qnn_buffering_config_t))
            {
                DE_DBG(me_ptr->miid, DBG_ERROR_PRIO,
                       "Set param fail: Invalid payload size: %lu",
                       params_ptr->actual_data_len);
                return CAPI_EBADPARAM;
            }

            param_id_detection_qnn_buffering_config_t *hist_buf_dur_ptr =
                    (param_id_detection_qnn_buffering_config_t *)params_ptr->data_ptr;

            me_ptr->hist_buffer_duration_msec = hist_buf_dur_ptr->hist_buffer_duration_msec;

            DE_DBG(me_ptr->miid, DBG_HIGH_PRIO, "Configured hist buffer duration in msec: %u",
                   hist_buf_dur_ptr->hist_buffer_duration_msec);

            /*Send the resize command to the DAM Module, to adjust the circular buffer*/
            if (CAPI_FAILED(capi_detection_qnn_imcl_send_resize_to_dam(me_ptr)))
            {
                DE_DBG(me_ptr->miid, DBG_HIGH_PRIO, "Couldn't send resize to DAM with result %lu", result);
            }
            break;
        }
        case INTF_EXTN_PARAM_ID_IMCL_PORT_OPERATION:
        {
            /* Handle IMCL port operation like OPEN, CLOSE, PEER CONNECTED and PEER DISCONNECTED */
            result = capi_detection_qnn_handle_intf_extn_ctrl_port_operation(me_ptr, params_ptr);
            break;
        }
        case INTF_EXTN_PARAM_ID_IMCL_INCOMING_DATA:
        {
            if (NULL == params_ptr->data_ptr)
            {
                DE_DBG(me_ptr->miid,
                       DBG_ERROR_PRIO,
                       "Set param id 0x%lx, received null buffer",
                       param_id);
                result |= CAPI_EBADPARAM;
                break;
            }

            /* Sanity check for the incoming intent size */
            if (params_ptr->actual_data_len < sizeof(intf_extn_param_id_imcl_incoming_data_t))
            {
                DE_DBG(me_ptr->miid,
                       DBG_ERROR_PRIO,
                       "Invalid payload size for incoming data %d",
                       params_ptr->actual_data_len);
                return CAPI_ENEEDMORE;
            }

            /* TODO: handle the incoming intent message from peer module, the following helper extracts the param payload
               from the incoming intent. Control port id to which intent is sent is part of the payload header. */
            result = capi_detection_qnn_handle_incoming_imc_message(me_ptr, params_ptr);

            break;
        }
        default:
        {
            // If the param is supported handle the set param and return success.
            // if the param is not supported return UNSUPPORTED.
            if (0)
            {
                /* handle if the param is supported */
            }
            else
            {
                DE_DBG(me_ptr->miid, DBG_HIGH_PRIO, "unsupported set param 0x%lx", param_id);
                result = CAPI_EUNSUPPORTED;
                break;
            }
        }
    }

    DE_DBG(me_ptr->miid,
           DBG_HIGH_PRIO,
           "Set param for param id (0x%lx) completed with result(%#lx)",
           param_id,
           result);

    return result;
}