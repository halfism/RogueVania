# -*- coding: utf-8 -*-
"""RV 美术材质（全程无贴图）。

三个材质：
  M_RVFlat    纯色自发光（保留，作为 -rvflat 回退路径）
  M_RVShaded  纯色 + 顶边高光带 / 底边暗带 + 按世界 Y 的景深雾化
  M_RVGlow    加色混合的径向光晕

为什么不用法线做明暗：正交侧视相机只看得到方块的 -Y 面，所有可见像素法线相同
（连肢体绕 Y 转 pitch 都不改变它），法线着色在这个管线里恒等于常数。
所以体积感改成「按世界 Z 离方块顶/底面多少 uu」分档，带宽用世界 uu 恒定 ——
13uu 的手臂和 400uu 的地形拿到的是同一条高光带，不会随缩放变形。
也不用 UV：UV 带宽会随方块缩放变形，而且依赖引擎 Cube 的 UV 布局。

跑法：
  UnrealEditor-Cmd.exe <abs uproject> -run=pythonscript -script="<abs this>" \
     -nullrhi -nosplash -nop4 -stdout
"""
import unreal

MAT_DIR = "/Game/Materials"
mel = unreal.MaterialEditingLibrary
tools = unreal.AssetToolsHelpers.get_asset_tools()

FAILED = []


# ------------------------------------------------------------------ 小工具

def recreate(name, additive=False):
    path = MAT_DIR + "/" + name
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        unreal.EditorAssetLibrary.delete_asset(path)
    mat = tools.create_asset(name, MAT_DIR, unreal.Material, unreal.MaterialFactoryNew())
    if not mat:
        FAILED.append("create " + name)
        return None
    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)
    if additive:
        mat.set_editor_property("blend_mode", unreal.BlendMode.BLEND_ADDITIVE)
    return mat


def expr(mat, cls, x, y, **props):
    e = mel.create_material_expression(mat, cls, x, y)
    if not e:
        FAILED.append("expr %s" % cls)
        return None
    for k, v in props.items():
        e.set_editor_property(k, v)
    return e


def link(a, b, to_input="", from_output=""):
    if not a or not b:
        FAILED.append("link with None")
        return False
    if not mel.connect_material_expressions(a, from_output, b, to_input):
        FAILED.append("link %s[%s] -> %s[%s]"
                      % (a.get_class().get_name(), from_output,
                         b.get_class().get_name(), to_input))
        return False
    return True


def vec_param(mat, name, value, x, y):
    return expr(mat, unreal.MaterialExpressionVectorParameter, x, y,
                parameter_name=name, default_value=unreal.LinearColor(*value))


def scalar_param(mat, name, value, x, y):
    return expr(mat, unreal.MaterialExpressionScalarParameter, x, y,
                parameter_name=name, default_value=float(value))


def const(mat, value, x, y):
    return expr(mat, unreal.MaterialExpressionConstant, x, y, r=float(value))


def mask(mat, src, r, g, b, x, y, from_output=""):
    m = expr(mat, unreal.MaterialExpressionComponentMask, x, y, r=r, g=g, b=b, a=False)
    link(src, m, "", from_output)
    return m


def binop(mat, cls, a, b, x, y, a_out="", b_out=""):
    n = expr(mat, cls, x, y)
    link(a, n, "A", a_out)
    link(b, n, "B", b_out)
    return n


def unop(mat, cls, a, x, y, a_out=""):
    n = expr(mat, cls, x, y)
    link(a, n, "", a_out)
    return n


