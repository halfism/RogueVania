#pragma once

#include "CoreMinimal.h"
#include "Combat/RVDamageable.h"
#include "GameFramework/Actor.h"
#include "Combat/RVCombatTypes.h"
#include "RVDummy.generated.h"

class UCapsuleComponent;
class UStaticMeshComponent;
class USceneComponent;
class UMaterialInstanceDynamic;

/**
 * 木桩假人：M2 唯一会受伤的东西。
 * M4 做真正的敌人时应该把它拆成「可受伤基类 + 敌人 AI」，现在先保持一个类，
 * 免得在没有第二种敌人的时候先造一层抽象。
 */
UCLASS()
class ROGUEVANIA_API ARVDummy : public AActor, public IRVDamageable
{
	GENERATED_BODY()

public:
	ARVDummy();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	// IRVDamageable
	virtual void ReceiveHit(const FRVHitInfo& Info) override;
	virtual int32 GetTeam() const override { return 2; }
	virtual bool IsAlive() const override { return Health > 0.0f; }

	float GetHealth() const { return Health; }
	float GetMaxHealth() const { return MaxHealth; }
	int32 GetHitCount() const { return HitCount; }
	float GetLastDamage() const { return LastDamage; }
	int32 GetLastKnockDir() const { return LastKnockDir; }
	void ResetDummy();

	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<UCapsuleComponent> Capsule;

	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<USceneComponent> VisualRoot;

	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<UStaticMeshComponent> Body;

	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<UStaticMeshComponent> Head;

private:
	UPROPERTY(EditAnywhere, Category = "RV")
	float MaxHealth = 2000.0f;

	float Health = 2000.0f;
	float LastDamage = 0.0f;
	int32 HitCount = 0;
	int32 LastKnockDir = 0;

	float FlashTimer = 0.0f;
	float KnockOffset = 0.0f;
	float KnockVelocity = 0.0f;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> BodyMID;

	FLinearColor BaseColor = FLinearColor(0.55f, 0.58f, 0.68f);
};
