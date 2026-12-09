//
// Created by mi on 2024/1/29.
//

#ifndef SCENE_SELECTOR_NCNN_WRAPPER_H
#define SCENE_SELECTOR_NCNN_WRAPPER_H

bool init_ncnn(const char *param, const char *bin);

int float_infer_ncnn(float *data1, const int *out_shape);

#endif //SCENE_SELECTOR_NCNN_WRAPPER_H
