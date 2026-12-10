#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "RVHUD.generated.h"

class ARVGameMode;
class ARVPixelRig;
class ARVPlayerChar;

/**
 * 像素 HUD。
 *
 * 全部按**内部像素**（480x270）布局，再乘整数倍率画到屏幕 —— 这样 4x 放大时
 * 每条线都落在像素网格上，血条边缘是硬的，字也不是糊的。
 *
 * 两层结构：
 *   正式 HUD（默认）：血条 + 武器槽 + 敌人头顶血条 + 伤害飘字
 *   调试叠层（-rvdebug）：视口信息 / 移动与武器状态 / F1 调参面板
 * -rvcleanhud 比 -rvdebug 更狠：连正式 HUD 也不画，截图只留画面本身（探针截图用）。
 */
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

	/** 世界坐标 -> 内部像素坐标。屏幕外（含 40px 余量）返回 false。 */
	bool WorldToInternal(const ARVPixelRig* Rig, const FVector& World, FVector2D& Out) const;

	/** 血条（带"延迟掉血"第二层 + 四等分刻度）+ 血量数字。 */
	void DrawPlayerBar(const ARVPlayerChar* Player, float Pixel);

	/** 左下武器槽：第 1 格当前武器高亮，第 2 格为空槽。 */
	void DrawWeaponSlots(const ARVPlayerChar* Player, float Pixel, float InternalH);

	/** 受过伤的敌人头顶血条（满血不画）。 */
	void DrawEnemyBars(const ARVGameMode* GameMode, const ARVPixelRig* Rig, float Pixel);

	/** 点阵伤害飘字。颜色只分"亮 / 暗"两档，像素统计才不会出现中间灰阶。 */
	void DrawDamageNumbers(const ARVGameMode* GameMode, const ARVPixelRig* Rig, float Pixel);

	/**
	 * 右上角细胞计数。
	 *
	 * 两行：RUN（本轮，丢了就没了）/ BANK（已存进枢纽，可花）。
	 * 玩家必须能随时看清这两个数的差别 —— 这是整个 roguelite 的压力来源。
	 */
	void DrawCellsCounter(const ARVGameMode* GameMode, float Pixel, float InternalW);

	/** 死亡横幅：YOU DIED + 本轮丢了多少。 */
	void DrawDeathBanner(const ARVGameMode* GameMode, float Pixel, float InternalW, float InternalH);

	/** 站在解锁台前的底部提示：F 键 + 名称 + 价格 / 已拥有 / 还差多少。 */
	void DrawInteractPrompt(const ARVGameMode* GameMode, float Pixel, float InternalW, float InternalH);

	/** -rvdebug：旧的调试叠层。 */
	void DrawDebugOverlay(float ScaleX, bool bInteger);

	bool bCleanHud = false;
	bool bDebugHud = false;

	/** 延迟掉血条的比例：受击后以固定速度追上真实血量。 */
	float HpLagFrac = 1.0f;
};
