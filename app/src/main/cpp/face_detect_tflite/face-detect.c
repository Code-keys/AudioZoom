/* Copyright 2020 The TensorFlow Authors. All Rights Reserved.

Licensed under the Apache License, Version 2.0 (the "License");
you may not use this file except in compliance with the License.
You may obtain a copy of the License at

http://www.apache.org/licenses/LICENSE-2.0

Unless required by applicable law or agreed to in writing, software
distributed under the License is distributed on an "AS IS" BASIS,
WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
See the License for the specific language governing permissions and
limitations under the License.
==============================================================================*/
#define TAG "XCX JNI: "
#include "android/log.h"
#define ALOGD(fmt, ...) __android_log_print(ANDROID_LOG_DEBUG, TAG, fmt, __VA_ARGS__)

#include "tensorflow/lite/c/c_api.h"
#include "tensorflow/lite/c/c_api_experimental.h"
#include "tensorflow/lite/c/common.h"

// This file exists just to verify that the above header files above can build, link, and run as "C" code.

#ifdef __cplusplus
extern "C"
{
// #error "This file should be compiled as C code, not as C++."
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int CheckFailed(const char *expression, const char *filename,
                        int line_number)
{
    ALOGD("ERROR: CHECK failed: %s:%d: %s\n", filename, line_number, expression);
    return -1;
}

// We use an extra level of macro indirection here to ensure that the
// macro arguments get evaluated, so that in a call to CHECK(foo),
// the call to STRINGIZE(condition) in the definition of the CHECK
// macro results in the string "foo" rather than the string "condition".
#define STRINGIZE(expression) STRINGIZE2(expression)
#define STRINGIZE2(expression) #expression

#define CHECK(condition) \
((condition) ? 0     \
                : CheckFailed(STRINGIZE(condition), __FILE__, __LINE__))
#define ASSERT_EQ(expected, actual) CHECK((expected) == (actual))
#define ASSERT_NE(expected, actual) CHECK((expected) != (actual))
#define ASSERT_STREQ(expected, actual) \
ASSERT_EQ(0, strcmp((expected), (actual)))

void getTFVersion(void)
{
    const char *version = TfLiteVersion();
    ALOGD("Version = %s\n", version);
    CHECK(version[0] != '\0');
}

void reporter(void *user_data, const char *format, va_list args)
{
    ALOGD(format, args);
    return;
}

#include <math.h>
static int non_max_sup(const float *output, int samples, int strip, int ret[])
{
    ret[0] = 0;
    for (int i = 0; i < samples; i++)
    {
        const float *current = &output[strip * i];
        if (current[4] > 0.25)
        {
            ret[ ++ret[0] ] = i;
        }
    }
    return 0;
}
static int softmax(const float *src, int len)
{
    float dst[len];
    float sum = -0.;
    float max_vaule = -0.;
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
    if (max_vaule > 0.75)
        return max_id;
    else
        return -1;
}

void *YOLOv5PipeLineInit(const char *model_path)
{
    ALOGD("YOLOv5PipeLineInit  TfLiteVersion    %s",  TfLiteVersion());

    TfLiteModel *model = TfLiteModelCreateFromFile(model_path);
    ALOGD("TestSmokeTest model_path -> %p", model);
    if (model == NULL)
        return NULL;

    TfLiteInterpreterOptions *options = TfLiteInterpreterOptionsCreate();
    ALOGD("TestSmokeTest options  %p -> %p", model, options);
    if (options == NULL)
        return NULL;

    TfLiteInterpreterOptionsSetErrorReporter(options, reporter, NULL);
    TfLiteInterpreterOptionsSetNumThreads(options, 2);

    TfLiteInterpreter *interpreter = TfLiteInterpreterCreate(model, options);
    if (interpreter == NULL)
        return NULL;

    //  int input_dims[1] = {2};
    //  ASSERT_EQ(TfLiteInterpreterResizeInputTensor(interpreter, 0, input_dims, 1),  kTfLiteOk);
    //  ASSERT_EQ(TfLiteInterpreterAllocateTensors(interpreter),                      kTfLiteOk);

    const TfLiteTensor *input_tensor = TfLiteInterpreterGetInputTensor(interpreter, 0);
    ALOGD("TfLiteTensor input : %p, %d, %d， %d[%d, %d, %d, %d], %zu, %s",
            input_tensor, TfLiteInterpreterGetInputTensorCount(interpreter),
            TfLiteTensorType(input_tensor), TfLiteTensorNumDims(input_tensor),
            TfLiteTensorDim(input_tensor, 0), TfLiteTensorDim(input_tensor, 1),
            TfLiteTensorDim(input_tensor, 2), TfLiteTensorDim(input_tensor, 3),
            TfLiteTensorByteSize(input_tensor), TfLiteTensorName(input_tensor));

    const TfLiteTensor *output_tensor = TfLiteInterpreterGetOutputTensor(interpreter, 0);
    ALOGD("TfLiteTensor output: %p, %d,  %d， %d[%d, %d, %d], %zu, %s",
            output_tensor, TfLiteInterpreterGetOutputTensorCount(interpreter),
            TfLiteTensorType(output_tensor), TfLiteTensorNumDims(output_tensor),
            TfLiteTensorDim(output_tensor, 0), TfLiteTensorDim(output_tensor, 1), TfLiteTensorDim(output_tensor, 2),
            TfLiteTensorByteSize(output_tensor), TfLiteTensorName(output_tensor));

    // The options/model can be deleted immediately after interpreter creation.
    TfLiteInterpreterOptionsDelete(options);
    TfLiteModelDelete(model);

    return (void *)interpreter;
}

int YOLOv5PipeLineInfer(void *interpreter, float *data_in, int *infer_out)
{
    if (TfLiteInterpreterAllocateTensors(interpreter) != kTfLiteOk)
        return -4;
    if (TfLiteInterpreterGetInputTensorCount(interpreter) != 1)
        return -5;
    if (TfLiteInterpreterGetOutputTensorCount(interpreter) != 1)
        return -6;

    TfLiteTensor *input_tensor = TfLiteInterpreterGetInputTensor(interpreter, 0);
    ASSERT_NE(input_tensor, NULL);
    ASSERT_EQ(TfLiteTensorType(input_tensor), kTfLiteFloat32);
    ASSERT_EQ(TfLiteTensorNumDims(input_tensor), 4);
    ASSERT_STREQ(TfLiteTensorName(input_tensor), "input_1");

    const TfLiteTensor *output_tensor = TfLiteInterpreterGetOutputTensor(interpreter, 0);
    ASSERT_NE(output_tensor, NULL);
    ASSERT_EQ(TfLiteTensorType(output_tensor), kTfLiteFloat32);
    ASSERT_EQ(TfLiteTensorNumDims(output_tensor), 3);
    ASSERT_EQ(TfLiteTensorDim(output_tensor, 1), 6300);
    ASSERT_EQ(TfLiteTensorDim(output_tensor, 2), 85);
    ASSERT_EQ(TfLiteTensorByteSize(output_tensor), sizeof(float) * 6300 * 85);
    ASSERT_NE(TfLiteTensorData(output_tensor), NULL);
    ASSERT_STREQ(TfLiteTensorName(output_tensor), "Identity");

    TfLiteQuantizationParams input_params = TfLiteTensorQuantizationParams(input_tensor);
    ASSERT_EQ(input_params.scale, 0.f);
    ASSERT_EQ(input_params.zero_point, 0);

    TfLiteQuantizationParams output_params = TfLiteTensorQuantizationParams(output_tensor);
    ASSERT_EQ(output_params.scale, 0.f);
    ASSERT_EQ(output_params.zero_point, 0);


    if (data_in == NULL)
    {
        float data_in2[1 * 320 * 320 * 3] = {1.f, 3.f, 0.f};
        data_in = data_in2;
    }
    float output[6300 * 85];
    ASSERT_EQ(TfLiteTensorCopyFromBuffer(input_tensor, data_in, 320 * 320 * 3 * sizeof(float)), kTfLiteOk);

    ASSERT_EQ(TfLiteInterpreterInvoke(interpreter), kTfLiteOk);

    ASSERT_EQ(TfLiteTensorCopyToBuffer(output_tensor, output, 6300 * 85 * sizeof(float)), kTfLiteOk);

    int filtered[ 1 + 6300 * 85 ];
    non_max_sup(output, 6300, 85, filtered);

    int num_cls = 0;
    for (int i = 1; i <= filtered[0]; i++)
    {
        if (num_cls > 1000) break;
        float *current = &output[85 * filtered[i]];
        int clas = softmax(current + 5, 80);
        if (clas >= 0){
            num_cls++;
            if (infer_out != NULL) infer_out[num_cls] = clas;
        }
    }
    return num_cls;
}

void YOLOv5PipeLineDestory(void *interpreter)
{
    TfLiteInterpreterDelete(interpreter);
}
#ifdef __cplusplus
}
#endif