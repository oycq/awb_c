#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
awb_c.py

用 ctypes 调用 awb_c.dll, 实现与 awb.py 相同的 awb_analysis 接口:
    k_b, k_r, ccm = awb_analysis(bgr_float_img)

约束: 只用 Python/系统自带能力(ctypes/subprocess/pathlib), 不依赖第三方包.
"""

from __future__ import annotations

import ctypes
import os
import subprocess
import shutil
from pathlib import Path
from typing import Tuple

# "宏定义": 默认开启, 每次运行都删除编译产物并重新编译.
FORCE_REBUILD_EVERY_RUN = True


class _AwbResult(ctypes.Structure):
    _fields_ = [
        ("k_r", ctypes.c_float),
        ("k_g", ctypes.c_float),
        ("k_b", ctypes.c_float),
        ("cct", ctypes.c_float),
        ("ccm", ctypes.c_float * 9),
        ("white_point_count", ctypes.c_int32),
    ]


_dll = None
_fallback_warned = False


def _run(cmd: list[str], cwd: Path) -> int:
    p = subprocess.run(
        cmd,
        cwd=str(cwd),
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
        shell=False,
    )
    if p.returncode != 0:
        raise RuntimeError("命令失败:\n" + " ".join(cmd) + "\n\n输出:\n" + p.stdout)
    return p.returncode


def _find_built_dll(proj_dir: Path) -> Path | None:
    # 常见的 CMake/MSVC 输出位置
    candidates = [
        proj_dir / "c" / "Release" / "awb_c.dll",
        proj_dir / "c" / "Debug" / "awb_c.dll",
        proj_dir / "c" / "build" / "Release" / "awb_c.dll",
        proj_dir / "c" / "build" / "Debug" / "awb_c.dll",
    ]
    for p in candidates:
        if p.exists():
            return p
    return None


def _find_vcvars64() -> Path | None:
    """
    在常见 VS 安装目录下查找 vcvars64.bat.
    不依赖 PATH 里有 cl.exe, 适配普通 PowerShell.
    """
    roots: list[Path] = []
    pf = os.environ.get("ProgramFiles")
    pfx86 = os.environ.get("ProgramFiles(x86)")
    if pf:
        roots.append(Path(pf) / "Microsoft Visual Studio")
    if pfx86:
        roots.append(Path(pfx86) / "Microsoft Visual Studio")

    years = ["2022", "2019", "2017"]

    # 先走常见固定路径
    editions = ["BuildTools", "Community", "Professional", "Enterprise", "Preview"]
    for root in roots:
        for year in years:
            for ed in editions:
                p = root / year / ed / "VC" / "Auxiliary" / "Build" / "vcvars64.bat"
                if p.exists():
                    return p

    # 再用通配符兜底(只扫到 year/*/VC/Auxiliary/Build, 不做全盘递归)
    for root in roots:
        for year in years:
            base = root / year
            if not base.exists():
                continue
            for p in base.glob("*/VC/Auxiliary/Build/vcvars64.bat"):
                if p.exists():
                    return p
    return None


def _try_build_with_vcvars(proj_dir: Path, sources: list[Path], include_dir: Path, dll_name: str) -> Path | None:
    vcvars = _find_vcvars64()
    if not vcvars:
        return None

    dll_path = proj_dir / dll_name
    # 用 cmd /c "call vcvars64.bat && cl ..."
    cl_cmd = [
        "cl",
        "/nologo",
        "/O2",
        "/LD",
        "/I",
        str(include_dir),
        *[str(s) for s in sources],
        f"/Fe:{dll_path.name}",
    ]
    full = f"\"{vcvars}\" && " + " ".join(cl_cmd)
    _run(["cmd.exe", "/d", "/s", "/c", full], cwd=proj_dir)
    return dll_path if dll_path.exists() else None


def _try_build_dll(proj_dir: Path) -> Path:
    """
    尝试用系统已有编译器构建 awb_c.dll：
    - 优先 cl.exe（MSVC）
    - 其次 gcc（MinGW）
    """
    dll_path = proj_dir / "awb_c.dll"
    main_path = proj_dir / "c" / "main.c"
    awb_path = proj_dir / "c" / "awb.c"
    cfg_path = proj_dir / "c" / "awb_read_config.c"
    cjson_path = proj_dir / "c" / "cJSON.c"
    cmake_lists = proj_dir / "c" / "CMakeLists.txt"
    if not FORCE_REBUILD_EVERY_RUN:
        found = _find_built_dll(proj_dir)
        if found:
            return found
    if not main_path.exists():
        raise FileNotFoundError(str(main_path))
    if not awb_path.exists():
        raise FileNotFoundError(str(awb_path))
    if not cfg_path.exists():
        raise FileNotFoundError(str(cfg_path))
    if not cjson_path.exists():
        raise FileNotFoundError(str(cjson_path))

    # 0) 优先走 CMake, 让 VS/生成器自己管理编译环境
    try:
        if FORCE_REBUILD_EVERY_RUN:
            # 删除中间目录和产物目录, 保证每次都全量重来.
            shutil.rmtree(proj_dir / "c" / "build", ignore_errors=True)
            shutil.rmtree(proj_dir / "c" / "Release", ignore_errors=True)
            shutil.rmtree(proj_dir / "c" / "Debug", ignore_errors=True)

        subprocess.run(["cmake", "--version"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=True, shell=False)
        if cmake_lists.exists():
            build_dir = proj_dir / "c" / "build"
            build_dir.mkdir(parents=True, exist_ok=True)

            # 生成工程
            _run(["cmake", "-S", str(proj_dir / "c"), "-B", str(build_dir)], cwd=proj_dir)

            # 编译. Windows 多配置生成器需要 --config Release
            _run(["cmake", "--build", str(build_dir), "--config", "Release"], cwd=proj_dir)
            found2 = _find_built_dll(proj_dir)
            if found2:
                return found2
    except Exception:
        pass

    sources = [main_path, awb_path, cfg_path, cjson_path]
    include_dir = proj_dir / "c"

    # 1) MSVC cl
    try:
        subprocess.run(["where", "cl"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=True, shell=False)
        # /Fe:xxx 在 cl 里是输出名；/LD 生成 dll
        _run(
            [
                "cl",
                "/nologo",
                "/O2",
                "/LD",
                "/I",
                str(include_dir),
                *[str(s) for s in sources],
                f"/Fe:{dll_path.name}",
            ],
            cwd=proj_dir,
        )
        found3 = _find_built_dll(proj_dir)
        if found3:
            return found3
    except Exception:
        pass

    # 1.5) MSVC cl (通过 vcvars64.bat 自动配置环境)
    try:
        built = _try_build_with_vcvars(proj_dir, sources, include_dir, dll_path.name)
        found4 = _find_built_dll(proj_dir)
        if found4:
            return found4
    except Exception:
        pass

    # 2) MinGW gcc
    try:
        subprocess.run(["where", "gcc"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=True, shell=False)
        _run(
            [
                "gcc",
                "-O2",
                "-shared",
                "-I",
                str(include_dir),
                "-o",
                str(dll_path),
                *[str(s) for s in sources],
            ],
            cwd=proj_dir,
        )
        found5 = _find_built_dll(proj_dir)
        if found5:
            return found5
    except Exception:
        pass

    raise RuntimeError(
        "未找到可用的 C 编译器来生成 awb_c.dll。\n"
        "请安装 Visual Studio Build Tools(MSVC) 或 MinGW(gcc)，然后重试。"
    )


def _load() -> ctypes.CDLL:
    global _dll
    if _dll is not None:
        return _dll

    proj_dir = Path(__file__).resolve().parent
    dll_path = _find_built_dll(proj_dir) or (proj_dir / "awb_c.dll")
    if FORCE_REBUILD_EVERY_RUN:
        # 强制每次运行都重新编译, 避免结构体布局变化后误加载旧 dll.
        for p in [
            proj_dir / "c" / "Release" / "awb_c.dll",
            proj_dir / "c" / "Debug" / "awb_c.dll",
            proj_dir / "Release" / "awb_c.dll",
            proj_dir / "Debug" / "awb_c.dll",
            proj_dir / "awb_c.dll",
        ]:
            try:
                if p.exists():
                    p.unlink()
            except Exception:
                pass
        dll_path = _try_build_dll(proj_dir)
    elif not dll_path.exists():
        dll_path = _try_build_dll(proj_dir)

    # 确保依赖路径可找到（同目录）
    os.add_dll_directory(str(Path(dll_path).resolve().parent))
    dll = ctypes.CDLL(str(dll_path))

    dll.awb_load_json.argtypes = [ctypes.c_char_p]
    dll.awb_load_json.restype = ctypes.c_int
    dll.awb_compute.argtypes = [ctypes.POINTER(ctypes.c_float), ctypes.POINTER(_AwbResult)]
    dll.awb_compute.restype = ctypes.c_int

    json_path = proj_dir / "awb.json"
    rc = dll.awb_load_json(str(json_path).encode("utf-8"))
    if rc != 0:
        raise RuntimeError(f"awb_load_json 失败: rc={rc}, path={json_path}")

    _dll = dll
    return dll


def awb_analysis(img) -> Tuple[float, float, float, "object", float]:
    """
    参数：
        img: BGR float32 图像（任意尺寸），值域建议 [0,1]
    返回：
        k_b, k_r, ccm(3x3 numpy 数组)
    """
    # 延迟 import：main.py 里本来就依赖 numpy/cv2，这里保持兼容
    import numpy as np
    import cv2

    global _fallback_warned
    try:
        dll = _load()
    except Exception as e:
        # 如果本机没有可用的 C 编译器(无法生成 awb_c.dll), 先回退到纯 Python 版本.
        # 这样 main.py 仍然可跑通, 方便先验证效果.
        if not _fallback_warned:
            # 控制台编码可能不是 UTF-8, 这里用纯 ASCII 避免乱码.
            print("[awb_c] DLL build/load failed, fallback to awb.py. reason:", str(e))
            _fallback_warned = True
        import awb as _awb_py
        k_b, k_r, ccm = _awb_py.awb_analysis(img)
        return float(k_b), 1.0, float(k_r), ccm, 5000.0

    # 与 awb.py 保持一致：缩到 32x32
    bgr = cv2.resize(img, (32, 32)).astype(np.float32, copy=False)

    # C 侧接口要求 32*32*4 BGGR stats；这里用 BGR 近似生成:
    #   B = b, Gb = g, Gr = g, R = r
    bggr4 = np.empty((32, 32, 4), dtype=np.float32)
    bggr4[..., 0] = bgr[..., 0]
    bggr4[..., 1] = bgr[..., 1]
    bggr4[..., 2] = bgr[..., 1]
    bggr4[..., 3] = bgr[..., 2]
    bggr4 = np.ascontiguousarray(bggr4.reshape(-1))

    out = _AwbResult()
    ptr = bggr4.ctypes.data_as(ctypes.POINTER(ctypes.c_float))
    rc = dll.awb_compute(ptr, ctypes.byref(out))
    if rc != 0:
        raise RuntimeError(f"awb_compute 失败: rc={rc}")

    ccm = np.array(list(out.ccm), dtype=np.float32).reshape(3, 3)
    return float(out.k_b), float(out.k_g), float(out.k_r), ccm, float(out.cct)


__all__ = ["awb_analysis"]


