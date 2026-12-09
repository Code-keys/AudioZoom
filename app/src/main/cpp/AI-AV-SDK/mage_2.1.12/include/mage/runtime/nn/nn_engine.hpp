#ifndef MAGE_RUNTIME_NN_NN_ENGINE_HPP__
#define MAGE_RUNTIME_NN_NN_ENGINE_HPP__

#include "mage/runtime/nn/nn_executor.hpp"

/**
 * @defgroup runtime Runtime
 * @{
 *      @defgroup nn NN
 * @}
 */

namespace mage
{
/**
 * @addtogroup nn
 * @{
 */

/**
 * @brief Alias for a map of string names to std::unordered_map<std::string, std::string>.
 */
using NNConfig = std::unordered_map<std::string, std::string>;

/**
 * @brief Class representing a neural network engine.
 *
 * This class provides functionality for creating neural network executors.
 */
class MAGE_EXPORTS NNEngine
{
public:
    /**
     * @brief Constructor for NNEngine.
     *
     * @param ctx Pointer to the execution context.
     * @param enable_nn Flag indicating whether neural network support is enabled.
     */
    NNEngine(Context *ctx, MI_BOOL enable_nn);

    /**
     * @brief Destructor for NNEngine.
     */
    ~NNEngine();

    /**
     * @brief Disable copy and assignment constructor operations.
     */
    MAGE_DISABLE_COPY_AND_ASSIGN(NNEngine);