def probe_bounds_outputs(mat, x, y):
    """确认 ObjectBounds / ObjectPositionWS 能连上（都是单输出，输出名留空）。

    引擎源码（Config/BaseMaterialExpressions.ini）里 ObjectBounds 的定义是
      float3(ObjectBoundsX, ObjectBoundsY, ObjectBoundsZ)
    也就是**半尺寸**，不是中心；中心要用 ObjectPositionWS。
    早先版本把 center 和 extent 都接到 ObjectBounds 上，等于 extent = center，
    高光带会整体算错 —— 这里拆成两个节点。
    """
    bounds = expr(mat, unreal.MaterialExpressionObjectBounds, x, y)
    pos = expr(mat, unreal.MaterialExpressionObjectPositionWS, x, y + 120)
    probe = expr(mat, unreal.MaterialExpressionComponentMask, x + 240, y,
                 r=False, g=False, b=True, a=False)
    ok_b = bool(bounds) and mel.connect_material_expressions(bounds, "", probe, "")
    probe2 = expr(mat, unreal.MaterialExpressionComponentMask, x + 240, y + 120,
                  r=False, g=False, b=True, a=False)
    ok_p = bool(pos) and mel.connect_material_expressions(pos, "", probe2, "")
    unreal.log("[RV] ObjectBounds connect=%s  ObjectPositionWS connect=%s" % (ok_b, ok_p))
    if not ok_b:
        FAILED.append("ObjectBounds output not connectable")
    if not ok_p:
        FAILED.append("ObjectPositionWS output not connectable")
    return bounds, pos


# ------------------------------------------------------------------ M_RVFlat

