// c/awb.h
#ifndef AWB_H_
#define AWB_H_

#include "awb_read_config.h"

typedef struct awb_result_t {
    float k_r;
    float k_g;
    float k_b;
    float cct; // Kelvin
    float ccm[9]; // row-major 3x3
    int white_point_count;
} awb_result_t;

// 重置内部运行状态. 一般在加载新配置后调用一次.
void awb_reset(void);

// 运行一次 AWB.
// - 输入: 32*32*4 BGGR stats(float32), 每个 cell 顺序为 [B, Gb, Gr, R].
// - 输出: result, 包含增益, 色温, CCM.
int awb_run(const float* bggr4_32x32, awb_result_t* result);

#endif // AWB_H_


