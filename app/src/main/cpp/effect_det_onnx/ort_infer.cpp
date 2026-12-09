//
// Created by mi on 2026/2/7.
//
#include <vector>
#include <string>
#include <time.h>
#include <assert.h>
#include "onnxruntime/onnxruntime_cxx_api.h"

#define DEBUG

using namespace std;

class OnnxInfer{
public:
    OnnxInfer(const char *model_path,
              const char *input_node_name,
              const char *output_node_name,
              const std::vector<int64_t>& input_node_dims,
              const std::vector<int64_t>& output_node_dims)
            : input_node_dims(input_node_dims), output_node_dims(output_node_dims) {
        Ort::Env env(ORT_LOGGING_LEVEL_WARNING, "test");
        printf("[XCX] RTD Info %s\n", Ort::GetVersionString().c_str());

        Ort::SessionOptions session_options;
        session_options.AddConfigEntry("session.load_model_format", "ORT");
        session_options.SetIntraOpNumThreads(-1);
        session_options.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_EXTENDED);

        session_hdr = new Ort::Session(env, model_path, session_options);

        input_node_names.push_back(input_node_name);
        output_node_names.push_back(output_node_name);

        assert(1 == session_hdr->GetInputCount());
        assert(1 == session_hdr->GetOutputCount());
        printf("[XCX] RTD Prepare ...\n");
    }

    ~OnnxInfer() {
    }

    void run(vector<float> &input_tensor_values, vector<float> &output_tensor_values){
        // create input tensor object from data values
        int input_tensor_size = 1, output_tensor_size = 1;
        for(auto dim : input_node_dims) input_tensor_size *= dim;
        for(auto dim : output_node_dims) output_tensor_size *= dim;

#ifdef DEBUG
        int times = 1000;
        struct timespec start, end;
        clock_gettime(CLOCK_MONOTONIC, &start);
        while(times--){
#endif

            auto memory_info = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
            Ort::Value input_tensor = Ort::Value::CreateTensor<float>(memory_info,  input_tensor_values.data(), input_tensor_size,
                                                                      input_node_dims.data(), input_node_dims.size());
            assert(input_tensor.IsTensor());

            vector<Ort::Value> ort_inputs;
            ort_inputs.push_back(std::move(input_tensor));

            auto output_tensors = session_hdr->Run(Ort::RunOptions{nullptr},
                                                   input_node_names.data(),
                                                   ort_inputs.data(), ort_inputs.size(),
                                                   output_node_names.data(), output_node_names.size());

            // Get pointer to output tensor float values
            float *floatarr = output_tensors[0].GetTensorMutableData<float>();

            for(int i=0; i<output_tensor_size; i++) output_tensor_values.push_back(floatarr[i]);

#ifdef DEBUG
        }
        clock_gettime(CLOCK_MONOTONIC, &end);
        long long duration = (end.tv_sec - start.tv_sec) * 1000000LL + (end.tv_nsec - start.tv_nsec) / 1000;

        printf("[XCX] RTD %lld Done!\n", duration);
#endif
    };

private:

    vector<const char *> input_node_names = {"images"};
    vector<const char *> output_node_names = {"output0"};
    vector<int64_t> input_node_dims /*{1, 1, 48, 64}*/;
    vector<int64_t> output_node_dims /*{4}*/;

    Ort::Session* session_hdr;
};


int main(int argc, char *argv[])
{
    OnnxInfer onnx_infer("data/data/model.ort", "images", "output0", {1, 1, 48, 64}, {4});

    std::vector<float> input_tensor_values( 48 * 64);
    std::vector<float> output_tensor_values;
    for (unsigned int i = 0; i < 48 * 64; i++)
        input_tensor_values[i] = (float)i / (48 * 64 + 1);

    onnx_infer.run(input_tensor_values, output_tensor_values);

    return 0;
}