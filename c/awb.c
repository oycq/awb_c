// c/awb.c - AWB 核心算法实现.
// 说明:
// - 配置由 awb_read_config.c 负责读取和缓存, 这里按需拿指针.
// - 每次计算前会检查配置是否已初始化.
// - 未初始化时输出默认值: k_b=1, k_g=1, k_r=1, 5000K, CCM=单位矩阵.
// - 输入是 32*32*4 的 BGGR 统计, 每个 cell: [B, Gb, Gr, R].
// - 计算逻辑与 awb.py 对齐: 白点筛选, 指数滑动平均, 色温拟合, CCM 插值.

#include "awb.h"

// -----------------------------
// Global config + running state
// -----------------------------
// 常量与 awb.py 保持一致.
static const float LUM_MIN_THROAT = 10.0f / 255.0f;
static const float LUM_MAX_THROAT = 220.0f / 255.0f;
static const float UPDATE_RATIO = 0.9995f;

// 运行状态. 每次 awb_run() 会更新它,
static float g_avg_rg = 0.54f;
static float g_avg_bg = 0.62f;

// 根据色温在 4 个参考点之间插值 CCM.
static void interpolate_ccm(const awb_config_t* cfg, float T, float out_ccm9[9])
{
    const float* temps = cfg->ref_temps;
    if (T < temps[0]) T = temps[0];
    if (T > temps[3]) T = temps[3];

    for (int i = 0; i < 3; i++)
    {
        if (temps[i] <= T && T <= temps[i + 1])
        {
            float w = (T - temps[i]) / (temps[i + 1] - temps[i]);
            for (int k = 0; k < 9; k++)
            {
                out_ccm9[k] = cfg->ref_ccm[i][k] * (1.0f - w) + cfg->ref_ccm[i + 1][k] * w;
            }
            return;
        }
    }

    // Fallback
    for (int k = 0; k < 9; k++) out_ccm9[k] = cfg->ref_ccm[3][k];
}

void awb_reset(void)
{
    g_avg_rg = 0.54f;
    g_avg_bg = 0.62f;
}

// 未初始化时的默认输出.
static void set_default_result(awb_result_t* result)
{
    result->k_r = 1.0f;
    result->k_g = 1.0f;
    result->k_b = 1.0f;
    result->cct = 5000.0f;

    result->ccm[0] = 1.0f; result->ccm[1] = 0.0f; result->ccm[2] = 0.0f;
    result->ccm[3] = 0.0f; result->ccm[4] = 1.0f; result->ccm[5] = 0.0f;
    result->ccm[6] = 0.0f; result->ccm[7] = 0.0f; result->ccm[8] = 1.0f;

    result->white_point_count = 0;
}

// 运行一次awb算法
// 输入: 32*32*4 BGGR stats(float32), 每个 cell 顺序为 [B, Gb, Gr, R].
// 输出: awb_result_t, 包含增益, 色温, CCM, 以及当前 rg/bg.
int awb_run(const float* bggr4_32x32, awb_result_t* result)
{
    if (!bggr4_32x32 || !result) return -11;

    // 配置未初始化时直接返回默认值.
    const awb_config_t* cfg = 0;
    if (get_awb_config(&cfg) != 0 || !cfg)
    {
        set_default_result(result);
        return 0;
    }

    int white_count = 0;
    for (int i = 0; i < 32; i++)
    {
        for (int j = 0; j < 32; j++)
        {
            const int idx = (i * 32 + j) * 4;
            float b = bggr4_32x32[idx + 0];
            float g1 = bggr4_32x32[idx + 1];
            float g2 = bggr4_32x32[idx + 2];
            float r = bggr4_32x32[idx + 3];
            float g = 0.5f * (g1 + g2);

            // 过滤过曝和欠曝像素.
            float max_val = b;
            if (g > max_val) max_val = g;
            if (r > max_val) max_val = r;
            float avg_val = (b + g + r) / 3.0f;
            if (!(max_val < LUM_MAX_THROAT && avg_val > LUM_MIN_THROAT)) continue;
            if (g == 0.0f) continue;

            // 计算 rg, bg.
            float rg = r / g;
            float bg = b / g;

            // 白点区域约束: x_min <= rg <= x_max.
            if (!(cfg->x_min <= rg && rg <= cfg->x_max)) continue;

            // 白点区域约束: y_min(rg) <= bg <= y_max(rg), 且 y = a/x + b.
            float y_max_val = cfg->upper_a / rg + cfg->upper_b;
            float y_min_val = cfg->lower_a / rg + cfg->lower_b;
            if (!(y_min_val <= bg && bg <= y_max_val)) continue;

            // 指数滑动平均, 更稳定.
            g_avg_rg = g_avg_rg * UPDATE_RATIO + rg * (1.0f - UPDATE_RATIO);
            g_avg_bg = g_avg_bg * UPDATE_RATIO + bg * (1.0f - UPDATE_RATIO);
            white_count++;
        }
    }

    // 色温拟合, 然后 clamp 到参考区间.
    float T = cfg->temp_a / g_avg_rg + cfg->temp_b;
    if (T < cfg->ref_temps[0]) T = cfg->ref_temps[0];
    if (T > cfg->ref_temps[3]) T = cfg->ref_temps[3];

    float ccm9[9];
    interpolate_ccm(cfg, T, ccm9);

    // k_b, k_r 是 B/G, R/G 的倒数, 对应到主流程里对 B/R 乘增益.
    result->k_g = 1.0f;
    result->k_b = 1.0f / g_avg_bg;
    result->k_r = 1.0f / g_avg_rg;
    result->cct = (float)T;
    result->white_point_count = white_count;
    for (int k = 0; k < 9; k++) result->ccm[k] = (float)ccm9[k];

    return 0;
}


