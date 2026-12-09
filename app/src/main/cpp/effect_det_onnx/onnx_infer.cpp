//
// Created by mi on 2026/2/7.
//
#define LOGE printf

#include <vector>
#include <string>
#include <fstream>
#include <iostream>
#include <cmath>
#include <assert.h>
#include <algorithm>

#include <onnxruntime/onnxruntime_cxx_api.h>

using namespace std;

std::vector<float> RunModel(const std::string& modelPath, const float* main_data_in, int main_data_sz)
{
    LOGE("RunModel Enter: %s %p %d \n", modelPath.c_str(), main_data_in, main_data_sz);

    Ort::Env env(ORT_LOGGING_LEVEL_WARNING, "test");

    Ort::SessionOptions session_options;

    session_options.SetIntraOpNumThreads(1);

    Ort::Session session(env, modelPath.c_str(), session_options);

    Ort::MemoryInfo cpuMem = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);

    size_t num_input_nodes = session.GetInputCount();

    size_t num_output_nodes = session.GetOutputCount();

    LOGE("Input count: %zu, output count: %zu\n", num_input_nodes, num_output_nodes);

    const char* input_names[]  = {"input"};
    const char* output_names[] = {"output", "r_cache"};

    int64_t input_shape[] = {1, 10, 32};
    Ort::Value input_values = Ort::Value::CreateTensor (
            (const OrtMemoryInfo*) &cpuMem, (void*) main_data_in, main_data_sz, input_shape, 3, ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT
    );

    // int64_t cache_shape[] = {1, 256, 105};
    {
        // static float* cache_buffer = new float[  1*256*105 ];
        // for (int i = 0; i < 1*256*105; i++) cache_buffer[i] = 0.0f;

        // input_values[1] = Ort::Value::CreateTensor (
        //             (const OrtMemoryInfo*) &cpuMem, (void*) cache_buffer, sizeof(float) * 256*105, cache_shape, 3, ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT
        // );
    }


    auto output_tensors = session.Run(Ort::RunOptions{nullptr},
                                      input_names, &input_values, 1,
                                      output_names, /**/ num_output_nodes);

    std::vector<int64_t> output_shape = {1, 2, 10};

    for (size_t i = 0; i < num_output_nodes; ++i)
    {
        Ort::TensorTypeAndShapeInfo info = output_tensors[i].GetTensorTypeAndShapeInfo();
        std::cout << "Output " << i << " name: " << output_names[i] << std::endl;
        std::cout << "Output " << i << " shape: ";
        // for (size_t j = 0; j < info.GetDimensionsCount(); ++j) {
        //     std::cout << info.Dims(j) << " ";
        // }
        std::cout << std::endl;
    }
    std::vector<float> output_data( output_tensors[0].GetTensorData<float>(),
                                    output_tensors[0].GetTensorData<float>() + \
                                    output_tensors[0].GetTensorTypeAndShapeInfo().GetElementCount());

    for (int id = 0; id < output_data.size(); id++){
        printf("%f ", output_data[id]);
        if (id  % 2 == 1)  printf("\n");
    }

    return output_data;
}

extern "C"
{
    int wav2signals(const char* wav_name, float* buffer, int *sr)
    {
        assert( 1 == 2);
        return -1;
    };

    int framing_pad(float *src, float *dst, int T, int n_fft, int n_stride)
    {
        assert( 1 == 2);
        return 0;
    };
}

int main_onnx(int argc, char *argv[])
{
    // assert (argc == 3);

    const char* ONNX_MODEL = "../avg_10.onnx"; //argv[1]; // ../avg_10.onnx

    const char* WAV_PATH = "../audio_optim--20__th--48000_2_4.wav_added_307244.wav"; //argv[2]; //

    float * signal = new float[ 4800 ];

    int sr = -1;

    LOGE("wav2signals enter %d\n", 0);

    int sz = wav2signals(WAV_PATH, signal, &sr); // assert( sr == 16000);

    LOGE("wav2signals exit %d %d \n\n", sz, sr );

    int n_fft = 2 * sr / 1000;

    int n_stride = 1 * sr / 1000;

    int n_feat = 1 + (sz - n_fft) / n_stride;

    float* framing = (float*) malloc( 4 * n_fft * n_feat);

    LOGE("cfg exit %d  %d X %d\n", n_stride, n_fft, n_feat);

    LOGE("framing_pad enter %p\n", signal);

    sz = framing_pad(signal, framing, n_feat, n_fft, n_stride);

    LOGE("framing_pad exit %d\n\n", sz );

    LOGE("framing_flat CREAT %d\n\n", sz );

    float* framing_flat = new float[ 10 * 32 ];

    for (int i = 0; i < 10 * 32; i++) framing_flat[i] = 1.0f;

    auto en_outputs = RunModel("../avg_10.onnx", framing_flat, sizeof(float) * 10 * 32);

    // printf();

    return 0;
}

int demo()
{
    std::string onnx_model_encoder_path = "/system_ext/etc/math_encoder_0.onnx";
    std::string onnx_model_decoder_path = "/system_ext/etc/math_decoder_0.onnx";
    std::vector<float> input_data_flat;
    std::ifstream infile("/system_ext/etc/image_data.txt");
    float value;
    while (infile >> value) {
        input_data_flat.push_back(value);
    }
    std::vector<float> input_data = input_data_flat; // Adjust shape as needed，虽然这里没有reshape
    // auto encoder_outputs = RunModel(onnx_model_encoder_path, input_data.data());
    // LOGE("encoder_input.name = %s", encoder_outputs.name);
    // todo decoder
    // Assuming the model outputs a vector of floats and we are interested in the <BOS> token
    /**
    float y_value = encoder_outputs[22]; // <BOS> token index 22
    if (y_value >= 0.75) {
        std::cout << "BOS token detected" << std::endl;
        // Set up decoder inputs
        // Assuming the decoder inputs are the same as the encoder outputs for simplicity
        decoder_outputs = RunModel(onnx_model_decoder_path, encoder_outputs);
    }
    // Print decoder outputs
    std::cout << "Decoder outputs:" << std::endl;
    for (const auto& output : decoder_outputs) {
        std::cout << output << " ";
    }
    std::cout << std::endl;
    */
    return 0;
}