    /**
     * @brief Create a neural network executor from minn file.
     *
     * @param minn_file Path to the minn file.
     * @param decrypt_key Decryption key for the minn file.
     * @param config Configuration for the executor
     * Configuration options:
     *     -----------------------------------------------------------------------------------------------------------------------------
     *    |               key              |            value           |                          explain                              |
     *    |--------------------------------|----------------------------|---------------------------------------------------------------|
     *    | perf_level                     | PERF_STANDBY               | comm config, performance levels                               |
     *    |                                | PERF_LOW                   | supported   platform: qcom(snpe)  (default PERF_HIGH),        |
     *    |                                | PERF_LOW_L1                |                       qcom(qnn)   (default NOT SET),          |
     *    |                                | PERF_LOW_L2                |                       mtk(np)     (default PERF_HIGH),        |
     *    |                                | PERF_NORMAL                |                       xiaomi(xnn) (default PERF_STANDBY)      |
     *    |                                | PERF_NORMAL_L1             | unsupported platform: mnn                                     |
     *    |                                | PERF_NORMAL_L2             |                                                               |
     *    |                                | PERF_HIGH                  |                                                               |
     *    |                                | PERF_HIGH_L1               |                                                               |
     *    |                                | PERF_HIGH_L2               |                                                               |
     *    |                                | PERF_MAX                   |                                                               |
     *    |--------------------------------|----------------------------|---------------------------------------------------------------|
     *    | profiling_path                 | user defined path string   | comm config, path for dump profiling                          |
     *    |                                | (default empty)            | supported   platform: qcom(snpe/qnn), xiaomi(xnn)             |
     *    |                                |                            | unsupported platform: mtk(np), mnn                            |
     *    |--------------------------------|----------------------------|---------------------------------------------------------------|
     *    | log_level                      | LOG_ERROR (default)        | comm config, log levels                                       |
     *    |                                | LOG_INFO                   | supported   platform: qcom(snpe/qnn), xiaomi(xnn)             |
     *    |                                | LOG_DEBUG                  | unsupported platform: mtk(np), mnn                            |
     *    |--------------------------------|----------------------------|---------------------------------------------------------------|
     *    | backend                        | CPU                        | comm config, backend type                                     |
     *    |                                | GPU                        | supported platform: qcom(snpe),  CPU/GPU/NPU (default NPU)    |
     *    |                                | NPU                        |                     qcom(qnn),   NPU         (default NPU)    |
     *    |                                |                            |                     mtk(np),     NPU         (default NPU)    |
     *    |                                |                            |                     xiaomi(xnn), NPU         (default NPU)    |
     *    |                                |                            |                     mnn,         CPU/GPU/NPU (default CPU)    |
     *    |--------------------------------|----------------------------|---------------------------------------------------------------|
     *    | profiling_level                | PROFILING_OFF (default)    | comm config, profiling levels                                 |
     *    |                                | PROFILING_BASIC            | supported platform: qcom(snpe/qnn)                            |
     *    |                                | PROFILING_DETAILED         | unsupported platform: mtk(np), xiaomi(xnn), mnn               |
     *    |--------------------------------|----------------------------|---------------------------------------------------------------|
     *    | priority_level                 | PRIORITY_DEFAULT (default) | comm config, priority levels                                  |
     *    |                                | PRIORITY_LOW               | supported platform: xiaomi(xnn), mace                         |
     *    |                                | PRIORITY_NORMAL            | unsupported platform: qcom(snpe/qnn), mtk(np), mnn            |
     *    |                                | PRIORITY_HIGH              |                                                               |
     *    |                                | PRIORITY_MAX               |                                                               |
     *    |--------------------------------|----------------------------|---------------------------------------------------------------|
     *    | optimize_rpc                   | TRUE                       | comm config, optimize multi thread rpc                        |
     *    |                                | FALSE (default)            | supported platform: xiaomi(xnn)                               |
     *    |                                |                            | unsupported platform: qcom(snpe/qnn), mtk(np), mnn            |
     *    |--------------------------------|----------------------------|---------------------------------------------------------------|
     *    | htp_mem_step_size              | 0~32 (default 0)           | qcom htp config, unit in MB                                   |
     *    |                                |                            | supported platform: qcom(snpe/qnn)                            |
     *    |                                |                            | unsupported platform: mtk(np), xiaomi(xnn), mnn               |
     *    |--------------------------------|----------------------------|---------------------------------------------------------------|
     *    | htp_async_call                 | TRUE (default)             | specialized config, whether qnn/snpe forward use async thread |
     *    |                                |                            |                     call                                      |
     *    |                                | FALSE                      | supported platform: qcom(qnn/snpe)                            |
     *    |--------------------------------|----------------------------|---------------------------------------------------------------|
     *    | htp_init_timeout               | 0~18446744073709551        | Init terminated when exceeding time limit, unit in float ms   |
     *    |                                | (default 0:NOT SET)        | supported platform: qcom(qnn)                                 |
     *    |                                |                            | unsupported platform: qcom(snpe), mtk(np), xiaomi(xnn), mnn   |
     *    |--------------------------------|----------------------------|---------------------------------------------------------------|
     *    | forward_timeout                | 0~18446744073709551        | Forward terminated when exceeding time limit, unit in float ms|
     *    |                                | (default 0:NOT SET)        | supported platform: qcom(snpe/qnn), xiaomi(xnn)               |
     *    |                                |                            | unsupported platform: mtk(np), mnn                            |
     *    |--------------------------------|----------------------------|---------------------------------------------------------------|
     *    | snpe_unsigned_pd               | TRUE (default)             | specialized config, whether unsigned PD is enabled            |
     *    |                                | FALSE                      | supported platform: qcom(snpe)                                |
     *    |--------------------------------|----------------------------|---------------------------------------------------------------|
     *    | qnn_budget                     | 1,2,...,32,... (default 0) | configure the read memory budget of the model in megabytes    |
     *    |                                |                            | if budget is 0 or budget size is greater than model size,     |
     *    |                                |                            | budget would be set to disabled                               |
     *    |                                |                            | supported platform: qcom(qnn)                                 |
     *    |--------------------------------|----------------------------|---------------------------------------------------------------|
     *    | qnn_graph_ids                  | 1;2;3 (default empty)      | specialized config, specify which graph to init               |
     *    |                                |                            | supported platform: qcom(qnn)                                 |
     *    |--------------------------------|----------------------------|---------------------------------------------------------------|
     *    | qnn_udo_path                   | user defined path string   | specialized config, Path to the User Defined Operation file   |
     *    |                                | (default empty)            | supported platform: qcom(qnn)                                 |
     *    |--------------------------------|----------------------------|---------------------------------------------------------------|
     *    | qnn_hmx_perf_level             | PERF_STANDBY               | specialized config, set qnn hmx performance levels            |
     *    |                                | PERF_LOW                   | supported platform: qcom(qnn) (default NOT SET)               |
     *    |                                | PERF_LOW_L1                |                                                               |
     *    |                                | PERF_LOW_L2                |                                                               |
     *    |                                | PERF_NORMAL                |                                                               |
     *    |                                | PERF_NORMAL_L1             |                                                               |
     *    |                                | PERF_NORMAL_L2             |                                                               |
     *    |                                | PERF_HIGH                  |                                                               |
     *    |                                | PERF_HIGH_L1               |                                                               |
     *    |                                | PERF_HIGH_L2               |                                                               |
     *    |                                | PERF_MAX                   |                                                               |
     *    |--------------------------------|----------------------------|---------------------------------------------------------------|
     *    | qnn_init_perf_level            | PERF_STANDBY               | specialized config, set qnn init performance levels           |
     *    |                                | PERF_LOW                   | supported platform: qcom(qnn) (default NOT SET)               |
     *    |                                | PERF_LOW_L1                |                                                               |
     *    |                                | PERF_LOW_L2                |                                                               |
     *    |                                | PERF_NORMAL                |                                                               |
     *    |                                | PERF_NORMAL_L1             |                                                               |
     *    |                                | PERF_NORMAL_L2             |                                                               |
     *    |                                | PERF_HIGH                  |                                                               |
     *    |                                | PERF_HIGH_L1               |                                                               |
     *    |                                | PERF_HIGH_L2               |                                                               |
     *    |                                | PERF_MAX                   |                                                               |
     *    |--------------------------------|----------------------------|---------------------------------------------------------------|
     *    | qnn_spill_fill_buffer_group_id | 1~127                      | specialized config, set qnn spill fill group id               |
     *    |                                | (default NOT SET)          | supported platform: qcom(qnn) (default NOT SET)               |
     *    |--------------------------------|----------------------------|---------------------------------------------------------------|
     *    | qnn_spill_fill_buffer_size     | 0~17592186044416           | specialized config, set qnn spill fill buffer size(MB)        |
     *    |                                | (default 0:NOT SET)        | supported platform: qcom(qnn) (default NOT SET)               |
     *    |--------------------------------|----------------------------|---------------------------------------------------------------|
     *    | mnn_dump_layers                | TRUE                       | specialized config, whether dump all layers output            |
     *    |                                | FALSE (default)            | supported platform: mnn                                       |
     *    |                                |                            |                                                               |
     *    |--------------------------------|----------------------------|---------------------------------------------------------------|
     *    | mnn_precision                  | PRECISION_HIGH             | specialized config, Precision for the MNN executor            |
     *    |                                | PRECISION_NORMAL (default) | supported platform: mnn                                       |
     *    |                                | PRECISION_LOW              |                                                               |
     *    |--------------------------------|----------------------------|---------------------------------------------------------------|
     *    | mnn_memory                     | MEMORY_HIGH                | specialized config, Memory configuration for the MNN executor |
     *    |                                | MEMORY_NORMAL (default)    | supported platform: mnn                                       |
     *    |                                | MEMORY_LOW                 |                                                               |
     *    |--------------------------------|----------------------------|---------------------------------------------------------------|
     *    | mnn_tuning                     | GPU_TUNING_NONE (default)  | specialized config, Tuning options for the MNN executor       |
     *    |                                | GPU_TUNING_HEAVY           | supported platform: mnn                                       |
     *    |                                | GPU_TUNING_WIDE            |                                                               |
     *    |--------------------------------|----------------------------|---------------------------------------------------------------|
     *    | mnn_clmem                      | GPU_MEMORY_NONE (default)  | specialized config, OpenCL memory type for the MNN executor   |
     *    |                                | GPU_MEMORY_BUFFER          | supported platform: mnn                                       |
     *    |                                | GPU_MEMORY_IMAGE           |                                                               |
     *    |--------------------------------|----------------------------|---------------------------------------------------------------|
     *    | xnn_layer_dump_path            | user defined path string   | specialized config, path for dump layer data                  |
     *    |                                | (default empty)            | supported platform: xiaomi(xnn)                               |
     *    |                                |                            | if specified, will enable layer dump automatically            |
     *    |--------------------------------|----------------------------|---------------------------------------------------------------|
     *    | xnn_set_name                   | user defined name string   | specialized config, set xnn name for log debug                |
     *    |                                | (default minn file name)   | supported platform: xiaomi(xnn)                               |
     *     -----------------------------------------------------------------------------------------------------------------------------|
     *    | gpu_cache_file                 | user defined path string   | specialized config, absolute path to a read-write file to     |
     *    |                                |                            |                     store reusable data for fast              |
     *    |                                |                            |                     initialization of the current gpu device  |
     *    |                                |                            | supported platform: mace(GPU), mnn(GPU)                       |
     *     -----------------------------------------------------------------------------------------------------------------------------
     * Configuration usage
     *     NNConfig config;
     *     config["perf_level"] = "PERF_NORMAL";
     * @return Shared pointer to the created NNExecutor, or MI_NULL if the creation failed.
     */
    std::shared_ptr<NNExecutor> CreateNNExecutor(const std::string &minn_file,
                                                 const std::string &decrypt_key,
                                                 const NNConfig &config = NNConfig());

