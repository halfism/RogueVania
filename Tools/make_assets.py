# -*- coding: utf-8 -*-
"""M0 资产：纯色自发光材质 M_RVFlat（Unlit + VectorParameter Tint -> EmissiveColor）。

和 FantasyShooter 的 M_Glow 同一套思路：不使用贴图，颜色由 C++ 侧按对象分类给，
这样在任何分辨率下都不会出现 mip 模糊，正好是像素风要的。

跑法：
  UnrealEditor-Cmd.exe <abs uproject> -run=pythonscript -script="<abs this>" \
     -nullrhi -nosplash -nop4 -stdout
"""
import unreal

MAT_DIR = "/Game/Materials"
MAT_NAME = "M_RVFlat"
MAT_PATH = MAT_DIR + "/" + MAT_NAME


def ensure_flat_material():
    if unreal.EditorAssetLibrary.does_asset_exist(MAT_PATH):
        unreal.log("[RV] M_RVFlat already exists")
        return True

    tools = unreal.AssetToolsHelpers.get_asset_tools()
    mat = tools.create_asset(MAT_NAME, MAT_DIR, unreal.Material, unreal.MaterialFactoryNew())
    if not mat:
        unreal.log_error("[RV] create_asset failed")
        return False

    mat.set_editor_property("shading_model", unreal.MaterialShadingModel.MSM_UNLIT)

    mel = unreal.MaterialEditingLibrary
    param = mel.create_material_expression(
        mat, unreal.MaterialExpressionVectorParameter, -400, 0)
    param.set_editor_property("parameter_name", "Tint")
    param.set_editor_property("default_value", unreal.LinearColor(1.0, 1.0, 1.0, 1.0))
    mel.connect_material_property(param, "", unreal.MaterialProperty.MP_EMISSIVE_COLOR)
    mel.recompile_material(mat)

    unreal.EditorAssetLibrary.save_asset(MAT_PATH)
    unreal.log("[RV] M_RVFlat created")
    return True


ok = ensure_flat_material()
unreal.log("[RV] ASSETS_%s" % ("DONE" if ok else "FAIL"))
