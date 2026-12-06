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
class ARVProjectile;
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
	/** HUD 画敌人头顶血条用（只读）。 */
	const TArray<TObjectPtr<ARVEnemy>>& GetEnemies() const { return Enemies; }

	/** 远程敌人出手时调它生成一颗飞行体（由 GameMode 统一持有，方便探针步进）。 */
	ARVProjectile* SpawnProjectile(const FVector& Start, const FVector& Velocity, float Damage,
		int32 Team, const FString& SpecName);

	/** 探针用：接管所有投射物并按固定步长推进（正常游玩它们自己 Tick）。 */
	void StepProjectiles(float Dt);

	int32 GetProjectileSpawnedCount() const { return ProjectilesSpawned; }
	/** 还在飞的投射物数量（已撞地形/命中/过期的算掉了）。 */
	int32 GetLiveProjectileCount() const;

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
	/** B4 验收：三种敌人并排图鉴（待机 / 前摇 / 出手）。 */
	void RunMenagerieShots();
	/** B6 验收：摆好尘土与翻滚残影后冻结特效池（否则 0.16s 就散没了）。 */
	void RunFxShot();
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

	/** 冻结特效池（只用于特效机位截图）。 */
	bool bFxPaused = false;

	ARVDummy* FrontDummy = nullptr;
	ARVDummy* BackDummy = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<ARVLevelBuilder> LevelBuilder;

	FRVLevelLayout Layout;

	UPROPERTY(Transient)
	TArray<TObjectPtr<ARVEnemy>> Enemies;

	UPROPERTY(Transient)
	TArray<TObjectPtr<ARVProjectile>> Projectiles;

	/** 图鉴机位里现搭的三只敌人（与正式关卡解耦）。 */
	UPROPERTY(Transient)
	TArray<TObjectPtr<ARVEnemy>> MenagerieEnemies;

	int32 ProjectilesSpawned = 0;

	/** 图鉴机位按武器 phase 抓拍（切机位那一帧会卡 0.1s，固定延时必然拍早）。 */
	FTimerHandle MenageriePhaseTimer;
	bool bMenagerieWindupShot = false;
	bool bMenagerieActiveShot = false;

	UPROPERTY(Transient)
	TObjectPtr<ARVFxPool> FxPool;

	/** 截图文件名，按里程碑区分。 */
	FString ShotName = TEXT("Shot");
};