def make_flat():
    mat = recreate("M_RVFlat")
    if not mat:
        return False
    p = vec_param(mat, "Tint", (1.0, 1.0, 1.0, 1.0), -400, 0)
    mel.connect_material_property(p, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    mel.recompile_material(mat)
    unreal.EditorAssetLibrary.save_asset(MAT_DIR + "/M_RVFlat")
    unreal.log("[RV] M_RVFlat ok")
    return True


# ------------------------------------------------------------------ M_RVShaded

def make_shaded():
    mat = recreate("M_RVShaded")
    if not mat:
        return False

    tint = vec_param(mat, "Tint", (1.0, 1.0, 1.0, 1.0), -1800, -200)
    shade_hi = scalar_param(mat, "ShadeHi", 1.10, -1800, 0)
    shade_lo = scalar_param(mat, "ShadeLo", 0.60, -1800, 120)
    band = scalar_param(mat, "BandUU", 6.0, -1800, 240)
    fog_color = vec_param(mat, "FogColor", (0.020, 0.024, 0.040, 1.0), -1800, 400)
    fog_start = scalar_param(mat, "FogStart", 60.0, -1800, 560)
    fog_range = scalar_param(mat, "FogRange", 500.0, -1800, 680)
    fog_amount = scalar_param(mat, "FogAmount", 0.0, -1800, 800)

    world = expr(mat, unreal.MaterialExpressionWorldPosition, -1800, -420)
    bounds, objpos = probe_bounds_outputs(mat, -1800, -640)
    if FAILED:
        return False

    center = mask(mat, objpos, False, False, True, -1450, -700)
    extent = mask(mat, bounds, False, False, True, -1450, -600)
    wz = mask(mat, world, False, False, True, -1450, -420)
    wy = mask(mat, world, False, True, False, -1450, -300)

    # dTop = (center.z + extent.z) - world.z    离顶面多少 uu
    top_z = binop(mat, unreal.MaterialExpressionAdd, center, extent, -1250, -660)
    d_top = binop(mat, unreal.MaterialExpressionSubtract, top_z, wz, -1050, -600)
    up_raw = binop(mat, unreal.MaterialExpressionDivide, d_top, band, -850, -600)
    up_sat = unop(mat, unreal.MaterialExpressionSaturate, up_raw, -680, -600)
    up = unop(mat, unreal.MaterialExpressionOneMinus, up_sat, -520, -600)

    # dBot = world.z - (center.z - extent.z)    离底面多少 uu
    bot_z = binop(mat, unreal.MaterialExpressionSubtract, center, extent, -1250, -460)
    d_bot = binop(mat, unreal.MaterialExpressionSubtract, wz, bot_z, -1050, -440)
    dn_raw = binop(mat, unreal.MaterialExpressionDivide, d_bot, band, -850, -440)
    dn_sat = unop(mat, unreal.MaterialExpressionSaturate, dn_raw, -680, -440)
    dn = unop(mat, unreal.MaterialExpressionOneMinus, dn_sat, -520, -440)

    # shade = 1 + up*(ShadeHi-1) + dn*(ShadeLo-1)
    one = const(mat, 1.0, -850, -200)
    hi_delta = binop(mat, unreal.MaterialExpressionSubtract, shade_hi, one, -850, -80)
    lo_delta = binop(mat, unreal.MaterialExpressionSubtract, shade_lo, one, -850, 40)
    up_term = binop(mat, unreal.MaterialExpressionMultiply, up, hi_delta, -520, -140)
    dn_term = binop(mat, unreal.MaterialExpressionMultiply, dn, lo_delta, -520, 0)
    shade = binop(mat, unreal.MaterialExpressionAdd, up_term, dn_term, -350, -80)
    shade = binop(mat, unreal.MaterialExpressionAdd, shade, one, -200, -80)

    lit = binop(mat, unreal.MaterialExpressionMultiply, tint, shade, -50, -160)

    # fogT = saturate((world.y - FogStart) / FogRange) * FogAmount
    f_sub = binop(mat, unreal.MaterialExpressionSubtract, wy, fog_start, -1250, 300)
    f_div = binop(mat, unreal.MaterialExpressionDivide, f_sub, fog_range, -1050, 340)
    f_sat = unop(mat, unreal.MaterialExpressionSaturate, f_div, -850, 340)
    f_t = binop(mat, unreal.MaterialExpressionMultiply, f_sat, fog_amount, -680, 380)

    out = expr(mat, unreal.MaterialExpressionLinearInterpolate, 150, 0)
    link(lit, out, "A")
    link(fog_color, out, "B")
    link(f_t, out, "Alpha")

    mel.connect_material_property(out, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    mel.recompile_material(mat)
    unreal.EditorAssetLibrary.save_asset(MAT_DIR + "/M_RVShaded")
    unreal.log("[RV] M_RVShaded ok")
    return True


# ------------------------------------------------------------------ M_RVGlow

def make_glow():
    mat = recreate("M_RVGlow", additive=True)
    if not mat:
        return False

    tint = vec_param(mat, "Tint", (1.0, 0.7, 0.3, 1.0), -1600, -200)
    gain = scalar_param(mat, "Gain", 1.0, -1600, 0)

    world = expr(mat, unreal.MaterialExpressionWorldPosition, -1600, -420)
    bounds, objpos = probe_bounds_outputs(mat, -1600, -640)
    if FAILED:
        return False

    wx = mask(mat, world, True, False, False, -1300, -420)
    wz = mask(mat, world, False, False, True, -1300, -320)
    cx = mask(mat, objpos, True, False, False, -1300, -720)
    cz = mask(mat, objpos, False, False, True, -1300, -640)
    ex = mask(mat, bounds, True, False, False, -1300, -820)
    ez = mask(mat, bounds, False, False, True, -1300, -900)

    # 归一化到 [-1,1]：n = (w - c) / e，再 r^2 = nx^2 + nz^2，falloff = sat(1 - r^2)^2
    def norm(w, c, e, y):
        d = binop(mat, unreal.MaterialExpressionSubtract, w, c, -1000, y)
        return binop(mat, unreal.MaterialExpressionDivide, d, e, -820, y)

    nx = norm(wx, cx, ex, -520)
    nz = norm(wz, cz, ez, -380)
    nx2 = binop(mat, unreal.MaterialExpressionMultiply, nx, nx, -620, -520)
    nz2 = binop(mat, unreal.MaterialExpressionMultiply, nz, nz, -620, -380)
    r2 = binop(mat, unreal.MaterialExpressionAdd, nx2, nz2, -440, -440)
    fall_raw = unop(mat, unreal.MaterialExpressionOneMinus, r2, -280, -440)
    fall = unop(mat, unreal.MaterialExpressionSaturate, fall_raw, -120, -440)
    fall2 = binop(mat, unreal.MaterialExpressionMultiply, fall, fall, 40, -440)

    lit = binop(mat, unreal.MaterialExpressionMultiply, tint, fall2, 200, -240)
    out = binop(mat, unreal.MaterialExpressionMultiply, lit, gain, 360, -140)

    mel.connect_material_property(out, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    mel.recompile_material(mat)
    unreal.EditorAssetLibrary.save_asset(MAT_DIR + "/M_RVGlow")
    unreal.log("[RV] M_RVGlow ok")
    return True


ok = make_flat() and make_shaded() and make_glow()
for f in FAILED:
    unreal.log_error("[RV] ASSET_STEP_FAIL %s" % f)
unreal.log("[RV] ASSETS_%s" % ("DONE" if ok and not FAILED else "FAIL"))
