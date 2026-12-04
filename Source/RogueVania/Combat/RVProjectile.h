#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "RVProjectile.generated.h"

class USceneComponent;
class URVArtRigComponent;

/**
 * 远程敌人扔出来的飞行体：方块 + 自转，撞到地形或敌对阵营就消失。
 *
 * 判定和武器一样不用物理事件，而是每个固定步长主动查一次重叠 —— 时机完全可控，
 * 探针里能断言「飞行 N 步后命中」。步长固定 1/120s；正常游玩自己 Tick 推进，
 * 探针里由 GameMode 接管（SetExternallyStepped）。
 */
UCLASS()
class ROGUEVANIA_API ARVProjectile : public AActor
{
	GENERATED_BODY()

public:
	ARVProjectile();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	/** 出生后立刻设好飞行参数。Velocity 是世界坐标速度（uu/s），Team 是发射方阵营。 */
	void Init(const FVector& InVelocity, float InDamage, int32 InTeam, const FString& InSpecName);

	/** 推进一个固定步长：位移 → 撞地形检查 → 命中检查 → 自转。 */
	void StepFixed(float Dt);

	void SetExternallyStepped(bool bIn) { bExternallyStepped = bIn; }
	bool IsExternallyStepped() const { return bExternallyStepped; }

	bool HasHit() const { return bHit; }
	FVector GetVelocity() const { return Velocity; }
	float GetAge() const { return Age; }

	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<URVArtRigComponent> ArtRig;

	/** 飞行体寿命（秒）。到点自己销毁，防止穿墙后一直飞。 */
	UPROPERTY(EditAnywhere, Category = "RV")
	float MaxLife = 3.0f;

private:
	FVector Velocity = FVector::ZeroVector;
	float Damage = 8.0f;
	int32 Team = 2;
	float Age = 0.0f;
	float SpinAngle = 0.0f;
	float Accumulator = 0.0f;
	bool bExternallyStepped = false;
	bool bHit = false;
};
