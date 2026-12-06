#include "Art/RVArtRigComponent.h"

#include "Art/RVFxPool.h"
#include "Art/RVArtMaterial.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "RogueVania.h"

URVArtRigComponent::URVArtRigComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void URVArtRigComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	Clear();
	Super::EndPlay(EndPlayReason);
}

void URVArtRigComponent::Clear()
{
	for (UStaticMeshComponent* Box : BoxComponents)
	{
		if (IsValid(Box))
		{
			Box->DestroyComponent();
		}
	}
	BoxComponents.Reset();

	for (UStaticMeshComponent* Box : AttachedBoxes)
	{
		if (IsValid(Box))
		{
			Box->DestroyComponent();
		}
	}
	AttachedBoxes.Reset();

	for (auto& Pair : PartRoots)
	{
		if (IsValid(Pair.Value))
		{
			Pair.Value->DestroyComponent();
		}
	}
	PartRoots.Reset();

	for (auto& Pair : AttachedParts)
	{
		if (IsValid(Pair.Value))
		{
			Pair.Value->DestroyComponent();
		}
	}
	AttachedParts.Reset();

	if (IsValid(AttachRoot))
	{
		AttachRoot->DestroyComponent();
	}
	AttachRoot = nullptr;
	AttachedTip = nullptr;
	AttachedParentId = NAME_None;
	AttachedSpecName.Empty();

	if (IsValid(RigRoot))
	{
		RigRoot->DestroyComponent();
	}
	RigRoot = nullptr;

	RoleMIDs.Reset();
	PaletteGroups.Reset();
	PartBaseRotation.Reset();
	AttachedBaseRotation.Reset();
	MirrorParts.Reset();
	MirrorBoxes.Reset();
	MirrorAttachedParts.Reset();
	MirrorAttachedBoxes.Reset();
	PartPitches.Reset();

	RigPitch = 0.0f;
	RigYaw = 0.0f;
	bDead = false;
	RecoilTimer = 0.0f;
	DeathAlpha = 0.0f;
	bTrailOpen = false;
	LastTrailTime = 0.0f;
}

FName URVArtRigComponent::QualifyRole(const FString& Prefix, FName Role)
{
	return Prefix.IsEmpty() ? Role : FName(*(Prefix + TEXT(".") + Role.ToString()));
}

FRotator URVArtRigComponent::MirrorRot(const FRotator& R, float SX)
{
	// 沿 X 镜像 = 关于 YZ 平面的反射：绕 Y(pitch) 和绕 Z(yaw) 的手性反了，绕 X(roll) 不变。
	return FRotator(R.Pitch * SX, R.Yaw * SX, R.Roll);
}

void URVArtRigComponent::SetQualifiedRoleColor(const FString& Prefix, FName Role, const FLinearColor& Color)
{
	if (TObjectPtr<UMaterialInstanceDynamic>* Found = RoleMIDs.Find(QualifyRole(Prefix, Role)))
	{
		if (*Found)
		{
			(*Found)->SetVectorParameterValue(TEXT("Tint"), Color);
		}
	}
}

