#pragma once

#include "CoreMinimal.h"
#include "Combat/RVCombatTypes.h"
#include "Combat/RVDamageable.h"
#include "Combat/RVEnemyArchetype.h"
#include "GameFramework/Pawn.h"
#include "RVEnemy.generated.h"

class UCapsuleComponent;
class UStaticMeshComponent;
class USceneComponent;
class UMaterialInstanceDynamic;
class URVMovementComponent;
class URVWeaponComponent;
class URVArtRigComponent;
class URVBlobShadowComponent;

enum class ERVEnemyState : uint8
{
	Patrol,
	Chase,
	Hurt,
	Dead
};

/**
 * 最基础的近战敌人：巡逻 -> 察觉追击 -> 抬手（前摇可见）-> 挥击 -> 收招。
 * 移动和判定都复用玩家那套组件（URVMovementComponent / URVWeaponComponent），
 * 这里只负责「做什么决定」。前摇时长交给武器状态机，AI 不自己数时间。
 */
UCLASS()
class ROGUEVANIA_API ARVEnemy : public APawn, public IRVDamageable
{
	GENERATED_BODY()

public:
	ARVEnemy();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	/** 固定步长推进一次（AI + 移动 + 武器）。探针直接驱动。 */
	void StepFixed(float Dt);
	void SetSimulated(bool bIn) { bSimulated = bIn; }

	/**
	 * 冻结：StepFixed 直接返回，既不决策也不移动（图鉴机位/探针隔离用）。
	 * 武器组件仍可被外部步进，姿态照样跟着 phase 走。
	 */
	void SetFrozen(bool bIn) { bFrozen = bIn; }
	bool IsFrozen() const { return bFrozen; }

	/** 兵种必须在 BeginPlay 之前定好（骨架是 BeginPlay 里建的）。 */
	void SetArchetype(ERVEnemyArchetype In) { Archetype = In; }
	ERVEnemyArchetype GetArchetype() const { return Archetype; }
	const FRVEnemyArchetype& GetArchetypeData() const { return RVEnemyArchetypes::Get(Archetype); }
	bool IsRanged() const { return bRanged; }

	// IRVDamageable
	virtual void ReceiveHit(const FRVHitInfo& Info) override;
	virtual int32 GetTeam() const override { return 2; }
	virtual bool IsAlive() const override { return State != ERVEnemyState::Dead; }

	void SetHomeLocation(const FVector& InHome) { HomeLocation = InHome; }

	ERVEnemyState GetState() const { return State; }
	float GetHealth() const { return Health; }
	float GetMaxHealth() const { return MaxHealth; }
	URVWeaponComponent* GetWeapon() const { return Weapon; }
	URVMovementComponent* GetMove() const { return Move; }
	bool IsTelegraphing() const;

	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<UCapsuleComponent> Capsule;

	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<USceneComponent> VisualRoot;

	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<UStaticMeshComponent> Body;

	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<UStaticMeshComponent> Eye;

	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<URVMovementComponent> Move;

	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<URVWeaponComponent> Weapon;

	/** 部件化方块骨架：Content/Art/<兵种>.json（enemy_charger / enemy_thrower / enemy_shield）。 */
	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<URVArtRigComponent> ArtRig;

	/** 脚下的 blob shadow。 */
	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<URVBlobShadowComponent> BlobShadow;

	/** 骨架建成功时置 true：朝向翻转走 rig 的 X 镜像，VisualRoot 不再转 180°。 */
	bool bArtRigActive = false;

	UPROPERTY(EditAnywhere, Category = "RV")
	float MaxHealth = 30.0f;

	UPROPERTY(EditAnywhere, Category = "RV")
	float DetectRange = 820.0f;

	UPROPERTY(EditAnywhere, Category = "RV")
	float LoseRange = 1500.0f;

	UPROPERTY(EditAnywhere, Category = "RV")
	float AttackRange = 165.0f;

	/** 巡逻来回的半宽（uu）。 */
	UPROPERTY(EditAnywhere, Category = "RV")
	float PatrolHalfWidth = 320.0f;

private:
	void UpdateVisuals(float DeltaSeconds);
	/** 观察武器 phase 的跳变：进入 Active 的那一刻远程兵把石块扔出去。 */
	void UpdateAttackEvents();
	void SpawnProjectile();

	ERVEnemyArchetype Archetype = ERVEnemyArchetype::Charger;

	ERVEnemyState State = ERVEnemyState::Patrol;
	float StateTime = 0.0f;
	float Health = 30.0f;
	float HurtTimer = 0.0f;
	float AnimTime = 0.0f;
	int32 PatrolDir = 1;
	float Accumulator = 0.0f;
	bool bSimulated = false;
	bool bFrozen = false;
	bool bRanged = false;
	ERVWeaponPhase LastWeaponPhase = ERVWeaponPhase::Idle;

	FVector HomeLocation = FVector::ZeroVector;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> BodyMID;

	FLinearColor BaseColor = FLinearColor(0.82f, 0.26f, 0.28f);
};
