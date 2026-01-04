// c/main.c - DLL export layer.
// - Only exports awb_load_json and awb_compute.
// - awb_run will handle "config not ready" case.

#include <stdio.h>

#include "awb.h"
#include "awb_read_config.h"

#ifdef _WIN32
#define AWB_API __declspec(dllexport)
#else
#define AWB_API
#endif

// Load json config and print config in awb_read_config.c.
AWB_API int awb_load_json(const char* path)
{
    int rc = awb_read_config_json(path);
    if (rc != 0)
    {
        printf("[awb] awb_load_json failed: %s\n", path ? path : "(null)");
        return rc;
    }

    // Reset runtime state after loading config.
    awb_reset();
    return 0;
}

// Run awb.
AWB_API int awb_compute(const float* bggr4_32x32, awb_result_t* result)
{
    return awb_run(bggr4_32x32, result);
}


