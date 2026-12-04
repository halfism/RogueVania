#pragma once

#include "Components/ActorComponent.h"
#include "CoreMinimal.h"
#include "Art/RVArtTypes.h"
#include "Combat/RVCombatTypes.h"
#include "RVArtRigComponent.generated.h"

class UStaticMeshComponent;
class UMaterialInstanceDynamic;

/**
 * 部件化方块骨架：读 JSON 部件表，生成一串方块组件，部件层级就是骨骼。
 * 动画全是程序化的 —— 直接改部件枢轴的相对旋转，不做骨骼资产、不做帧序列。
 *
 * 约定：部件表里 z=0 是脚底，+X 朝前；本组件把整棵树挂到角色胶囊下方 ZOffset 处。
 */
UCLASS(ClassGroup = (RV), meta = (BlueprintSpawnableComponent))
class ROGUEVANIA_API URVArtRigComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	URVArtRigComponent();

	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** 按部件表建一套方块。ZOffset 一般是 -胶囊半高（让脚底落在胶囊底部）。 */
	bool Build(const FString& SpecName, USceneComponent* AttachParent, float ZOffset);
	void Clear();

	USceneComponent* GetPart(FName Id) const;
	void SetPartPitch(FName Id, float Degrees);
	void SetRigPitch(float Degrees);
	void SetRigYaw(float Degrees);

	/** 换某个调色板角色的颜色（换肤/受伤闪白/死亡变暗都走这里）。 */
	void SetRoleColor(FName Role, const FLinearColor& Color);
	/** 0..1，把所有角色往 FlashColor 推。 */
	void SetFlash(float Amount, const FLinearColor& FlashColor = FLinearColor::White);
	void SetDead(bool bInDead);

	void AnimateLocomotion(float Time, float Speed01, bool bAirborne, float VerticalVel,
		bool bRolling, float RollAlpha);
	void AnimateSwing(ERVWeaponPhase Phase, float PhaseTime, float WindupTime, float ActiveTime, float RecoveryTime);

private:
	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> RigRoot;

	UPROPERTY(Transient)
	TMap<FName, TObjectPtr<USceneComponent>> PartRoots;

	UPROPERTY(Transient)
	TMap<FName, TObjectPtr<UMaterialInstanceDynamic>> RoleMIDs;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> BoxComponents;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> CubeMesh;

	TMap<FName, FLinearColor> BasePalette;
	FVector BaseRootLocation = FVector::ZeroVector;
	float RigPitch = 0.0f;
	float RigYaw = 0.0f;
	bool bDead = false;

	void ApplyRigRotation();
};
