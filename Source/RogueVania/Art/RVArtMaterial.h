#pragma once

#include "CoreMinimal.h"

class UMaterialInterface;
class UMaterialInstanceDynamic;
class UObject;

/**
 * 美术材质的统一入口。
 *
 * 三个材质（都由 Tools/make_assets.py 生成，全程无贴图）：
 *   M_RVFlat    纯色自发光。-rvflat 回退路径，以及所有"发光件"用。
 *   M_RVShaded  纯色 + 顶边高光带 / 底边暗带 + 按世界 Y 的景深雾化。默认用这个。
 *   M_RVGlow    加色混合的径向光晕。火把 / 发光件的光晕用。
 *
 * 为什么体积感不是按法线算的：正交侧视相机只看得到方块的 -Y 面，所有可见像素法线相同
 * （连肢体绕 Y 转 pitch 都不改变它），法线着色在这个管线里恒等于常数。
 * 所以改成按世界 Z 离方块顶/底面多少 uu 分档 —— 带宽用世界 uu 恒定，
 * 13uu 的手臂和 400uu 的地形拿到的是同一条高光带。
 */
namespace RVArtMaterial
{
	/** -rvflat：全工程退回纯色平涂（回退开关）。 */
	bool UseFlat();

	/** M_RVShaded，取不到就退回 M_RVFlat，再取不到返回 nullptr。 */
	UMaterialInterface* Shaded();

	/** M_RVFlat。 */
	UMaterialInterface* Flat();

	/** M_RVGlow（加色）。取不到返回 nullptr，调用方直接忽略光晕即可。 */
	UMaterialInterface* Glow();

	/** 建一个带 Tint 的 M_RVShaded 实例。 */
	UMaterialInstanceDynamic* MakeShaded(UObject* Outer, const FLinearColor& Tint);

	/** 建一个带 Tint 的 M_RVFlat 实例（发光件 / 特效 / 影子）。 */
	UMaterialInstanceDynamic* MakeFlat(UObject* Outer, const FLinearColor& Tint);

	/** 建一个带 Tint / Gain 的 M_RVGlow 实例。 */
	UMaterialInstanceDynamic* MakeGlow(UObject* Outer, const FLinearColor& Tint, float Gain);

	/** 关掉明暗（发光件用：平涂，不要高光带）。 */
	void SetNoShade(UMaterialInstanceDynamic* MID);

	/** 景深雾化。Amount=0 关掉；Start/Range 是世界 Y（相机在 -Y 往 +Y 看，越大越远）。 */
	void SetFog(UMaterialInstanceDynamic* MID, float Amount,
		const FLinearColor& Color, float Start, float Range);
}
