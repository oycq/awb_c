// c/awb_read_config.h
#ifndef AWB_READ_CONFIG_H_
#define AWB_READ_CONFIG_H_

typedef struct awb_config_t {
    // white-point envelope: y = a/x + b
    float upper_a, upper_b;
    float lower_a, lower_b;

    // cct fit: T = a/x + b, where x = rg
    float temp_a, temp_b;

    // rg range
    float x_min, x_max;

    // reference data: HZ, A, D65, D75
    float ref_temps[4];
    float ref_ccm[4][9]; // row-major 3x3 per ref
} awb_config_t;

// 获取 awb 配置.
// - 返回 1: 配置已成功加载, 并把内部配置指针写入 out_cfg(如果 out_cfg != NULL).
// - 返回 -1: 未初始化, out_cfg 不会被修改.
int get_awb_config(const awb_config_t** out_cfg);

// 读取 awb.json 并写入内部静态配置.
// 成功返回 1, 失败返回 -1. 成功时会打印配置内容.
int awb_read_config_json(const char* json_path);

#endif // AWB_READ_CONFIG_H_
