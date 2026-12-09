//
// Created by mi on 2026/6/12.
//

#include "mi_wakeup.h"
#include  <math.h>

static int                 detected_flag = WAKEUP_FAIL;
static float               logfbank_e2e[OUTCOL_E2E][NFILT];
static float               logfbank_e2e_copy[OUTCOL_E2E][NFILT];
static short               inputbuffer[MIVW_FRAMELEN];

static volatile bool_t     xatx_start_flag;
static volatile bool_t     xanzn_start_flag;
static volatile bool_t     custom_start_flag;
static posal_thread_t      xatx_xanzn_thd_id;
static posal_thread_t      custom_thd_id;

static posal_signal_t      run_xatx_xanzn_signal;
static posal_signal_t      run_custom_signal;
static posal_channel_t     run_xatx_xanzn_channel;
static posal_channel_t     run_custom_channel;

static qurt_mutex_t        start_flag_lock = QURT_MUTEX_INIT;
static posal_mutex_t       cal_feature_mutex;
static st_buffer_t*        cal_feature_buffer;
static mivw_fft_params_t*  fft_params;
static mivw_feat_params_t* feat_params;
static eai_data_t          xatx_eai_data;
static eai_data_t          custom_eai_data;
static bool_t              is_dam_gate_on;
static uint8_t*            xatx_model;
static uint8_t*            custom_model;

static const float         t = 0.006578947f;
extern float               mi_custom_matrix[CUSTOM_LENGTH][CUSTOM_PHONE_MAX_LEN];
static const float         e = 1e-5f;
static const float         smooth = 0.025f;


void fft_init_mivw(mivw_fft_params_t* fft_params) {
    for (int i = 0; i < MIVW_FFTSIZE / 2; i++) {
        fft_params->cos[i] = cosf(-2 * PI * i / MIVW_FFTSIZE);
        fft_params->sin[i] = sinf(-2 * PI * i / MIVW_FFTSIZE);
    }
}

