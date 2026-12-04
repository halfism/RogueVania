#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Combat/RVCombatTypes.h"
#include "RVWeaponComponent.generated.h"

/**
 * 三段式武器状态机：Idle -> Windup -> Active -> Recovery。
 *
 * 判定不用物理重叠事件（有一帧延迟），而是在 Active 窗口内每帧主动做一次
 * OverlapMultiByChannel，配一个「本次挥击已命中」集合去重。
 * 这样命中时机完全可控，也便于在探针里断言"一次挥击只打一下"。
 *
 * 和移动一样用固定步长 1/120s，探针直接驱动步进。
 */
UCLASS(ClassGroup = (RV), meta = (BlueprintSpawnableComponent))
class ROGUEVANIA_API URVWeaponComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	URVWeaponComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType,
		FActorComponentTickFunction* ThisTickFunction) override;

	/** 记录一次攻击请求（带缓冲，不用每帧轮询按键边沿）。 */
	void QueueAttack();

	void StepFixed(float Dt);
	void ResetWeapon();
	void SetSimulatedExternal(bool bIn) { bSimulatedExternal = bIn; }
	bool IsSimulatedExternal() const { return bSimulatedExternal; }

	ERVWeaponPhase GetPhase() const { return Phase; }
	int32 GetComboIndex() const { return ComboIndex; }
	float GetPhaseTime() const { return PhaseTime; }
	int32 GetAttackCount() const { return Attacks.Num(); }
	int32 GetHitsThisSwing() const { return HitsThisSwing; }
	const FRVAttackDef& GetAttackDef(int32 Index) const;

	/** 换一套攻击数据（敌人复用这个组件时用）。 */
	void SetAttackDefs(const TArray<FRVAttackDef>& InDefs);

	/** 攻击输入缓冲窗口。要能撑过一整段前摇+判定，否则"挥到一半再按"会失效。 */
	UPROPERTY(EditAnywhere, Category = "RV")
	float AttackBufferTime = 0.22f;

	/** 停手多久之后连击段数归零。 */
	UPROPERTY(EditAnywhere, Category = "RV")
	float ComboResetTime = 0.45f;

	/** 前冲位移倍率。探针设 0 把"手感变量"隔离掉。 */
	UPROPERTY(EditAnywhere, Category = "RV")
	float AdvanceScale = 1.0f;

private:
	void StartAttack(int32 Index);
	void EnterPhase(ERVWeaponPhase NewPhase);
	void DoHitQuery();
	int32 GetOwnerFacing() const;
	int32 GetOwnerTeam() const;

	TArray<FRVAttackDef> Attacks;
	TSet<TWeakObjectPtr<AActor>> HitActors;

	ERVWeaponPhase Phase = ERVWeaponPhase::Idle;
	int32 ComboIndex = 0;
	float PhaseTime = 0.0f;
	float AttackBufferTimer = 0.0f;
	float IdleTime = 0.0f;
	float Accumulator = 0.0f;
	int32 HitsThisSwing = 0;
	bool bAttackQueued = false;
	bool bHasAttacked = false;
	bool bSimulatedExternal = false;
};
