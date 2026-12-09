//
// Created by mi on 2025/10/17.
//
typedef struct {
    float alpha;
    float prev_x;
    float prev_y;
} DCRemoveFilter;

static DCRemoveFilter dcr_filter;

void DCRemove_init(float alpha) {
    // 常用系数: alpha ≈ 0.995 (对应~10Hz截止频率@44.1kHz)
    const float alphaq = 0.995f;

    dcr_filter.alpha = alpha;
    dcr_filter.prev_x = 0.0f;
    dcr_filter.prev_y = 0.0f;
}
void DCRemove_reset(float alpha) { DCRemove_init(alpha); }

float DCRemove_process(float x) {
    float y = dcr_filter.alpha * dcr_filter.prev_y + dcr_filter.alpha * (x - dcr_filter.prev_x);
    dcr_filter.prev_x = x;
    dcr_filter.prev_y = y;
    return y;
}