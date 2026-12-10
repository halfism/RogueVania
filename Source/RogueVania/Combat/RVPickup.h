#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "RVPickup.generated.h"

class UStaticMeshComponent;
class UMaterialInstanceDynamic;
class ARVPlayerChar;

/**
 * 细胞掉落物。
 *
 * 为什么不做物理刚体：本工程的掉落物只需要"弹一下然后悬浮等着被吸"，
 * 刚体会带来抖动与穿透地形两个新麻烦，而且探针没法确定性地复现。
 * 这里用纯运动学：一次抛物线弹出 + 悬浮呼吸 + 磁吸直线飞行。
 *
 * 碰撞：**全程无碰撞**。拾取判定是每步算一次距离，不靠 overlap 事件 ——
 * 无碰撞才能保证 M1 的跑动路线不被掉落物挡（M2 木桩挡路踩过一次）。
 */
UCLASS()
class ROGUEVANIA_API ARVPickup : public AActor
{
	GENERATED_BODY()

public:
	ARVPickup();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	/** 磁吸范围：进这个半径就开始朝玩家飞。 */
	static constexpr float MagnetRadius = 260.0f;
	/** 拾取半径。 */
	static constexpr float CollectRadius = 30.0f;
	/** 寿命：不捡就消失（防止满地图都是细胞）。 */
	static constexpr float LifeTime = 24.0f;
	/** 弹出到悬浮的过渡时长。 */
	static constexpr float FlyTime = 0.45f;
	/** 弹出高度（uu）。 */
	static constexpr float HopHeight = 70.0f;

	/** 固定步长推进。探针直接驱动，不依赖 Tick。 */
	void StepFixed(float Dt);

	/** 生成后调用：值多少细胞。 */
	void InitCells(int32 InCells) { Cells = FMath::Max(1, InCells); }

	/** 吸附目标（玩家）。拿不到就原地悬浮。 */
	void SetTarget(ARVPlayerChar* In) { Target = In; }

	int32 GetCellValue() const { return Cells; }
	bool IsCollected() const { return bCollected; }
	bool IsMagnetized() const { return bMagnet; }
	float GetAge() const { return Age; }
	float GetDistanceToTarget() const;

	/** 探针用：直接标记为已拾取（跳过动画）。 */
	void ForceCollect() { Collect(); }

	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<USceneComponent> Root;

	/** 内核：自发光方块，细胞的"亮"。 */
	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<UStaticMeshComponent> Core;

	/** 外框：比内核大一圈的暗色壳，剪影才立得住。 */
	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<UStaticMeshComponent> Shell;

	/** 加色光晕薄板（正对相机，XZ 平面）。 */
	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<UStaticMeshComponent> Halo;

private:
	void Collect();
	void UpdateVisual(float Dt);

	int32 Cells = 1;
	float Age = 0.0f;

	/** 出生点地面高度（弹出/悬浮都相对它算）。 */
	FVector HomeLocation = FVector::ZeroVector;

	bool bMagnet = false;
	bool bCollected = false;

	UPROPERTY(Transient)
	TObjectPtr<ARVPlayerChar> Target;
};
