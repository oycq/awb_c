// c/awb_read_config.c
#include "awb_read_config.h"
#include "cJSON.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// 内部静态配置与状态.
static awb_config_t g_cfg;
static int g_cfg_state = -1;

// 读取整个文件到内存. 返回 malloc 出来的 buffer, 调用者负责 free.
static char* read_entire_file(const char* path, size_t* out_size)
{
    FILE* f = fopen(path, "rb");
    if (!f) return NULL;

    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);

    if (sz <= 0) { fclose(f); return NULL; }

    char* buf = (char*)malloc((size_t)sz + 1);
    if (!buf) { fclose(f); return NULL; }

    fread(buf, 1, (size_t)sz, f);
    fclose(f);

    buf[sz] = '\0';
    if (out_size) *out_size = (size_t)sz;
    return buf;
}

// 从 object 里读取一个 float number.
static int get_num(const cJSON* obj, const char* key, float* out)
{
    cJSON* it = cJSON_GetObjectItemCaseSensitive((cJSON*)obj, key);
    if (!cJSON_IsNumber(it)) return 0;
    *out = (float)cJSON_GetNumberValue(it);
    return 1;
}

// 解析 3x3 ccm 数组, 以 row-major 输出 9 个 float.
static int parse_ccm_3x3(const cJSON* ccm, float out9[9])
{
    if (!cJSON_IsArray(ccm) || cJSON_GetArraySize(ccm) != 3) return 0;
    for (int r = 0; r < 3; r++)
    {
        cJSON* row = cJSON_GetArrayItem(ccm, r);
        if (!cJSON_IsArray(row) || cJSON_GetArraySize(row) != 3) return 0;
        for (int c = 0; c < 3; c++)
        {
            cJSON* v = cJSON_GetArrayItem(row, c);
            if (!cJSON_IsNumber(v)) return 0;
            out9[r * 3 + c] = (float)cJSON_GetNumberValue(v);
        }
    }
    return 1;
}

// 读取 calibration_results 下指定 label 的 ccm.
static int load_ref_ccm(const cJSON* root, const char* label, float out9[9])
{
    cJSON* calib = cJSON_GetObjectItemCaseSensitive((cJSON*)root, "calibration_results");
    if (!cJSON_IsObject(calib)) return 0;
    cJSON* lbl = cJSON_GetObjectItemCaseSensitive(calib, label);
    if (!cJSON_IsObject(lbl)) return 0;
    cJSON* ccm = cJSON_GetObjectItemCaseSensitive(lbl, "ccm");
    return parse_ccm_3x3(ccm, out9);
}

static void print_ccm9(const float ccm[9])
{
    printf("[awb]   %.6f %.6f %.6f\n", ccm[0], ccm[1], ccm[2]);
    printf("[awb]   %.6f %.6f %.6f\n", ccm[3], ccm[4], ccm[5]);
    printf("[awb]   %.6f %.6f %.6f\n", ccm[6], ccm[7], ccm[8]);
}

static void print_config(const awb_config_t* cfg)
{
    printf("[awb] config:\n");
    printf("[awb]   upper: y = %.6f/x + %.6f\n", cfg->upper_a, cfg->upper_b);
    printf("[awb]   lower: y = %.6f/x + %.6f\n", cfg->lower_a, cfg->lower_b);
    printf("[awb]   temp : T = %.6f/x + %.6f\n", cfg->temp_a, cfg->temp_b);
    printf("[awb]   rg   : min=%.6f max=%.6f\n", cfg->x_min, cfg->x_max);
    printf("[awb]   refs:\n");
    for (int i = 0; i < 4; i++)
    {
        printf("[awb]     ref[%d] T=%.1fK\n", i, cfg->ref_temps[i]);
        print_ccm9(cfg->ref_ccm[i]);
    }
}

// 读取 awb.json 到全局配置. 成功时打印配置.
int awb_read_config_json(const char* json_path)
{
    if (!json_path) return -1;

    g_cfg_state = -1;

    memset(&g_cfg, 0, sizeof(g_cfg));
    g_cfg.ref_temps[0] = 2300.0f;
    g_cfg.ref_temps[1] = 2856.0f;
    g_cfg.ref_temps[2] = 6500.0f;
    g_cfg.ref_temps[3] = 7500.0f;

    size_t sz = 0;
    char* text = read_entire_file(json_path, &sz);
    if (!text)
    {
        printf("[awb] read config failed: %s\n", json_path);
        return -1;
    }

    cJSON* root = cJSON_ParseWithLength(text, sz);
    free(text);
    if (!root)
    {
        printf("[awb] read config failed: %s\n", json_path);
        return -1;
    }

    int ok = 1;
    cJSON* planck_y_max = cJSON_GetObjectItemCaseSensitive(root, "planck_y_max");
    cJSON* planck_y_min = cJSON_GetObjectItemCaseSensitive(root, "planck_y_min");
    cJSON* temp_fit     = cJSON_GetObjectItemCaseSensitive(root, "temp_fit");
    cJSON* rg_limits    = cJSON_GetObjectItemCaseSensitive(root, "rg_limits");

    ok = ok && get_num(planck_y_max, "a", &g_cfg.upper_a);
    ok = ok && get_num(planck_y_max, "b", &g_cfg.upper_b);
    ok = ok && get_num(planck_y_min, "a", &g_cfg.lower_a);
    ok = ok && get_num(planck_y_min, "b", &g_cfg.lower_b);
    ok = ok && get_num(temp_fit,     "a", &g_cfg.temp_a);
    ok = ok && get_num(temp_fit,     "b", &g_cfg.temp_b);
    ok = ok && get_num(rg_limits,    "min", &g_cfg.x_min);
    ok = ok && get_num(rg_limits,    "max", &g_cfg.x_max);

    ok = ok && load_ref_ccm(root, "HZ", g_cfg.ref_ccm[0]);
    ok = ok && load_ref_ccm(root, "A",  g_cfg.ref_ccm[1]);
    ok = ok && load_ref_ccm(root, "D65",g_cfg.ref_ccm[2]);
    ok = ok && load_ref_ccm(root, "D75",g_cfg.ref_ccm[3]);

    cJSON_Delete(root);
    if (!ok)
    {
        printf("[awb] read config failed: %s\n", json_path);
        return -1;
    }

    g_cfg_state = 1;
    print_config(&g_cfg);
    return 0;
}

int get_awb_config(const awb_config_t** out_cfg)
{
    if (g_cfg_state != 1)
    {
        return -1;
    }

    if (out_cfg != NULL)
    {
        *out_cfg = &g_cfg;
    }

    return 0;
}


