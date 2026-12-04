#pragma once

#include "CoreMinimal.h"
#include "Combat/RVCombatTypes.h"
#include "GameFramework/GameModeBase.h"
#include "Level/RVLevelTypes.h"
#include "RVGameMode.generated.h"

class ARVPixelRig;
class ARVDummy;
class ARVLevelBuilder;
class ARVEnemy;
class ARVFxPool;

UCLASS()
class ROGUEVANIA_API ARVGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ARVGameMode();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	UPROPERTY(Transient)
	TObjectPtr<ARVPixelRig> PixelRig;

	/** 探针结果，HUD 直接显示在角上。 */
	UPROPERTY(Transient)
	FString ProbeSummary;

	UPROPERTY(Transient)
	int32 ProbePass = 0;

	UPROPERTY(Transient)
	int32 ProbeFail = 0;

	FVector GetSpawnPoint() const { return SpawnPoint; }

	/** 命中顿帧：把全局时间压下去一小段真实时间。 */
	void TriggerHitStop(float Duration, float Scale);

	void AddDamageNumber(const FVector& World, float Value, bool bCrit);

	/** 飘字列表，HUD 每帧读取。 */
	TArray<FRVDamageNumber> DamageNumbers;

	float HitStopRemaining = 0.0f;
	bool bHitStopEnabled = true;

	ARVDummy* GetFrontDummy() const { return FrontDummy; }
	ARVDummy* GetBackDummy() const { return BackDummy; }

	ARVLevelBuilder* GetLevelBuilder() const { return LevelBuilder; }
	ARVFxPool* GetFxPool() const { return FxPool; }
	const FRVLevelLayout& GetLayout() const { return Layout; }
	int32 GetEnemyCount() const { return Enemies.Num(); }

protected:
	void SpawnRig();
	void BuildM0Scene();
	void BuildSandbox();
	void BuildGeneratedLevel(int32 Seed);

	/** 带碰撞的地形方块。Size 单位 uu。 */
	void AddBlock(const FVector& Center, const FVector& Size, const FLinearColor& Tint);

	/** 无碰撞的尺寸标杆（M0 专用）。 */
	void SpawnTestBox(const FVector& Center, float SizeUU, const FLinearColor& Tint);

	bool PlacePlayer();
	void RunProbe();
	void RunM1Probe();
	void RunM2Probe();
	void RunM3Probe();
	void RunM4Probe();
	void TakeShot();
	void DoQuit();

	/** B2 验收：短剑三阶段 + 四把武器各拍一张。 */
	void RunArmsShots();
	void RequestShot(const FString& Name);

	/** 往直通房间里撒敌人（按布局种子确定性地撒）。 */
	void SpawnEnemies(int32 Seed);

	FVector SpawnPoint = FVector(-500.0f, 0.0f, 100.0f);
	FVector CamFocus = FVector::ZeroVector;
	bool bM0Mode = false;
	bool bCameraFollow = true;

	/** M1 的手感探针需要空旷场地，木桩会挡住跑动路线，按模式裁剪。 */
	bool bSpawnDummies = true;

	/** 已经渲染过的帧数。首帧常因编译着色器卡住，截图要等它过去。 */
	int32 FrameCount = 0;

	ARVDummy* FrontDummy = nullptr;
	ARVDummy* BackDummy = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<ARVLevelBuilder> LevelBuilder;

	FRVLevelLayout Layout;

	UPROPERTY(Transient)
	TArray<TObjectPtr<ARVEnemy>> Enemies;

	UPROPERTY(Transient)
	TObjectPtr<ARVFxPool> FxPool;

	/** 截图文件名，按里程碑区分。 */
	FString ShotName = TEXT("Shot");
};