bool URVArtRigComponent::BuildInto(const FRVArtSpec& Spec, USceneComponent* ParentComp, const FVector& Offset,
	const FRotator& Rotation, const FString& GroupPrefix, FBuildOut& Out)
{
	AActor* Owner = GetOwner();
	if (!Owner || !ParentComp)
	{
		return false;
	}

	const float SX = bMirrored ? -1.0f : 1.0f;

	if (!CubeMesh)
	{
		CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	}
	if (!CubeMesh)
	{
		UE_LOG(LogRV, Error, TEXT("[RV] art rig: basic cube missing"));
		return false;
	}

	UMaterialInterface* ShadedMat = RVArtMaterial::Shaded();
	UMaterialInterface* FlatMat = RVArtMaterial::Flat();

	USceneComponent* RootComp = NewObject<USceneComponent>(Owner);
	RootComp->SetMobility(EComponentMobility::Movable);
	RootComp->SetupAttachment(ParentComp);
	RootComp->RegisterComponent();
	RootComp->SetRelativeLocation(FVector(Offset.X * SX, Offset.Y, Offset.Z));
	RootComp->SetRelativeRotation(MirrorRot(Rotation, SX));
	Owner->AddInstanceComponent(RootComp);
	Out.Root = RootComp;

	// 先建所有部件枢轴（骨骼），再填方块 —— 部件表不保证父级一定排在前面
	for (const FRVArtPart& Part : Spec.Parts)
	{
		USceneComponent* Parent = RootComp;
		if (!Part.Parent.IsNone())
		{
			if (TObjectPtr<USceneComponent>* Found = Out.Parts.Find(Part.Parent))
			{
				Parent = Found->Get();
			}
		}

		USceneComponent* PartRoot = NewObject<USceneComponent>(Owner, Part.Id);
		PartRoot->SetMobility(EComponentMobility::Movable);
		PartRoot->SetupAttachment(Parent);
		PartRoot->RegisterComponent();
		PartRoot->SetRelativeLocation(FVector(Part.Pivot.X * SX, Part.Pivot.Y, Part.Pivot.Z));
		PartRoot->SetRelativeRotation(MirrorRot(Part.Rotation, SX));
		Owner->AddInstanceComponent(PartRoot);
		Out.Parts.Add(Part.Id, PartRoot);
		Out.MirrorParts.Add({PartRoot, Part.Pivot, Part.Rotation});
	}

	for (const FRVArtPart& Part : Spec.Parts)
	{
		USceneComponent* PartRoot = Out.Parts.FindRef(Part.Id);
		if (!PartRoot)
		{
			continue;
		}

		for (const FRVArtBox& Box : Part.Boxes)
		{
			const FName Role = Box.Role.IsNone() ? Part.ColorRole : Box.Role;
			const FName Key = QualifyRole(GroupPrefix, Role);

			UMaterialInstanceDynamic* MID = RoleMIDs.FindRef(Key);
			if (!MID)
			{
				// glow 是自发光件：必须平涂，带高光带会变成一块发白的砖。
				const bool bGlow = (Role == TEXT("glow"));
				UMaterialInterface* BaseMat = bGlow ? FlatMat : ShadedMat;
				if (BaseMat)
				{
					MID = UMaterialInstanceDynamic::Create(BaseMat, Owner);
					if (MID)
					{
						const FLinearColor* Color = Spec.Palette.Find(Role);
						MID->SetVectorParameterValue(TEXT("Tint"), Color ? *Color : FLinearColor::White);
						RoleMIDs.Add(Key, MID);
					}
				}
			}

			UStaticMeshComponent* BoxComp = NewObject<UStaticMeshComponent>(Owner);
			BoxComp->SetMobility(EComponentMobility::Movable);
			BoxComp->SetStaticMesh(CubeMesh);
			BoxComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			BoxComp->SetCastShadow(false);
			BoxComp->SetupAttachment(PartRoot);
			BoxComp->RegisterComponent();
			BoxComp->SetRelativeLocation(FVector(Box.Center.X * SX, Box.Center.Y, Box.Center.Z));
			BoxComp->SetRelativeRotation(MirrorRot(Box.Rotation, SX));
			// 引擎基础 Cube 是 100uu 边长
			BoxComp->SetRelativeScale3D(Box.Size / 100.0f);
			if (MID)
			{
				BoxComp->SetMaterial(0, MID);
			}
			Owner->AddInstanceComponent(BoxComp);
			Out.Boxes.Add(BoxComp);
			Out.MirrorBoxes.Add({BoxComp, Box.Center, Box.Rotation});
		}
	}

	return Out.Boxes.Num() > 0 || Out.Parts.Num() > 0;
}

bool URVArtRigComponent::Build(const FString& SpecName, USceneComponent* AttachParent, float ZOffset)
{
	Clear();

	AActor* Owner = GetOwner();
	if (!Owner || !AttachParent)
	{
		return false;
	}

	FRVArtSpec Spec;
	if (!RVArtLibrary::LoadSpec(SpecName, Spec))
	{
		return false;
	}

	FBuildOut Out;
	if (!BuildInto(Spec, AttachParent, FVector(0.0f, 0.0f, ZOffset), FRotator::ZeroRotator, FString(), Out))
	{
		return false;
	}

	RigRoot = Out.Root;
	PartRoots = Out.Parts;
	BoxComponents = Out.Boxes;
	MirrorParts = Out.MirrorParts;
	MirrorBoxes = Out.MirrorBoxes;
	for (const FRVArtPart& Part : Spec.Parts)
	{
		PartBaseRotation.Add(Part.Id, Part.Rotation);
	}

	FPaletteGroup Group;
	Group.Prefix = FString();
	Group.Palette = Spec.Palette;
	PaletteGroups.Add(Group);

	BaseRootLocation = FVector(0.0f, 0.0f, ZOffset);

	UE_LOG(LogRV, Display, TEXT("[RV] art rig '%s': %d parts, %d boxes"),
		*SpecName, Spec.Parts.Num(), BoxComponents.Num());
	return true;
}