    /**
     * @brief Create a neural network executor from minn data.
     *
     * @param minn_data minn data pointer.
     * @param minn_size minn data size.
     * @param decrypt_key Decryption key for the minn file.
     * @param config Configuration for the executor.
     * Configuration options: same as above
     * Configuration usage: same as above
     * @return Shared pointer to the created NNExecutor, or MI_NULL if the creation failed.
     */
    std::shared_ptr<NNExecutor> CreateNNExecutor(const MI_U8 *minn_data,
                                                 MI_S64 minn_size,
                                                 const std::string &decrypt_key,
                                                 const NNConfig &config = NNConfig());

    /**
     * @brief Create a neural network executor from minb file.
     *
     * @param minb_file Path to the minb file.
     * @param minn_name minn name in minb.
     * @param decrypt_key Decryption key for the target minn in minb file.
     * @param config Configuration for the executor
     * @return Shared pointer to the created NNExecutor, or MI_NULL if the creation failed.
     */
    std::shared_ptr<NNExecutor> CreateNNExecutor(const std::string &minb_file,
                                                 const std::string &minn_name,
                                                 const std::string &decrypt_key,
                                                 const NNConfig &config = NNConfig());

private:
    Context *m_ctx;         /*!< Pointer to the execution context. */
    MI_BOOL m_enable_nn;    /*!< Flag indicating whether neural network support is enabled. */
};

/**
 * @}
 */
} // namespace mage

#endif // MAGE_RUNTIME_NN_NN_ENGINE_HPP__
