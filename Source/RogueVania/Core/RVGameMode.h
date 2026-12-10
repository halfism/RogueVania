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
class ARVPickup;
class ARVAltar;
class ARVChest;
class ARVShop;
class ARVPortal;
class URVProgression;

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

	void AddDamageNumber(const FVector& World, float Value, bool bCrit, bool bPickup = false);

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

	/** HUD 底部那行交互提示（内容由物件自己给）。 */
	const FString& GetPromptText() const { return PromptText; }
	FLinearColor GetPromptColor() const { return PromptColor; }

	/** 远程敌人出手时调它生成一颗飞行体（由 GameMode 统一持有，方便探针步进）。 */
	ARVProjectile* SpawnProjectile(const FVector& Start, const FVector& Velocity, float Damage,
		int32 Team, const FString& SpecName);

	/** 探针用：接管所有投射物并按固定步长推进（正常游玩它们自己 Tick）。 */
	void StepProjectiles(float Dt);

	int32 GetProjectileSpawnedCount() const { return ProjectilesSpawned; }
	/** 还在飞的投射物数量（已撞地形/命中/过期的算掉了）。 */
	int32 GetLiveProjectileCount() const;

	// ---------------------------------------------------------------- M5 经济闭环
	URVProgression* GetProgression() const { return Progression; }

	/** 掉落物被捡到（ARVPickup 自己调）。 */
	void OnPickupCollected(ARVPickup* Pickup, int32 Cells);
	/** 敌人死亡（ARVEnemy 自己调），按兵种掉细胞。 */
	void OnEnemyKilled(ARVEnemy* Enemy);
	/** 玩家血量归零（ARVPlayerChar 自己调），开始死亡计时。 */
	void OnPlayerDied();
	/** 玩家按 F（ARVPlayerChar 自己调）：找最近的解锁台交互。 */
	void TryInteract();

	/** 生成一个细胞掉落物。 */
	ARVPickup* SpawnPickup(const FVector& Location, int32 Cells);
	/** 探针：接管掉落物按固定步长推进。 */
	void StepPickups(float Dt);
	/** 还活着的掉落物数（已拾取/过期的算掉了）。 */
	int32 GetLivePickupCount() const;
	int32 GetPickupSpawnedCount() const { return PickupsSpawned; }

	TArray<TObjectPtr<ARVAltar>>& GetAltars() { return Altars; }
	/** HUD：当前站在哪座台前（没有则 nullptr）。 */
	const ARVAltar* GetPromptAltar() const { return PromptAltar; }

	/** 正在死亡计时（HUD 画死亡横幅）。 */
	bool IsDeathPending() const { return bDeathPending; }
	int32 GetDeathLostCells() const { return DeathLostCells; }

	/**
	 * 重开一局：换种子重建关卡、清空掉落地上的细胞、玩家回起点。
	 * 死亡与通关都走它 —— 只维护一条路径，探针也只需要验一条。
	 */
	void RestartRun(int32 NewSeed);
	/** 探针：手动推进死亡计时（正常由 Tick 推）。 */
	void StepDeathTimer(float Dt);
	int32 GetCurrentSeed() const { return CurrentSeed; }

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
	void RunM5Probe();
	/** B7 前的手感体检：连跑 3 局，量细胞供给 / 价格 / 解锁所需局数。 */
	void RunBalanceProbe();
	/** 体检截图前 0.3s 的摆拍：在玩家前方撒几颗细胞（截图时才看得出来"刚打死一只"）。 */
	void PosePlaytestShot();
	/** B7 验收：宝箱 / 商店 / 传送门的三件套 + 四件并排图鉴机位。 */
	void RunB7Probe();
	/** M6 验收：房间类型 / 竖井支线 / 单向薄板（含真实起跳与下穿的物理实测）。 */
	void RunM6Probe();
	void TakeShot();
	void DoQuit();

	/** 起点房（本作的枢纽）摆两座解锁台。 */
	void SpawnAltars();
	/** 清掉地上没捡的细胞。 */
	void ClearPickups();
	void PrunePickups();
	/** 通关：走到终点房右边缘外。 */
	void OnLevelCleared();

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

	// ---------------------------------------------------------------- M5 经济闭环
	/** 本轮经济 + 永久存档。GameMode 持有，跨重生/重开都不重建。 */
	UPROPERTY(Transient)
	TObjectPtr<URVProgression> Progression;

	UPROPERTY(Transient)
	TArray<TObjectPtr<ARVPickup>> Pickups;

	UPROPERTY(Transient)
	TArray<TObjectPtr<ARVAltar>> Altars;

	/** HUD 提示用：玩家当前站在哪座台前。 */
	UPROPERTY(Transient)
	TObjectPtr<ARVAltar> PromptAltar;

	// ---------------------------------------------------------------- B7 经济物件
	UPROPERTY(Transient)
	TArray<TObjectPtr<ARVChest>> Chests;

	UPROPERTY(Transient)
	TArray<TObjectPtr<ARVShop>> Shops;

	/** 终点传送门：走进去就通关（替代"走出右边缘 40uu"这条看不见的墙）。 */
	UPROPERTY(Transient)
	TObjectPtr<ARVPortal> Portal;

	/**
	 * HUD 底部那一行由物件自己给（"F OPEN" / "F UNSEAL 8" / "F FULL HEAL 15"）。
	 * 空串 = 不画。颜色也由物件决定：买得起金、买不起暗红。
	 */
	FString PromptText;
	FLinearColor PromptColor = FLinearColor(1.0f, 0.86f, 0.5f);

	/** B7 探针用：三件物件的数量与状态。 */
	int32 GetChestCount() const;
	int32 GetShopCount() const;
	ARVPortal* GetPortal() const { return Portal; }
	/** 在直通房/终点房摆放宝箱、商店与传送门（按布局种子确定性）。 */
	void SpawnProps(int32 Seed);

	/** 死亡后的重生延时（真实秒）。给玩家看一眼"我丢了几个细胞"。 */
	static constexpr float RespawnDelay = 0.9f;

	bool bDeathPending = false;
	float DeathTimer = 0.0f;
	int32 DeathLostCells = 0;

	int32 PickupsSpawned = 0;

	/** 当前关卡种子；重开一局时 +1。 */
	int32 CurrentSeed = 2026;

	/**
	 * M5 探针模式：死亡计时与通关检测都交给探针手动推，
	 * 否则 Tick 会在断言执行到一半时把局重开、把断言依赖的对象全换掉。
	 */
	bool bM5Mode = false;

	/** 图鉴机位按武器 phase 抓拍（切机位那一帧会卡 0.1s，固定延时必然拍早）。 */
	FTimerHandle MenageriePhaseTimer;
	bool bMenagerieWindupShot = false;
	bool bMenagerieActiveShot = false;

	UPROPERTY(Transient)
	TObjectPtr<ARVFxPool> FxPool;

	/** 截图文件名，按里程碑区分。 */
	FString ShotName = TEXT("Shot");
};