void URVArtRigComponent::DetachSpec()
{
	for (UStaticMeshComponent* Box : AttachedBoxes)
	{
		if (IsValid(Box))
		{
			Box->DestroyComponent();
		}
	}
	AttachedBoxes.Reset();

	for (auto& Pair : AttachedParts)
	{
		if (IsValid(Pair.Value))
		{
			Pair.Value->DestroyComponent();
		}
	}
	AttachedParts.Reset();

	if (IsValid(AttachRoot))
	{
		AttachRoot->DestroyComponent();
	}
	AttachRoot = nullptr;
	AttachedTip = nullptr;
	AttachedBaseRotation.Reset();
	MirrorAttachedParts.Reset();
	MirrorAttachedBoxes.Reset();

	if (!AttachedSpecName.IsEmpty())
	{
		const FString Prefix = AttachedSpecName + TEXT(".");
		TArray<FName> DeadKeys;
		for (const auto& Pair : RoleMIDs)
		{
			if (Pair.Key.ToString().StartsWith(Prefix))
			{
				DeadKeys.Add(Pair.Key);
			}
		}
		for (const FName& Key : DeadKeys)
		{
			RoleMIDs.Remove(Key);
		}
		PaletteGroups.RemoveAll([this](const FPaletteGroup& G) { return G.Prefix == AttachedSpecName; });
	}

	AttachedParentId = NAME_None;
	AttachedSpecName.Empty();
	bTrailOpen = false;
	LastTrailTime = 0.0f;
}

bool URVArtRigComponent::AttachSpec(FName ParentPartId, const FString& SpecName, const FVector& Offset,
	const FRotator& Rotation)
{
	DetachSpec();

	USceneComponent* Parent = PartRoots.FindRef(ParentPartId);
	if (!GetOwner() || !Parent)
	{
		UE_LOG(LogRV, Error, TEXT("[RV] attach '%s': parent part '%s' not found"),
			*SpecName, *ParentPartId.ToString());
		return false;
	}

	FRVArtSpec Spec;
	if (!RVArtLibrary::LoadSpec(SpecName, Spec))
	{
		return false;
	}

	FBuildOut Out;
	if (!BuildInto(Spec, Parent, Offset, Rotation, SpecName, Out))
	{
		return false;
	}

	AttachRoot = Out.Root;
	AttachedParts = Out.Parts;
	AttachedBoxes = Out.Boxes;
	MirrorAttachedParts = Out.MirrorParts;
	MirrorAttachedBoxes = Out.MirrorBoxes;
	AttachedOffset = Offset;
	AttachedRotation = Rotation;
	for (const FRVArtPart& Part : Spec.Parts)
	{
		AttachedBaseRotation.Add(Part.Id, Part.Rotation);
	}

	FPaletteGroup Group;
	Group.Prefix = SpecName;
	Group.Palette = Spec.Palette;
	PaletteGroups.Add(Group);

	AttachedParentId = ParentPartId;
	AttachedSpecName = SpecName;
	// 部件表里叫 tip 的空部件就是刀尖，弧线打在它身上
	AttachedTip = AttachedParts.FindRef(TEXT("tip"));
	if (const FLinearColor* Glow = Spec.Palette.Find(TEXT("glow")))
	{
		AttachedTrailColor = *Glow;
	}

	UE_LOG(LogRV, Display, TEXT("[RV] attached '%s' to '%s': %d boxes, tip=%d"),
		*SpecName, *ParentPartId.ToString(), AttachedBoxes.Num(), AttachedTip ? 1 : 0);
	return true;
}

USceneComponent* URVArtRigComponent::FindPart(FName Id) const
{
	if (TObjectPtr<USceneComponent> const* Found = PartRoots.Find(Id))
	{
		return Found->Get();
	}
	if (TObjectPtr<USceneComponent> const* Found = AttachedParts.Find(Id))
	{
		return Found->Get();
	}
	return nullptr;
}

FRotator URVArtRigComponent::FindBaseRotation(FName Id) const
{
	if (const FRotator* Found = PartBaseRotation.Find(Id))
	{
		return *Found;
	}
	if (const FRotator* Found = AttachedBaseRotation.Find(Id))
	{
		return *Found;
	}
	return FRotator::ZeroRotator;
}

