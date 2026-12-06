#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "RVFxPool.generated.h"

class UStaticMeshComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UStaticMesh;

/**
 * 打击表现共用的小方块池：挥击弧线、命中火花、尘土都用它。
 *
 * 为什么做成池而不是每次 SpawnActor：这些方块寿命只有 0.1~0.2s，
 * 一次连击就能产生十几个；池化之后绘制调用有上限（Capacity），也方便探针断言。
 * 方块一律无碰撞 —— M2 的木桩挡路把 M1 探针搞挂过一次，装饰/特效件不许再有碰撞。
 */
UCLASS()
class ROGUEVANIA_API ARVFxPool : public AActor
{
	GENERATED_BODY()

public:
	ARVFxPool();

	static constexpr int32 Capacity = 32;

	/** 生成一个会飞、会缩、会消失的小方块。返回槽位下标，-1 表示失败。 */
	int32 SpawnBox(const FVector& Pos, const FVector& Velocity, const FVector& Size,
		const FLinearColor& Color, float Life);

	/** 推进所有存活方块（位移 + 缩小 + 到期隐藏）。探针直接驱动它。 */
	void StepFx(float Dt);

	void ClearAll();

	int32 GetLiveCount() const;
	int32 GetTotalSpawned() const { return TotalSpawned; }

private:
	struct FSlotData
	{
		FVector Velocity = FVector::ZeroVector;
		FVector BaseSize = FVector(8.0f);
		float Life = 0.0f;
		float MaxLife = 0.0f;
	};

	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> Comps;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInstanceDynamic>> MIDs;

	TArray<FSlotData> Data;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> CubeMesh;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInterface> BaseMat;

	int32 NextSlot = 0;
	int32 TotalSpawned = 0;
};

namespace RVFx
{
	/** 取当前世界的特效池（由 GameMode 持有）。拿不到返回 nullptr，调用方直接忽略。 */
	ARVFxPool* Pool(UWorld* World);

	/** 命中火花：Count 个小方块朝 Dir 方向散开。确定性角度，截图可复现。 */
	void Sparks(UWorld* World, const FVector& Pos, float Dir, int32 Count);

	/** 挥击弧线：在刀尖轨迹上留一个渐隐方块。 */
	void Trail(UWorld* World, const FVector& Pos, const FLinearColor& Color);

	/**
	 * 起跳 / 落地尘土：从脚底朝两侧散开、向上微浮。
	 * Spread 是倍率（起跳小、落地大），颜色用地形尘土的暗灰褐 —— 比角色色暗一档，
	 * 才不会抢角色剪影。角度与速度是确定性公式，同一帧截图可复现。
	 */
	void Dust(UWorld* World, const FVector& Feet, int32 Count, float Spread);

	/**
	 * 翻滚残影：在身体位置留一块深色剪影（躯干 + 头两块），靠池的收缩机制淡出。
	 * 用不透明深色而不是半透明：M_RVFlat 是不透明平涂，半透明要再开一个材质，
	 * 而 480x270 下"比角色暗一档的实心剪影"读起来就是残影。
	 */
	void Ghost(UWorld* World, const FVector& Feet, int32 Facing);
}