ar_result_t MiWakeUpDspInit(void* _pif, capi_buf_t* params_ptr) {
    ar_result_t ret = AR_EOK;
    capi_mi_wakeup_t* me_ptr = (capi_mi_wakeup_t*)_pif;
    module_eai_result_t eai_result = MODULE_EAI_RET_SUCCESS;
    me_ptr->xatx_start_flag = &xatx_start_flag;
    me_ptr->xanzn_start_flag = &xanzn_start_flag;
    me_ptr->custom_start_flag = &custom_start_flag;
    me_ptr->is_dam_gate_on = &is_dam_gate_on;
    me_ptr->cal_feature_mutex = NULL;
    me_ptr->fft_params = NULL;
    me_ptr->feat_params = NULL;
    me_ptr->cal_process_buffer = NULL;
    me_ptr->xatx_eai_data = NULL;
    me_ptr->custom_eai_data = NULL;
    me_ptr->model_params = (mivw_model_params_t*)posal_memory_malloc(sizeof(mivw_model_params_t), me_ptr->heap_id);
    mivw_model_params_t* model_params = me_ptr->model_params;

    if (!me_ptr->model_params) {
        AR_MSG(DBG_ERROR_PRIO, "capi_mi_wakeup: failed to allocate model_params");
        ret = -AR_ENOMEMORY;
        goto error;
    } else {
        model_params->model_type = *(int64_t*)( params_ptr->data_ptr);
        AR_MSG(DBG_ERROR_PRIO, "MiWakeUpDspInit: register model is %d", model_params->model_type);
    }

    qurt_pimutex_lock(&start_flag_lock);
    if (!*me_ptr->xatx_start_flag && !*me_ptr->xanzn_start_flag &&
        !*me_ptr->custom_start_flag) {
        ret = posal_mutex_create(&cal_feature_mutex, me_ptr->heap_id);
        if (AR_DID_FAIL(ret)) {
            AR_MSG(DBG_ERROR_PRIO, "MiWakeUpDspInit: error creating mutex");
            goto error;
        }
    }
    me_ptr->cal_feature_mutex = &cal_feature_mutex;
    if (!*me_ptr->xatx_start_flag && !*me_ptr->xanzn_start_flag &&
        !*me_ptr->custom_start_flag) {
        fft_params = (mivw_fft_params_t*)posal_memory_malloc(sizeof(mivw_fft_params_t), me_ptr->heap_id);
        if (!fft_params) {
            AR_MSG(DBG_ERROR_PRIO, "capi_mi_wakeup: failed to allocate fft_params");
            ret = -AR_ENOMEMORY;
            goto error;
        }
        fft_init_mivw(fft_params);
    }
    me_ptr->fft_params = fft_params;
    if (!*me_ptr->xatx_start_flag && !*me_ptr->xanzn_start_flag &&
        !*me_ptr->custom_start_flag) {
        feat_params = (mivw_feat_params_t*)posal_memory_malloc(sizeof(mivw_feat_params_t), me_ptr->heap_id);
        if (!feat_params) {
            AR_MSG(DBG_ERROR_PRIO, "capi_mi_wakeup: failed to allocate feat_params");
            ret = -AR_ENOMEMORY;
            goto error;
        }
    }
    me_ptr->feat_params = feat_params;
    if (!*me_ptr->xatx_start_flag && !*me_ptr->xanzn_start_flag &&
        !*me_ptr->custom_start_flag) {
        if (cal_feature_buffer == NULL) {
            AR_MSG(DBG_ERROR_PRIO, "MiWakeUpDspInit: me_ptr->cal_process_buffer == NULL");
            cal_feature_buffer = st_buffer_init(4096, (void*)me_ptr);
            if (!cal_feature_buffer) {
                AR_MSG(DBG_ERROR_PRIO, "capi_mi_wakeup: failed to allocate process buffer");
                ret = -AR_ENOMEMORY;
                goto error;
            }
        }
    }
    me_ptr->cal_process_buffer = cal_feature_buffer;
    //udk type parse
    if (model_params->model_type == MODEL_TYPE_CUSTOM) {
        for (int i = 0; i < CUSTOM_LENGTH; i++) {
            for (int j = 0; j < CUSTOM_PHONE_MAX_LEN; j++) {
                mi_custom_matrix[i][j] = 0;
            }
        }
        me_ptr->process_thd_id = &custom_thd_id;
        uint8_t* len_custom_pos = (uint8_t *)(params_ptr->data_ptr) + sizeof(model_params->model_type);
        feat_params->len_custom = *(len_custom_pos + 3);
        AR_MSG(DBG_ERROR_PRIO,"MiWakeUpDspInit: feat_params->len_custom %d", feat_params->len_custom);
        feat_params->custom_kws = len_custom_pos + sizeof(feat_params->len_custom);
        feat_params->custom_phoneme_len = 0;
        for (int i = 0; i < feat_params->len_custom * 2; i++) {
            feat_params->idx_custom[i] = (int)(*(feat_params->custom_kws+i));
            feat_params->custom_phoneme_len += 1;
            AR_MSG(DBG_ERROR_PRIO, "MiWakeUpDspInit: feat_params->idx_custom[%d] %d", i, feat_params->idx_custom[i]);
        }
        me_ptr->feat_params = feat_params;
        me_ptr->custom_eai_data = &custom_eai_data;
        /*-------custom_model init------*/
        int eai_init_flags = POSAL_IS_ISLAND_HEAP_ID(me_ptr->heap_id) ? EAI_INIT_FLAGS_LPI : 0;
        if (eai_init_flags == EAI_INIT_FLAGS_LPI) {
            POSAL_HEAP_ID q_heap_id = posal_get_island_heap_id_v2(POSAL_ISLAND_HEAP_LPASS_TCM);
            me_ptr->heap_id = q_heap_id;
        }
        eai_result = w_module_eai_init(&custom_eai_data, me_ptr->heap_id, MLA_USAGE, 1, MLA_FRAMES_PER_SECOND_CUSTOM);
        if (MODULE_EAI_RET_SUCCESS != eai_result) {
            AR_MSG(DBG_ERROR_PRIO,"Failed to initialize module_eai, error %d", eai_result);
            ret = CAPI_EFAILED;
            goto error;
        }

        custom_model = (uint8_t *)(params_ptr->data_ptr) + CUSTOM_MODEL_SHIFT;
        uint32_t custom_model_len = params_ptr->actual_data_len - CUSTOM_MODEL_SHIFT;
        AR_MSG_ISLAND(DBG_ERROR_PRIO, "custom_model_len:%d", custom_model_len);
        eai_result = w_module_eai_store_and_load_model(me_ptr->custom_eai_data, 2, custom_model, custom_model_len);
        if (MODULE_EAI_RET_SUCCESS != eai_result) {
            AR_MSG(DBG_ERROR_PRIO, "Fail to store and Load eAI model, err = %d", eai_result);
            ret = CAPI_EFAILED;
            goto error;
        }
        ret = posal_signal_create(&run_custom_signal, me_ptr->heap_id);
        if (AR_DID_FAIL(ret)) {
            AR_MSG(DBG_ERROR_PRIO, "MiWakeUpDspInit: error creating signal");
            goto error;
        }
        ret = posal_channel_create(&run_custom_channel, me_ptr->heap_id);
        if (AR_DID_FAIL(ret)) {
            AR_MSG(DBG_ERROR_PRIO, "MiWakeUpDspInit: error creating signal channel");
            goto error;
        }
        ret = posal_channel_add_signal(run_custom_channel, run_custom_signal, 1);
        if (AR_DID_FAIL(ret)) {
            AR_MSG(DBG_ERROR_PRIO, "MiWakeUpDspInit: error add signal");
            goto error;
        }
        if (AR_DID_FAIL(ret = posal_thread_launch(me_ptr->process_thd_id,
                                                  "custom_process", 12*1024, PRIORITY, mi_custom_process, NULL, me_ptr->heap_id))) {
            AR_MSG(DBG_ERROR_PRIO,"capi_mi_wakeup: Failed to launch mi_custom_process Thread, result: %lu", ret);
            goto error;
        }
        *me_ptr->custom_start_flag = TRUE;
    } else {
        me_ptr->process_thd_id = &xatx_xanzn_thd_id;
        me_ptr->xatx_eai_data = &xatx_eai_data;
        for (int i = 0; i < OUTCOL_E2E; i++) {
            for (int j = 0; j < NFILT; j++) {
                logfbank_e2e[i][j] = 0;
                logfbank_e2e_copy[i][j] = 0;
            }
        }
        if (!*me_ptr->xatx_start_flag && !*me_ptr->xanzn_start_flag) {
            AR_MSG(DBG_ERROR_PRIO, "MiWakeUpDspInit: !*me_ptr->xatx_start_flag && !*me_ptr->xanzn_start_flag");
            ret = posal_signal_create(&run_xatx_xanzn_signal, me_ptr->heap_id);
            if (AR_DID_FAIL(ret)) {
                AR_MSG(DBG_ERROR_PRIO, "MiWakeUpDspInit: error creating signal");
                goto error;
            }
            ret = posal_channel_create(&run_xatx_xanzn_channel, me_ptr->heap_id);
            if (AR_DID_FAIL(ret)) {
                AR_MSG(DBG_ERROR_PRIO, "MiWakeUpDspInit: error creating signal channel");
                goto error;
            }
            ret = posal_channel_add_signal(run_xatx_xanzn_channel, run_xatx_xanzn_signal, 1);
            if (AR_DID_FAIL(ret)) {
                AR_MSG(DBG_ERROR_PRIO, "MiWakeUpDspInit: error add signal");
                goto error;
            }
            /* XATX EAI  init*/
            int eai_init_flags_x = POSAL_IS_ISLAND_HEAP_ID(me_ptr->heap_id) ? EAI_INIT_FLAGS_LPI : 0;
            if(eai_init_flags_x == EAI_INIT_FLAGS_LPI) {
                POSAL_HEAP_ID q_heap_id = posal_get_island_heap_id_v2(POSAL_ISLAND_HEAP_LPASS_TCM);
                me_ptr->heap_id = q_heap_id;
            }

            eai_result = w_module_eai_init(&xatx_eai_data, me_ptr->heap_id, MLA_USAGE, 1, MLA_FRAMES_PER_SECOND_XATX);
            if (MODULE_EAI_RET_SUCCESS != eai_result) {
                AR_MSG(DBG_ERROR_PRIO,"Failed to initialize module_eai, error %d", eai_result);
                ret = CAPI_EFAILED;
                goto error;
            }

            /* Store and Load new eAI  model */
            xatx_model = (uint8_t *)(params_ptr->data_ptr) + E2E_MODEL_SHIFT;
            uint32_t xatx_model_len = params_ptr->actual_data_len - E2E_MODEL_SHIFT;
            AR_MSG_ISLAND(DBG_ERROR_PRIO, "xatx_model_len:%d", xatx_model_len);

            eai_result = w_module_eai_store_and_load_model(me_ptr->xatx_eai_data, 1, xatx_model, xatx_model_len);
            if (MODULE_EAI_RET_SUCCESS != eai_result) {
                AR_MSG(DBG_ERROR_PRIO, "Fail to store and Load eAI model, err = %d", eai_result);
                ret = CAPI_EFAILED;
                goto error;
            }

            if (AR_DID_FAIL(ret = posal_thread_launch(me_ptr->process_thd_id,
                                                      "xatx_xanzn_process", 12*1024, PRIORITY, mi_xatx_xanzn_process,NULL, me_ptr->heap_id))) {
                AR_MSG(DBG_ERROR_PRIO,"capi_mi_wakeup: Failed to launch mi_xatx_xanzn_process Thread, result: %lu", ret);
                goto error;
            }
        }
        if (model_params->model_type == MODEL_TYPE_XATX) {
            *me_ptr->xatx_start_flag = TRUE;
            AR_MSG(DBG_ERROR_PRIO, "MiWakeUpDspInit: *me_ptr->xatx_start_flag = TRUE");
        }
        if (model_params->model_type == MODEL_TYPE_XANZN) {
            *me_ptr->xanzn_start_flag = TRUE;
            AR_MSG(DBG_ERROR_PRIO, "MiWakeUpDspInit: *me_ptr->xanzn_start_flag = TRUE");
        }
    }
    qurt_pimutex_unlock(&start_flag_lock);
    return AR_EOK;
    error:
    if (!me_ptr->model_params) {
        qurt_pimutex_unlock(&start_flag_lock);
        return ret;
    }
    if (model_params->model_type == MODEL_TYPE_CUSTOM) {
        posal_signal_destroy(&run_custom_signal);
        posal_channel_destroy(&run_custom_channel);
    } else {
        if (!*me_ptr->xatx_start_flag && !*me_ptr->xanzn_start_flag) {
            posal_signal_destroy(&run_xatx_xanzn_signal);
            posal_channel_destroy(&run_xatx_xanzn_channel);
        }
    }
    me_ptr->process_thd_id = NULL;
    posal_memory_free(me_ptr->model_params);
    me_ptr->model_params = NULL;

    if (!*me_ptr->xatx_start_flag && !*me_ptr->xanzn_start_flag &&
        !*me_ptr->custom_start_flag) {
        posal_mutex_destroy(me_ptr->cal_feature_mutex);
        if (me_ptr->cal_process_buffer != NULL) {
            st_buffer_deinit(me_ptr->cal_process_buffer);
        }
        if (me_ptr->fft_params != NULL)
            posal_memory_free(me_ptr->fft_params);
        if (me_ptr->feat_params != NULL)
            posal_memory_free(me_ptr->feat_params);
        cal_feature_buffer = NULL;
        fft_params = NULL;
        feat_params = NULL;
    }
    me_ptr->cal_process_buffer = NULL;
    me_ptr->fft_params = NULL;
    me_ptr->feat_params = NULL;
    me_ptr->cal_feature_mutex = NULL;
    qurt_pimutex_unlock(&start_flag_lock);
    return ret;
}