USceneComponent* URVArtRigComponent::GetPart(FName Id) const
{
	return FindPart(Id);
}

void URVArtRigComponent::SetPartPitch(FName Id, float Degrees)
{
	if (USceneComponent* Part = FindPart(Id))
	{
		// 动画是在部件的静止朝向之上叠加 pitch，不能把基础旋转冲掉。
		// 镜像时整体取反（pitch 和 yaw 都要反），否则面朝左会往后挥刀。
		const FRotator Base = FindBaseRotation(Id);
		const float SX = bMirrored ? -1.0f : 1.0f;
		Part->SetRelativeRotation(FRotator((Base.Pitch + Degrees) * SX, Base.Yaw * SX, Base.Roll));
		PartPitches.Add(Id, Degrees);
	}
}

float URVArtRigComponent::GetPartPitch(FName Id) const
{
	if (const USceneComponent* Part = FindPart(Id))
	{
		return Part->GetRelativeRotation().Pitch;
	}
	return 0.0f;
}

void URVArtRigComponent::SetRigPitch(float Degrees)
{
	RigPitch = Degrees;
	ApplyRigRotation();
}

void URVArtRigComponent::SetRigYaw(float Degrees)
{
	RigYaw = Degrees;
	ApplyRigRotation();
}

void URVArtRigComponent::ApplyRigRotation()
{
	if (RigRoot)
	{
		const float SX = bMirrored ? -1.0f : 1.0f;
		RigRoot->SetRelativeRotation(FRotator(RigPitch * SX, RigYaw * SX, 0.0f));
	}
}

void URVArtRigComponent::SetMirrored(bool bInMirrored)
{
	if (bMirrored == bInMirrored)
	{
		return;
	}
	bMirrored = bInMirrored;
	const float SX = bMirrored ? -1.0f : 1.0f;

	auto Reapply = [SX](const TArray<FMirroredPart>& Parts, const TArray<FMirroredBox>& Boxes)
	{
		for (const FMirroredPart& P : Parts)
		{
			if (IsValid(P.Comp))
			{
				P.Comp->SetRelativeLocation(FVector(P.Pivot.X * SX, P.Pivot.Y, P.Pivot.Z));
				P.Comp->SetRelativeRotation(MirrorRot(P.Rot, SX));
			}
		}
		for (const FMirroredBox& B : Boxes)
		{
			if (IsValid(B.Comp))
			{
				B.Comp->SetRelativeLocation(FVector(B.Center.X * SX, B.Center.Y, B.Center.Z));
				B.Comp->SetRelativeRotation(MirrorRot(B.Rot, SX));
			}
		}
	};

	Reapply(MirrorParts, MirrorBoxes);
	Reapply(MirrorAttachedParts, MirrorAttachedBoxes);

	if (IsValid(AttachRoot))
	{
		AttachRoot->SetRelativeLocation(
			FVector(AttachedOffset.X * SX, AttachedOffset.Y, AttachedOffset.Z));
		AttachRoot->SetRelativeRotation(MirrorRot(AttachedRotation, SX));
	}

	// 重放当前动画姿态：ApplyFacing 在 AnimateArt 之后才跑，不重放的话翻转那一帧手臂会回到静止位。
	const TArray<TPair<FName, float>> Saved = PartPitches.Array();
	for (const TPair<FName, float>& Pair : Saved)
	{
		SetPartPitch(Pair.Key, Pair.Value);
	}
	ApplyRigRotation();
}

void URVArtRigComponent::SetRoleColor(FName Role, const FLinearColor& Color)
{
	SetQualifiedRoleColor(FString(), Role, Color);
}

void URVArtRigComponent::SetFlash(float Amount, const FLinearColor& FlashColor)
{
	const float T = FMath::Clamp(Amount, 0.0f, 1.0f);
	for (const FPaletteGroup& Group : PaletteGroups)
	{
		for (const auto& Pair : Group.Palette)
		{
			SetQualifiedRoleColor(Group.Prefix, Pair.Key, FMath::Lerp(Pair.Value, FlashColor, T));
		}
	}
}

void URVArtRigComponent::SetDead(bool bInDead)
{
	if (bDead == bInDead)
	{
		return;   // 每帧都会调，不能反复重置倒地动画
	}
	bDead = bInDead;

	if (bDead)
	{
		for (const FPaletteGroup& Group : PaletteGroups)
		{
			for (const auto& Pair : Group.Palette)
			{
				SetQualifiedRoleColor(Group.Prefix, Pair.Key, Pair.Value * 0.18f);
			}
		}
		DeathAlpha = 0.0f;   // 倒地由 StepArt 在 0.25s 内推完
	}
	else
	{
		DeathAlpha = 0.0f;
		SetRigPitch(0.0f);
		SetFlash(0.0f);
	}
}

