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
 *
 * 旋转符号（UE 的 pitch 绕 Y）：把一根下垂的肢体（沿 -Z）转 pitch P，方向变成
 * (sin P, 0, -cos P) —— **正 pitch 往前甩，负 pitch 往后甩**。所以前摇是负的、出手是正的。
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

	/**
	 * 朝向翻转。**不能靠把 VisualRoot 转 180°** —— 那样持刀手（armR, y=-17）会转到远离相机的一侧，
	 * 面朝左时整把剑被身体挡住。这里改成沿 X 镜像整棵部件树（等价 2D 精灵翻转）：深度（Y）不变，
	 * 只有前后（X）取反，所以近侧手永远是持刀手、远侧手永远在身后。
	 * 镜像不重建组件，只把已建好的枢轴/方块按符号重摆一遍，并重放当前动画姿态。
	 */
	void SetMirrored(bool bInMirrored);
	bool IsMirrored() const { return bMirrored; }

	/**
	 * 把一棵子部件树（武器/盾/弓）挂到已有部件下。Offset/Rotation 相对该部件的枢轴。
	 * 重复调用会先卸掉上一把。挂载失败只打日志，不影响本体。
	 */
	bool AttachSpec(FName ParentPartId, const FString& SpecName, const FVector& Offset,
		const FRotator& Rotation = FRotator::ZeroRotator);
	void DetachSpec();

	USceneComponent* GetPart(FName Id) const;
	void SetPartPitch(FName Id, float Degrees);
	float GetPartPitch(FName Id) const;
	void SetRigPitch(float Degrees);
	void SetRigYaw(float Degrees);
	float GetRigPitch() const { return RigPitch; }

	/** 换某个调色板角色的颜色（换肤/受伤闪白/死亡变暗都走这里）。 */
	void SetRoleColor(FName Role, const FLinearColor& Color);
	/** 0..1，把所有角色往 FlashColor 推。 */
	void SetFlash(float Amount, const FLinearColor& FlashColor = FLinearColor::White);
	void SetDead(bool bInDead);

	void AnimateLocomotion(float Time, float Speed01, bool bAirborne, float VerticalVel,
		bool bRolling, float RollAlpha);
	void AnimateSwing(ERVWeaponPhase Phase, float PhaseTime, float WindupTime, float ActiveTime, float RecoveryTime);

	/** 受击后仰：0.12s 内躯干往后仰再回正。 */
	void TriggerHurt();
	/** 推进后仰与倒地动画。玩家/敌人每帧调一次，探针直接驱动。 */
	void StepArt(float Dt);

	// ---- 探针/调试用的只读信息 ----
	FName GetAttachedParentId() const { return AttachedParentId; }
	const FString& GetAttachedSpecName() const { return AttachedSpecName; }
	int32 GetAttachedBoxCount() const { return AttachedBoxes.Num(); }
	bool HasAttachedTip() const { return IsValid(AttachedTip); }
	int32 GetBoxCount() const { return BoxComponents.Num(); }

private:
	struct FPaletteGroup
	{
		FString Prefix;
		TMap<FName, FLinearColor> Palette;
	};

	/** 镜像时要重摆的原始（未镜像）变换。 */
	struct FMirroredPart
	{
		TObjectPtr<USceneComponent> Comp;
		FVector Pivot = FVector::ZeroVector;
		FRotator Rot = FRotator::ZeroRotator;
	};

	struct FMirroredBox
	{
		TObjectPtr<UStaticMeshComponent> Comp;
		FVector Center = FVector::ZeroVector;
		FRotator Rot = FRotator::ZeroRotator;
	};

	struct FBuildOut
	{
		USceneComponent* Root = nullptr;
		TMap<FName, TObjectPtr<USceneComponent>> Parts;
		TArray<TObjectPtr<UStaticMeshComponent>> Boxes;
		TArray<FMirroredPart> MirrorParts;
		TArray<FMirroredBox> MirrorBoxes;
	};

	/** X 镜像下的旋转：pitch/yaw 取反，roll 不变（绕 X 的旋转手性在 YZ 反射下保持）。 */
	static FRotator MirrorRot(const FRotator& R, float SX);

	bool BuildInto(const FRVArtSpec& Spec, USceneComponent* ParentComp, const FVector& Offset,
		const FRotator& Rotation, const FString& GroupPrefix, FBuildOut& Out);
	static FName QualifyRole(const FString& Prefix, FName Role);
	void SetQualifiedRoleColor(const FString& Prefix, FName Role, const FLinearColor& Color);
	USceneComponent* FindPart(FName Id) const;
	FRotator FindBaseRotation(FName Id) const;
	void ApplyRigRotation();

	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> RigRoot;

	UPROPERTY(Transient)
	TMap<FName, TObjectPtr<USceneComponent>> PartRoots;

	UPROPERTY(Transient)
	TMap<FName, TObjectPtr<UMaterialInstanceDynamic>> RoleMIDs;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> BoxComponents;

	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> AttachRoot;

	UPROPERTY(Transient)
	TMap<FName, TObjectPtr<USceneComponent>> AttachedParts;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> AttachedBoxes;

	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> AttachedTip;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> CubeMesh;

	TArray<FPaletteGroup> PaletteGroups;
	TMap<FName, FRotator> PartBaseRotation;
	TMap<FName, FRotator> AttachedBaseRotation;

	// 镜像重摆用：存未镜像的原始变换
	TArray<FMirroredPart> MirrorParts;
	TArray<FMirroredBox> MirrorBoxes;
	TArray<FMirroredPart> MirrorAttachedParts;
	TArray<FMirroredBox> MirrorAttachedBoxes;
	FVector AttachedOffset = FVector::ZeroVector;
	FRotator AttachedRotation = FRotator::ZeroRotator;
	/** 当前动画 pitch，翻转后要重放，否则那一帧手臂会回到静止位。 */
	TMap<FName, float> PartPitches;
	bool bMirrored = false;

	FName AttachedParentId;
	FString AttachedSpecName;
	FLinearColor AttachedTrailColor = FLinearColor(0.75f, 0.9f, 1.0f);

	FVector BaseRootLocation = FVector::ZeroVector;
	float RigPitch = 0.0f;
	float RigYaw = 0.0f;
	bool bDead = false;

	float RecoilTimer = 0.0f;
	float RecoilTime = 0.12f;
	float RecoilDegrees = 14.0f;
	float DeathAlpha = 0.0f;
	float DeathTime = 0.25f;

	bool bTrailOpen = false;
	float LastTrailTime = 0.0f;
};
