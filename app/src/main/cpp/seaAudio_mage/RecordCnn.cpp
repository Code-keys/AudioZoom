//
// Created by mi on 2026/7/16.
//
#include "dlfcn.h"
#include "RecordCnn.h"
#include "mage/runtime/nn.h"                                    // import NN module
#include "mage/runtime/logger.h"                                // import logger module
#include <unordered_map>                                        // import unordered map

#define NN_TAG "NN_SAMPLE"                                      // define nn tag

typedef struct mire_api_t {
    void *psend;

    uint32_t samplerate;
    uint32_t channels;
    uint32_t bit_width;
    bool is_float_input;
} mire_api_t;


struct ModelInfo                                                // configuration struct for nn model
{
    std::string model_file;                                     // file path of model
    std::string key;                                            // decrypte key for model
    std::vector<std::string> input_node;                        // input node name
    std::vector<std::string> output_node;                       // output node name
    std::string input_file;                                     // file path of test input

    mage::Context* ctx;
    mage::NNEngine* engine;
    std::shared_ptr<mage::NNExecutor> executor;                 // hold shared_ptr to prevent premature destruction
};

struct ModelFileInfo
{
    std::string file_path;
    std::string minn_name;
};

static std::shared_ptr<mage::Context> CreateNNContext()
{
    mage::Config config;
    config.SetNNConf(MI_TRUE);                                  // enbale nn module

    std::shared_ptr<mage::Context> ctx = std::make_shared<mage::Context>(config); // create context object
    if (MI_NULL == ctx)
    {
        return MI_NULL;
    }

    if (ctx->Initialize() != mage::Status::OK)                  // initialize context
    {
        ALOGD("failed to initialize context\n %d", 0);
        return MI_NULL;
    }

    ALOGD("CreateNNContext initialize context %p", ctx.get());
    return ctx;
}

MAGE_EXPORTS
void* mirecord_api_init(const char *modelPath, uint32_t samplerate, uint32_t channels, uint32_t bit_width, uint32_t fade_nums)
{
    if (!mage::Context::IsPlatformSupported())
    {
        return 0;
    }
    ALOGD("Context IsPlatformSupported = %d", 1);

    std::shared_ptr<mage::Context> ctx = CreateNNContext();       // create context for sample
    if (MI_NULL == ctx)
    {
        return 0;
    }
    ALOGD("get nn CreateNNContext:  %p", ctx.get());

    mage::Status stat;

    auto model = new ModelInfo();                                            // set nn info

    model->ctx = ctx.get();
    model->model_file  = modelPath;

    model->key         = "1234";
    model->input_node  = {"images"};
    model->output_node = {"output0"};

//    if (std::string(modelPath).find("inception_v3") != std::string::npos){
//        model->key         = "abcdefg";
//        model->input_node  = {"input"};
//        model->output_node = {"InceptionV3/Predictions/Reshape_1"};
//    }

    model->input_file  = "/data/local/mage/mage2.0/data/nn/trash_1x299x299x3_f32.bin";

    mage::NNEngine *nn_engine = ctx->GetNNEngine();             // get nn engine
    if (!nn_engine)
    {
        ALOGD("failed to get nn engine: %s\n", ctx->GetLogger()->GetErrorString().c_str());
        return nullptr;
    }
    model->engine = nn_engine;
    ALOGD("get nn engine:  %p", nn_engine);

    // configure qnn-specific options
    mage::NNConfig config;
//    config["backend"]      = "CPU";                           // GPU or NPU
    config["perf_level"]   = "PERF_HIGH";                      // performance level
    config["log_level"]    = "LOG_INFO";                       // log verbosity
    std::shared_ptr<mage::NNExecutor> nn_executor = MI_NULL;

    if (model->model_file.find("minb") != std::string::npos)
    {
        nn_executor = nn_engine->CreateNNExecutor(model->model_file, "XXXX", model->key, config);              // creat nn executor from minb model
    }
    else
    {
        nn_executor = nn_engine->CreateNNExecutor(model->model_file, model->key, config);                                           // creat nn executor from minn model
        ALOGD("CreateNNExecutor:  file=%s    (%s)", model->model_file.c_str(), model->key.c_str() );
    }
    ALOGD("get nn nn_executor:  %p", nn_executor.get());
    if (!nn_executor)
    {
        ALOGD("failed to create nn executor: \n%s", ctx->GetLogger()->GetErrorString().c_str());
        return nullptr;
    }

    if (nn_executor->Initialize() != mage::Status::OK)          // initialize nn executor
    {
        ALOGD("failed to initialize nn executor: \n%s", ctx->GetLogger()->GetErrorString().c_str());
        return nullptr;
    }
    model->executor = nn_executor;

    ALOGD("ALL initialize OK Done:  %s", ctx->GetLogger()->GetErrorString().c_str());

    // warmup
    uint8_t* images [ 256 *  24  * 4 ];
    uint8_t* output [ 1 *  4  * 4 ];

    mirecord_api_process( model, images, images, 299 * 299 * 3, true, true);

    return model;
};
MAGE_EXPORTS
void mirecord_api_process(void *_me_ptr, const void *in, void *out, size_t bytesize, bool enable_flag, bool seek_flag)
{
    auto model = (ModelInfo*) _me_ptr;
    ALOGD("mirecord_api_process enter:  %p", _me_ptr);

    mage::Mat src(model->ctx, mage::ElemType::F32, {24, 256, 1},
                  mage::Buffer(MAGE_MEM_HEAP, 24 * 256 * 4, 24 * 256 * 4, (void*) in, (void*) in, 0)
    );
    mage::Mat dst(model->ctx, mage::ElemType::F32, {1, 4},
                  mage::Buffer(MAGE_MEM_HEAP, 4 * 4, 4 * 4, (void*) out, (void*) out, 0)
    );    // create output Mat object

    {
        // FOR inception_v3
        mage::Mat src(model->ctx, mage::ElemType::F32, {299,  299, 3});    // create input Mat object
        mage::Mat dst(model->ctx, mage::ElemType::F32, {  1, 1001, 1});    // create output Mat object
    }
    mage::MatMap input  = {{model->input_node[0],  &src}};           // create input MatMap object
    mage::MatMap output = {{model->output_node[0], &dst}};           // create output MatMap object

    ALOGD("execute forward inference: src IsValid %d IsContinuous %d,  dst IsValid %d IsContinuous %d",
          src.IsValid(),     src.IsContinuous(), dst.IsValid(),     dst.IsContinuous());

    if (model->executor->Forward(input, output) != mage::Status::OK)    // execute forward inference
    {
        ALOGD("failed to execute forward inference: \n\t%s", model->ctx->GetLogger()->GetErrorString().c_str());
        return;
    }
    // validate result
    {
        if (!dst.IsValid())                                           // validate mat
        {
            ALOGD("invalid mat %d", 0);
            return;
        }
        for (MI_S32 i = 0; i < dst.GetSizes().m_width; i++) {
            MI_F32 p = dst.Ptr<MI_F32>(0)[i];
//            ALOGD("\tValidated result %f", p);
        }
    }
};
MAGE_EXPORTS
void mirecord_api_deinit(void *_me_ptr){
    auto model = (ModelInfo*) _me_ptr;

//    mage::

};