void URVArtRigComponent::TriggerHurt()
{
	RecoilTimer = RecoilTime;
}

void URVArtRigComponent::StepArt(float Dt)
{
	if (RecoilTimer > 0.0f)
	{
		RecoilTimer = FMath::Max(0.0f, RecoilTimer - Dt);
		// 正 pitch 让躯干往后仰（+X 是前）
		SetPartPitch(TEXT("torso"), RecoilDegrees * (RecoilTimer / RecoilTime));
	}

	if (bDead && DeathAlpha < 1.0f)
	{
		DeathAlpha = FMath::Min(1.0f, DeathAlpha + Dt / DeathTime);
		SetRigPitch(FMath::Lerp(0.0f, -90.0f, DeathAlpha));   // 往前倒
	}
}

void URVArtRigComponent::AnimateLocomotion(float Time, float Speed01, bool bAirborne, float VerticalVel,
	bool bRolling, float RollAlpha)
{
	if (bDead || !RigRoot)
	{
		return;
	}

	if (bRolling)
	{
		SetRigPitch(-RollAlpha * 360.0f);
		return;
	}
	SetRigPitch(0.0f);

	const float Phase = Time * 16.0f;
	float LegSwing = 0.0f;
	float ArmSwing = 0.0f;
	float Bob = 0.0f;

	if (bAirborne)
	{
		// 空中收腿：上升时蹬直，下落时蜷起来
		const float Tuck = FMath::Clamp(-VerticalVel / 1200.0f, -1.0f, 1.0f);
		LegSwing = 18.0f + Tuck * 14.0f;
		ArmSwing = -26.0f;
	}
	else
	{
		LegSwing = FMath::Sin(Phase) * 42.0f * Speed01;
		ArmSwing = -LegSwing * 0.55f;
		Bob = FMath::Abs(FMath::Cos(Phase)) * 3.0f * Speed01;
	}

	SetPartPitch(TEXT("legL"), LegSwing);
	SetPartPitch(TEXT("legR"), -LegSwing);
	SetPartPitch(TEXT("armL"), ArmSwing);
	SetPartPitch(TEXT("armR"), -ArmSwing);

	RigRoot->SetRelativeLocation(BaseRootLocation + FVector(0.0f, 0.0f, Bob));
}

void URVArtRigComponent::AnimateSwing(ERVWeaponPhase Phase, float PhaseTime,
	float WindupTime, float ActiveTime, float RecoveryTime)
{
	if (bDead)
	{
		return;
	}

	// 下垂的手臂（沿 -Z）转 pitch P 之后指向 (sin P, 0, -cos P)：
	// 负 pitch = 往后上方举刀，正 pitch = 往前下方劈。所以前摇是负的，出手是正的。
	float Pitch = 0.0f;
	switch (Phase)
	{
	case ERVWeaponPhase::Windup:
		Pitch = -110.0f * FMath::Clamp(PhaseTime / FMath::Max(0.01f, WindupTime), 0.0f, 1.0f);
		break;
	case ERVWeaponPhase::Active:
		Pitch = FMath::Lerp(-110.0f, 70.0f, FMath::Clamp(PhaseTime / FMath::Max(0.01f, ActiveTime), 0.0f, 1.0f));
		break;
	case ERVWeaponPhase::Recovery:
		Pitch = 70.0f * (1.0f - FMath::Clamp(PhaseTime / FMath::Max(0.01f, RecoveryTime), 0.0f, 1.0f));
		break;
	default:
		Pitch = 0.0f;
		break;
	}
	SetPartPitch(TEXT("armR"), Pitch);

	// 弧线：判定窗口内沿刀尖轨迹留一串渐隐方块
	if (Phase == ERVWeaponPhase::Active && IsValid(AttachedTip))
	{
		if (!bTrailOpen || PhaseTime - LastTrailTime >= 0.012f)
		{
			bTrailOpen = true;
			LastTrailTime = PhaseTime;
			RVFx::Trail(GetWorld(), AttachedTip->GetComponentLocation(), AttachedTrailColor);
		}
	}
	else
	{
		bTrailOpen = false;
		LastTrailTime = 0.0f;
	}
}