ar_result_t MiWakeUpDspDeInit(void* _pif) {
    AR_MSG(DBG_ERROR_PRIO, "MiWakeUpDspDeInit");
    ar_result_t status = AR_EOK;
    capi_mi_wakeup_t* me_ptr = (capi_mi_wakeup_t*)_pif;
    module_eai_result_t eai_result = MODULE_EAI_RET_SUCCESS;
    module_eai_state_t eai_state = MODULE_EAI_STATE_NULL;
    if (!me_ptr->model_params) {
        AR_MSG(DBG_ERROR_PRIO, "MiWakeUpDspDeInit: model_params is null");
        return status;
    }
    qurt_pimutex_lock(&start_flag_lock);
    if (!*me_ptr->xatx_start_flag && !*me_ptr->xanzn_start_flag &&
        !*me_ptr->custom_start_flag) {
        qurt_pimutex_unlock(&start_flag_lock);
        return status;
    }
    mivw_model_params_t* model_params = me_ptr->model_params;
    if (model_params->model_type == MODEL_TYPE_CUSTOM && *me_ptr->custom_start_flag) {
        AR_MSG(DBG_ERROR_PRIO, "MiWakeUpDspDeInit: model_params->model_type == MODEL_TYPE_CUSTOM && *me_ptr->custom_start_flag");
        *me_ptr->custom_start_flag = FALSE;
        posal_signal_send(run_custom_signal);
        posal_thread_join(*me_ptr->process_thd_id, &status);
        posal_signal_destroy(&run_custom_signal);
        posal_channel_destroy(&run_custom_channel);
        eai_state = GET_MODULE_EAI_STATE(me_ptr->custom_eai_data);
        if ((MODULE_EAI_STATE_READY == eai_state) || (MODULE_EAI_STATE_MODEL_LOADED == eai_state) ||
            (MODULE_EAI_STATE_MODEL_RVCD == eai_state)) {
            eai_result = w_module_eai_unload_and_release_model(me_ptr->custom_eai_data);
            if (MODULE_EAI_RET_SUCCESS != eai_result) {
                AR_MSG(DBG_ERROR_PRIO,"Fail to unload model, err = %d", eai_result);
                status = CAPI_EFAILED;
            }
            eai_state = GET_MODULE_EAI_STATE(me_ptr->custom_eai_data);
        }
        if (MODULE_EAI_STATE_INIT == eai_state) {
            eai_result = w_module_eai_deinit(me_ptr->custom_eai_data);
            if (MODULE_EAI_RET_SUCCESS != eai_result) {
                AR_MSG(DBG_ERROR_PRIO, "Fail to deinit eAI module instance, err = %d", eai_result);
                status = CAPI_EFAILED;
            }
        }
        AR_MSG(DBG_ERROR_PRIO,"MiWakeUpDspDeInit: close custom thread");
    } else if (model_params->model_type == MODEL_TYPE_XATX && *me_ptr->xatx_start_flag) {
        *me_ptr->xatx_start_flag = FALSE;
        if (!*me_ptr->xanzn_start_flag) {
            AR_MSG(DBG_ERROR_PRIO, "MiWakeUpDspDeInit: !*me_ptr->xanzn_start_flag");
            posal_signal_send(run_xatx_xanzn_signal);
            posal_thread_join(*me_ptr->process_thd_id, &status);
            posal_signal_destroy(&run_xatx_xanzn_signal);
            posal_channel_destroy(&run_xatx_xanzn_channel);

            eai_state = GET_MODULE_EAI_STATE(me_ptr->xatx_eai_data);
            if ((MODULE_EAI_STATE_READY == eai_state) || (MODULE_EAI_STATE_MODEL_LOADED == eai_state) ||
                (MODULE_EAI_STATE_MODEL_RVCD == eai_state)) {
                eai_result = w_module_eai_unload_and_release_model(me_ptr->xatx_eai_data);
                if (MODULE_EAI_RET_SUCCESS != eai_result) {
                    AR_MSG(DBG_ERROR_PRIO, "Fail to unload model, err = %d", eai_result);
                    status = CAPI_EFAILED;
                }
                eai_state = GET_MODULE_EAI_STATE(me_ptr->xatx_eai_data);
            }
            if (MODULE_EAI_STATE_INIT == eai_state) {
                eai_result = w_module_eai_deinit(me_ptr->xatx_eai_data);
                if (MODULE_EAI_RET_SUCCESS != eai_result) {
                    AR_MSG(DBG_ERROR_PRIO, "Fail to deinit eAI module instance, err = %d", eai_result);
                    status = CAPI_EFAILED;
                }
            }
            AR_MSG(DBG_ERROR_PRIO, "MiWakeUpDspDeInit: close xatx xanzn thread");
        } else {
            AR_MSG(DBG_ERROR_PRIO, "MiWakeUpDspDeInit: close xatx DspProcess");
        }
    } else if (model_params->model_type == MODEL_TYPE_XANZN && *me_ptr->xanzn_start_flag) {
        *me_ptr->xanzn_start_flag = FALSE;
        if (!*me_ptr->xatx_start_flag) {
            AR_MSG(DBG_ERROR_PRIO, "MiWakeUpDspDeInit: !*me_ptr->xatx_start_flag");
            posal_signal_send(run_xatx_xanzn_signal);
            posal_thread_join(*me_ptr->process_thd_id, &status);
            posal_signal_destroy(&run_xatx_xanzn_signal);
            posal_channel_destroy(&run_xatx_xanzn_channel);

            eai_state = GET_MODULE_EAI_STATE(me_ptr->xatx_eai_data);
            if ((MODULE_EAI_STATE_READY == eai_state) || (MODULE_EAI_STATE_MODEL_LOADED == eai_state) ||
                (MODULE_EAI_STATE_MODEL_RVCD == eai_state)) {
                eai_result = w_module_eai_unload_and_release_model(me_ptr->xatx_eai_data);
                if (MODULE_EAI_RET_SUCCESS != eai_result) {
                    AR_MSG(DBG_ERROR_PRIO,"Fail to unload model, err = %d", eai_result);
                    status = CAPI_EFAILED;
                }
                eai_state = GET_MODULE_EAI_STATE(me_ptr->xatx_eai_data);
            }
            if (MODULE_EAI_STATE_INIT == eai_state) {
                eai_result = w_module_eai_deinit(me_ptr->xatx_eai_data);
                if (MODULE_EAI_RET_SUCCESS != eai_result) {
                    AR_MSG(DBG_ERROR_PRIO,"Fail to deinit eAI module instance, err = %d",eai_result);
                    status = CAPI_EFAILED;
                }
            }
            AR_MSG(DBG_ERROR_PRIO, "MiWakeUpDspDeInit: close xatx xanzn thread");
        } else {
            AR_MSG(DBG_ERROR_PRIO, "MiWakeUpDspDeInit: close xanzn DspProcess");
        }
    }
    me_ptr->process_thd_id = NULL;
    posal_memory_free(me_ptr->model_params);
    me_ptr->model_params = NULL;
    if (!*me_ptr->xatx_start_flag && !*me_ptr->xanzn_start_flag &&
        !*me_ptr->custom_start_flag) {
        AR_MSG(DBG_ERROR_PRIO,"MiWakeUpDspDeInit: close xatx xanzn custom DspProcess");
        posal_mutex_destroy(me_ptr->cal_feature_mutex);
        if (me_ptr->cal_process_buffer != NULL) {
            st_buffer_deinit(me_ptr->cal_process_buffer);
        }
        if (me_ptr->fft_params != NULL)
            posal_memory_free(me_ptr->fft_params);
        if (me_ptr->feat_params != NULL)
            posal_memory_free(me_ptr->feat_params);
        cal_feature_buffer = NULL;
        fft_params = NULL;
        feat_params = NULL;
    }
    me_ptr->cal_process_buffer = NULL;
    me_ptr->fft_params = NULL;
    me_ptr->feat_params = NULL;
    me_ptr->cal_feature_mutex = NULL;
    qurt_pimutex_unlock(&start_flag_lock);
    return status;
}

