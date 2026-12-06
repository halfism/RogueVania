#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "RVHUD.generated.h"

UCLASS()
class ROGUEVANIA_API ARVHUD : public AHUD
{
	GENERATED_BODY()

public:
	ARVHUD();

	virtual void DrawHUD() override;

private:
	/**
	 * 阶梯暗角：四条边的半透明黑带，从外往内逐级变淡。
	 *
	 * 为什么是"阶梯"而不是平滑渐变：画面是 480x270 整数放大的像素画，
	 * 平滑渐变会破坏像素网格；每一级带宽都取整数个内部像素，看起来就是像素风的暗角。
	 * 暗角只压屏幕边缘，把视线往中间的角色收。
	 */
	void DrawVignette(float ScaleX, float ScaleY);

	/** -rvcleanhud：截图用，关掉所有调试叠层（只留暗角）。 */
	bool bCleanHud = false;
};
