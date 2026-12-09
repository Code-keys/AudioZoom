//
// Created by mi on 2026/2/7.
//
#include "utils.h"

#include <vector>
#include <string>
#include <fstream>
#include <iostream>
#include <cmath>
#include <assert.h>
#include <algorithm>

#include <onnxruntime/onnxruntime_cxx_api.h>
#include "onnx_api.h"

using namespace std;

static Ort::Session* sess = nullptr;

int softmax(const float *src, int len)
{
    float dst[len];
    float sum = -0., max_vaule;
    int max_id = -1;
    for (int i = 0; i < len; i++)
    {

        dst[i] = exp(src[i]);
        sum += dst[i];
    }
    for (int i = 0; i < len; i++)
    {
        dst[i] /= sum;
        if (dst[i] > max_vaule)
        {
            max_id = i;
            max_vaule = dst[i];
        }
    }
    return max_id;
}

    void  effect_det_deinit()
    {
        if (sess) free( sess );
    };

    void* effect_det_init(const char* onnx_model)
    {
        Ort::Env env(ORT_LOGGING_LEVEL_WARNING, "ONNX_RUNTIME");
        Ort::SessionOptions session_options;
        session_options.SetIntraOpNumThreads(1);
        sess = new Ort::Session(env,onnx_model, session_options);
        ALOGD("effect_det_init Enter: %s   %p", onnx_model, sess);
        return sess;
    };

    int   effect_det_infer(const void* hdr, const uint8_t * feat, int sz_flatten_int8)
    {
        Ort::Session & session = *(Ort::Session*)hdr;

        Ort::MemoryInfo cpuMem = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);

        size_t num_input_nodes = session.GetInputCount();

        size_t num_output_nodes = session.GetOutputCount();

        ALOGD("effect_det_infer Input count: %zu, output count: %zu\n", num_input_nodes, num_output_nodes);

        const char *input_names[]  = {"input"}, *output_names[] = {"output"};

        int64_t input_shape[] = {1, 1199, 120};
        Ort::Value input_values = Ort::Value::CreateTensor (
                (const OrtMemoryInfo*) &cpuMem, (void*) feat,
                sz_flatten_int8, input_shape,
                3, ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT
        );

        auto output_tensors = session.Run(Ort::RunOptions{nullptr},
                                          input_names, &input_values, 1,
                                          output_names, /**/ num_output_nodes);

        std::vector<int64_t> output_shape = { 1, 5 };

        for (size_t i = 0; i < num_output_nodes; ++i)
        {
            Ort::TensorTypeAndShapeInfo info = output_tensors[i].GetTensorTypeAndShapeInfo();
            std::cout << "Output " << i << " name: " << output_names[i] << std::endl;
            std::cout << "Output " << i << " shape: ";
            std::cout << std::endl;

            std::vector<float> output_data( output_tensors[ i ].GetTensorData<float>(),
                    output_tensors[ i ].GetTensorData<float>() + info.GetElementCount());

            for (int id = 0; id < output_data.size(); id++)         ALOGD("%f ", output_data[id]);

            return softmax(output_data.data(), output_data.size());
        }
    };