ar_result_t mi_custom_process(void* handle) {
    capi_err_t result = CAPI_EOK;
    module_eai_result_t eai_result = MODULE_EAI_RET_SUCCESS;
    AR_MSG(DBG_ERROR_PRIO, "enter custom process");
    while(1) {
        posal_channel_wait(run_custom_channel, 1);
        if (!custom_start_flag) {
            return AR_EOK;
        }
        posal_signal_clear(run_custom_signal);
        int label = WAKEUP_FAIL;
        float output[NUM_LABELS_CUSTOM] = {0};
        float logits_custom[NUM_LABELS_CUSTOM] = {0};
        float custom_temp = 0.0f;
        int floor_value = 0;
        uint8_t custom_input[OUTCOL*NFILT] = {0};
        uint8_t custom_eai_output[NUM_LABELS_CUSTOM] = {0};
        float logfbank_custom[NFILT][OUTCOL];
        posal_mutex_lock(cal_feature_mutex);
        float temp[OUTCOL];
        for (int i = 0; i < OUTCOL; i++) {
            temp[i] = 0;
        }
        for (int i = 0; i < NFILT; i++) {
            for (int j = 0; j < OUTCOL; j++) {
                temp[j] += feat_params->logfbank_custom[i][j];
            }
        }
        for (int i = 0; i < OUTCOL; i++) {
            temp[i] = temp[i] * smooth;
        }
        for (int i = 0; i < NFILT; i++) {
            for (int j = 0; j < OUTCOL; j++) {
                logfbank_custom[i][j] = feat_params->logfbank_custom[i][j] - temp[j];
            }
        }
        posal_mutex_unlock(cal_feature_mutex);
        for (int i = 0; i < NFILT; i++) {
            for (int j = 0; j < OUTCOL; j++) {
                custom_temp = (logfbank_custom[i][j] / CUSTOM_QUANTIZE_SCALE) + CUSTOM_QUANTIZE_ZERO; //quantize input
                if (custom_temp < 0) {
                    custom_temp -= 0.5f;
                } else {
                    custom_temp += 0.5f;
                }
                floor_value = (int)custom_temp;
                if (custom_temp < -128.0f) {
                    custom_input[i*OUTCOL+j] = (uint8_t)(-128);
                } else {
                    if(custom_temp > 127.0f) {
                        custom_input[i*OUTCOL+j] = (uint8_t)(127);
                    } else {
                        custom_input[i*OUTCOL+j] = (uint8_t)floor_value;
                    }
                }
            }
        }
        eai_result = w_module_eai_execute(&custom_eai_data, custom_input, OUTCOL * NFILT, custom_eai_output, NUM_LABELS_CUSTOM);
        if (MODULE_EAI_RET_SUCCESS != eai_result) {
            AR_MSG_ISLAND( DBG_ERROR_PRIO, "custom model: module_eai_execute failed with error %d", result);
            return CAPI_EFAILED;
        }

        /*------------dequantize  uint8 output to float32------------*/
        for(int i = 0; i < NUM_LABELS_CUSTOM; i++) {
            output[i] = ((int8_t)custom_eai_output[i] - CUSTOM_DEQUANTIZE_ZERO) * CUSTOM_DEQUANTIZE_SCALE;
        }
        float sum = 0;
        for (int j = 0; j < NUM_LABELS_CUSTOM; j++) {
            logits_custom[j] = expf(output[j]);
            sum += logits_custom[j];
        }
        for (int i = 0; i < NUM_LABELS_CUSTOM; i++) {
            feat_params->model_logits_s_custom[MODEL_SMOOTH_LEN - 1][i] = (float)(logits_custom[i] / sum) + e;
        }
        label = cal_label_custom(feat_params, xanzn_start_flag);
        if(label == WAKEUP_CUSTOM) {
            detected_flag = label;
            AR_MSG_ISLAND(DBG_ERROR_PRIO, "mivwtest: voice detect! label_custom:%d.", label);
        }
    }
    return AR_EOK;
}


