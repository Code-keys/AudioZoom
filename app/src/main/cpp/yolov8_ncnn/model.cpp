// Created by Mi on 2023/6/7.
// https://xiaomi.f.mioffice.cn/docx/doxk46JgfsYAjaN7Tg8thQoYDrg

//  comparation:
//      pytorch:  [-1.8085088 ,  5.784003  ,  0.19130257,  0.49609703]] 全流程
//      ncnn:     [-1.804688  5.796875  0.179688  0.508789]     feature+ncnn
//      pipeline: [-1.801758  5.796875  0.181030  0.502441]     pcm    +ncnn
//      SNPE:     [-1.808509  5.783999  0.191303  0.496097]     feature+snpe

#include <stdio.h>
#include "ncnn/net.h"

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

ncnn::Mat float_infer(void *img, int w, int h, int c)
{
    int status = 0;
    ncnn::Mat out;
    ncnn::Mat feature = ncnn::Mat(w, h, c, (void *)img, 4u /* 2 = float16 */);

    static ncnn::Net *yolo;
    static int inited = 0;
    if (!inited)
    {
        yolo = new ncnn::Net();
        yolo->opt.num_threads = 1; // You need to compile with libgomp for multi thread support
        yolo->opt.use_winograd_convolution = true;
        yolo->opt.use_sgemm_convolution = true;
        yolo->opt.use_fp16_packed = true;
        yolo->opt.use_fp16_storage = true;
        yolo->opt.use_fp16_arithmetic = true;
        yolo->opt.use_packing_layout = true;
        yolo->opt.use_shader_pack8 = false;
        yolo->opt.use_image_storage = false;

        FILE *p = fopen("/data/local/8-best.onnx.param", "rb");
        FILE *pb = fopen("/data/local/8-best.onnx.bin", "rb");
        if (p != NULL)
        {
            fclose(p);
            status += yolo->load_param("/data/local/8-best.onnx.param");
//            ALOGD("FILE *p = fopen(/data/local/8-best.onnx.param) done...");
        }
        if (pb != NULL)
        {
            fclose(pb);
            status += yolo->load_model("/data/local/8-best.onnx.bin");
//            ALOGD("FILE *p = fopen(/data/local/8-best.onnx.bin) done...");
        }
//        ALOGD(" yolo->load done...");

        if (status != 0)
        {
//            ALOGD(" yolo->load error ");
            return out;
        }
//        else
//        {
//            ALOGD(" yolo->load done...");
//        }
        inited = 1;
    }
    ncnn::Extractor ex = yolo->create_extractor();

//    ALOGD("speed test enter...");
    int classid = -1;
    for (int i = 0; i < 1; i++)
    {
        ex.input("images", feature);
        ex.extract("output0", out);
        classid = softmax(out.row(0), 4);
    }
//    ALOGD("speed test done classid = %d ...", classid);
    return out;
};

int float_infer_ncnn(float *data1, const int *out_shape)
{
    // int out_shape[3] = {256, 24, 1};
    int id;
    for (int ij = 0; ij < 1; ij++)
    {
        ncnn::Mat out = float_infer((void *)data1, out_shape[0], out_shape[1], out_shape[2]);
//        ALOGD("\tout info: h %d w %d c %d d %d", out.h, out.w, out.c, out.d);
        const float *row = out.row(0);
//        ALOGD("\tout.row(0): %f  %f  %f  %f", out.row(0)[0], out.row(0)[1], out.row(0)[2], out.row(0)[3]);
        id = softmax(out.row(0), 4);
//        ALOGD("\tout-infer: cls( %d )", id);
    }
    return id;
}

std::string float_infer_demo()
{

    char temp[1024] = {'\0'};
    std::string hello;

    // 打开文件
    FILE *fp;
    fp = fopen("/data/local/ncnn_input.bin", "rb");
    if (fp == NULL)
    {
        printf("Error opening file\n");
        exit(1);
    }
    float data1[256 * 24] = {0};
    fread(data1, sizeof(float), 256 * 24, fp);
    fclose(fp);

    int out_shape[3] = {256, 24, 1};

    for (int ij = 0; ij < 1; ij++)
    {
        ncnn::Mat out = float_infer((void *)data1, out_shape[0], out_shape[1], out_shape[2]);
//        ALOGD("out info: h %d w %d c %d d %d", out.h, out.w, out.c, out.d);
        const float *row = out.row(0);
        int id = softmax(out.row(0), 4);
        sprintf(temp, "out info: %f %f %f %f class-id: %d\n", out.row(0)[0], out.row(0)[1],
                out.row(0)[2], out.row(0)[3], id);
    }
    hello += temp;
    return hello;
}