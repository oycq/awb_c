import cv2
import numpy as np

import lsc
import awb_c
from awb_c import awb_analysis

# import awb
# from awb import awb_analysis

def gamma22(img01):
    # 简单gamma校正, 输入float范围[0,1]
    img01 = np.clip(img01, 0.0, 1.0)
    img01 = img01 ** (1.0 / 2.2)
    return (img01 * 255.0 + 0.5).clip(0, 255).astype(np.uint8)


def main():
    # 1) 读取raw bayer png(单通道)
    raw = cv2.imread("input.png", cv2.IMREAD_UNCHANGED)

    # 2) 转成uint16域(0..65535)
    raw = raw.astype(np.uint16)

    # 3) 黑电平校正(9 * 256 = 2304)
    black = 9 * 256
    raw = np.clip(raw.astype(np.int32) - black, 0, 65535).astype(np.uint16)

    # 4) demosaic, bayer转线性bgr
    bgr_u16 = cv2.cvtColor(raw, cv2.COLOR_BayerBGGR2BGR_EA)
    bgr = bgr_u16.astype(np.float32) / 65535.0

    # 5) LSC, 镜头阴影校正
    bgr = lsc.apply_lsc(bgr)
    bgr = np.clip(bgr, 0.0, 1.0)

    # 6) AWB增益 + CCM颜色校正矩阵 + 色温
    k_b, k_g, k_r, ccm, cct = awb_analysis(bgr)
    print("gains: k_b =", float(k_b), "k_g =", float(k_g), "k_r =", float(k_r))
    print("cct:", float(cct), "K")
    print("ccm:")
    for row in ccm:
        print([float(x) for x in row])

    bgr[:, :, 0] *= k_b
    bgr[:, :, 2] *= k_r
    bgr = np.clip(bgr, 0.0, 1.0)

    # 7) 在rgb空间应用CCM, 再转回bgr
    rgb = bgr[..., ::-1]
    h, w = rgb.shape[:2]
    rgb = (rgb.reshape(-1, 3) @ ccm.T).reshape(h, w, 3)
    rgb = np.clip(rgb, 0.0, 1.0)
    out = gamma22(rgb[..., ::-1])

    # 8) 显示预览和输出(都是uint8 bgr)
    preview = gamma22(bgr_u16.astype(np.float32) / 65535.0)
    cv2.imshow("output", out)
    cv2.waitKey(0)


if __name__ == "__main__":
    main()