ar_result_t mi_xatx_xanzn_process(void* handle) {
    capi_err_t result = CAPI_EOK;
    module_eai_result_t eai_result = MODULE_EAI_RET_SUCCESS;

    AR_MSG(DBG_ERROR_PRIO, "enter xatx xanzn process");
    while(1) {
        posal_channel_wait(run_xatx_xanzn_channel, 1);
        if (!xatx_start_flag && !xanzn_start_flag) {
            AR_MSG_ISLAND(DBG_ERROR_PRIO, "!*me_ptr->xatx_start_flag && !*me_ptr->xanzn_start_flag");
            return AR_EOK;
        }
        posal_signal_clear(run_xatx_xanzn_signal);
        int label = WAKEUP_FAIL;
        float output_xatx[NUM_LABELS_XIAOAITONGXUE] = {0.0f};

        posal_mutex_lock(cal_feature_mutex);
        float temp[NFILT];
        for (int i = 0; i < NFILT; i++) {
            temp[i] = 0;
        }
        for (int i = 0; i < OUTCOL_E2E; i++) {
            for (int j = 0; j < NFILT; j++) {
                temp[j] += logfbank_e2e[i][j];
                logfbank_e2e_copy[i][j] = logfbank_e2e[i][j];
            }
        }
        for (int i = 0; i < NFILT; i++) {
            temp[i] = temp[i] * t;
        }
        for (int i = 0; i < OUTCOL_E2E; i++) {
            for (int j = 0; j < NFILT; j++) {
                logfbank_e2e_copy[i][j] = logfbank_e2e_copy[i][j] - temp[j];
            }
        }
        posal_mutex_unlock(cal_feature_mutex);
        /*------------EAI  inference--------------------*/
        //AR_MSG_ISLAND( DBG_ERROR_PRIO, "enter XATX eai execute");
        float eai_temp = 0.0f;
        int floor_eai = 0;
        uint8_t eai_input[OUTCOL_E2E * NFILT] = {0};
        uint8_t eai_output[NUM_LABELS_XIAOAITONGXUE] = {0};
        for (int i = 0; i < OUTCOL_E2E; i++) {
            for (int j = 0; j < NFILT; j++) {
                eai_temp = (logfbank_e2e_copy[i][j] / E2E_QUANTIZE_SCALE) + E2E_QUANTIZE_ZERO; //best xatx model
                if (eai_temp < 0) {
                    eai_temp -= 0.5f;
                } else{
                    eai_temp += 0.5f;
                }
                floor_eai = (int)eai_temp;
                if (eai_temp < -128.0f) {
                    eai_input[i * NFILT + j] = (uint8_t)(-128);
                } else {
                    if (eai_temp > 127.0f) {
                        eai_input[i * NFILT + j] = (uint8_t)(127);
                    } else {
                        eai_input[i * NFILT + j] = (uint8_t)floor_eai;
                    }
                }
            }
        }
        eai_result = w_module_eai_execute(&xatx_eai_data, eai_input,OUTCOL_E2E*NFILT, eai_output, NUM_LABELS_XIAOAITONGXUE);
        if (MODULE_EAI_RET_SUCCESS != eai_result) {
            AR_MSG_ISLAND( DBG_ERROR_PRIO, "xatx model: module_eai_execute failed with error %d", result);
            return CAPI_EFAILED;
        }
        /*------------dequantize  uint8 output to float32------------*/
        for (int i = 0; i < NUM_LABELS_XIAOAITONGXUE; i++) {
            output_xatx[i] = ((int8_t)eai_output[i] - E2E_DEQUANTIZE_ZERO) * E2E_DEQUANTIZE_SCALE;//best_xatx_mdoel
        }
        for (int i = 0; i < NUM_LABELS_XIAOAITONGXUE; i++) {
            feat_params->model_logits_s_e2e[MODEL_SMOOTH_LEN - 1][i] = output_xatx[i];
        }
        label = cal_label_e2e(feat_params, xatx_start_flag, xanzn_start_flag);
        if (label > 0) {
            AR_MSG_ISLAND(DBG_ERROR_PRIO, "mivwtest: voice detect! label_e2e:%d.", label);
            detected_flag = label;
            for (int i = 0; i < OUTCOL_E2E; i++) {
                for (int j = 0; j < NFILT; j++) {
                    logfbank_e2e[i][j] = 0;
                    logfbank_e2e_copy[i][j] = 0;
                }
            }
        }
    }
    return AR_EOK;
}

void cal_feature(void* _pif) {
    capi_mi_wakeup_t* me_ptr = (capi_mi_wakeup_t*)_pif;
    mivw_feat_params_t* feat_params = me_ptr->feat_params;
    mivw_fft_params_t* fft_params = me_ptr->fft_params;
    float inputdata[MIVW_FRAMELEN] = {0.0f};

    float feat[NFILT] = {0};
    float fbank[NFILT] = {0};
    int i, j;
    posal_mutex_lock(*me_ptr->cal_feature_mutex);
    for (i = 1; i < OUTCOL_E2E; i++) {
        for (j = 0; j < NFILT; j++) {
            logfbank_e2e[i-1][j] = logfbank_e2e[i][j];
        }
    }
    for (i = 1; i < OUTCOL; i++) {
        for (j = 0; j < NFILT; j++) {
            feat_params->logfbank_custom[j][i-1] = feat_params->logfbank_custom[j][i];
        }
    }
    for (i = 0; i < MIVW_FRAMELEN; i++) {
        inputdata[i] = (float)(inputbuffer[i]);
    }
    getmfcc(inputdata, feat, fbank, fft_params);
    for (i = 0; i < NFILT; i++) {
        logfbank_e2e[OUTCOL_E2E - 1][i] = feat[i];
    }

    for (i = 0; i < NFILT; i++) {
        feat_params->logfbank_custom[i][OUTCOL - 1] = fbank[i];
    }
    posal_mutex_unlock(*me_ptr->cal_feature_mutex);
}


int MiWakeUpDspProcess(void* _pif, const void* samples, int num_samples) {
    static int cal_feature_cnt = 0;
    const int run_xatx_xanzn_model_period = XATX_XANZN_PERIOD;
    const int run_custom_model_period = CUSTOM_PERIOD;
    capi_mi_wakeup_t* me_ptr = (capi_mi_wakeup_t*)_pif;
    mivw_model_params_t* model_params = me_ptr->model_params;
    st_buffer_t* cal_process_buffer = me_ptr->cal_process_buffer;
    if (!model_params)
        return WAKEUP_FAIL;
    if (!cal_process_buffer)
        return WAKEUP_FAIL;
    if (*me_ptr->xatx_start_flag) {
        if (model_params->model_type != MODEL_TYPE_XATX) {
            return detected_flag;
        }
    } else if (*me_ptr->xanzn_start_flag) {
        if (model_params->model_type != MODEL_TYPE_XANZN) {
            return detected_flag;
        }
    } else if (*me_ptr->custom_start_flag) {
        if (model_params->model_type != MODEL_TYPE_CUSTOM) {
            return detected_flag;
        }
    }
    uint8_t *rd_ptr = cal_process_buffer->rd_ptr;


    st_buffer_write(cal_process_buffer, (uint8_t *)samples, num_samples * 2);
    if (cal_process_buffer->unread_bytes >= MIVW_FRAMELEN * 4) {
        for (int i = 0; i < 2; i++) {
            st_buffer_read(cal_process_buffer, (uint8_t *)(inputbuffer), MIVW_FRAMELEN * 2,
                           &rd_ptr, FALSE);
            st_buffer_flush(cal_process_buffer, MIVW_STEPLEN * 2);
            cal_feature(_pif);
            cal_feature_cnt++;

            if (*me_ptr->xatx_start_flag || *me_ptr->xanzn_start_flag) {
                if (cal_feature_cnt % run_xatx_xanzn_model_period == 0) {
                    posal_signal_send(run_xatx_xanzn_signal);
                    //AR_MSG_ISLAND(DBG_ERROR_PRIO, "send xatx xanzn signal");
                }
            }
            if (*me_ptr->custom_start_flag) {
                if (cal_feature_cnt % run_custom_model_period == 0) {
                    posal_signal_send(run_custom_signal);
                    //AR_MSG_ISLAND(DBG_ERROR_PRIO, "send custom signal");
                }
            }
            if (cal_feature_cnt == max(run_xatx_xanzn_model_period, run_custom_model_period))
                cal_feature_cnt = 0;
            rd_ptr = cal_process_buffer->rd_ptr;
        }
    }
    return detected_flag;
}

void MiWakeUpDspReset(void* _pif) {
    detected_flag = WAKEUP_FAIL;
    capi_mi_wakeup_t* me_ptr = (capi_mi_wakeup_t*)_pif;
    st_buffer_t* cal_process_buffer = me_ptr->cal_process_buffer;
    for (int i = 0; i < OUTCOL_E2E; i++) {
        for (int j = 0; j < NFILT; j++) {
            logfbank_e2e[i][j] = 0;
            logfbank_e2e_copy[i][j] = 0;
        }
    }
    for (int i = 0; i < CUSTOM_LENGTH; i++) {
        for(int j = 0; j < CUSTOM_PHONE_MAX_LEN; j++) {
            mi_custom_matrix[i][j] = 0;
        }
    }
    if (cal_process_buffer)
        st_buffer_reset(cal_process_buffer);
}

// END Audio_XiaoAi