#include "Art/RVArtRigComponent.h"

#include "Art/RVArtTypes.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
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

	for (auto& Pair : PartRoots)
	{
		if (IsValid(Pair.Value))
		{
			Pair.Value->DestroyComponent();
		}
	}
	PartRoots.Reset();

	if (IsValid(RigRoot))
	{
		RigRoot->DestroyComponent();
		RigRoot = nullptr;
	}

	RoleMIDs.Reset();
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

	CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (!CubeMesh)
	{
		UE_LOG(LogRV, Error, TEXT("[RV] art rig: basic cube missing"));
		return false;
	}

	UMaterialInterface* BaseMat = LoadObject<UMaterialInterface>(
		nullptr, TEXT("/Game/Materials/M_RVFlat.M_RVFlat"));

	BasePalette = Spec.Palette;

	RigRoot = NewObject<USceneComponent>(Owner, TEXT("ArtRigRoot"));
	RigRoot->SetMobility(EComponentMobility::Movable);
	RigRoot->SetupAttachment(AttachParent);
	RigRoot->RegisterComponent();
	Owner->AddInstanceComponent(RigRoot);
	BaseRootLocation = FVector(0.0f, 0.0f, ZOffset);
	RigRoot->SetRelativeLocation(BaseRootLocation);

	// 先建所有部件枢轴（骨骼），再填方块 —— 部件表不保证父级一定排在前面
	for (const FRVArtPart& Part : Spec.Parts)
	{
		USceneComponent* ParentComp = RigRoot;
		if (!Part.Parent.IsNone())
		{
			if (TObjectPtr<USceneComponent>* Found = PartRoots.Find(Part.Parent))
			{
				ParentComp = Found->Get();
			}
		}

		USceneComponent* PartRoot = NewObject<USceneComponent>(Owner, Part.Id);
		PartRoot->SetMobility(EComponentMobility::Movable);
		PartRoot->SetupAttachment(ParentComp);
		PartRoot->RegisterComponent();
		PartRoot->SetRelativeLocation(Part.Pivot);
		Owner->AddInstanceComponent(PartRoot);
		PartRoots.Add(Part.Id, PartRoot);
	}

	for (const FRVArtPart& Part : Spec.Parts)
	{
		USceneComponent* PartRoot = PartRoots.FindRef(Part.Id);
		if (!PartRoot)
		{
			continue;
		}

		for (const FRVArtBox& Box : Part.Boxes)
		{
			const FName Role = Box.Role.IsNone() ? Part.ColorRole : Box.Role;

			TObjectPtr<UMaterialInstanceDynamic>* ExistingMID = RoleMIDs.Find(Role);
			UMaterialInstanceDynamic* MID = ExistingMID ? ExistingMID->Get() : nullptr;
			if (!MID && BaseMat)
			{
				MID = UMaterialInstanceDynamic::Create(BaseMat, Owner);
				if (MID)
				{
					const FLinearColor* Color = Spec.Palette.Find(Role);
					MID->SetVectorParameterValue(TEXT("Tint"), Color ? *Color : FLinearColor::White);
					RoleMIDs.Add(Role, MID);
				}
			}

			UStaticMeshComponent* BoxComp = NewObject<UStaticMeshComponent>(Owner);
			BoxComp->SetMobility(EComponentMobility::Movable);
			BoxComp->SetStaticMesh(CubeMesh);
			BoxComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			BoxComp->SetCastShadow(false);
			BoxComp->SetupAttachment(PartRoot);
			BoxComp->RegisterComponent();
			BoxComp->SetRelativeLocation(Box.Center);
			// 引擎基础 Cube 是 100uu 边长
			BoxComp->SetRelativeScale3D(Box.Size / 100.0f);
			if (MID)
			{
				BoxComp->SetMaterial(0, MID);
			}
			Owner->AddInstanceComponent(BoxComp);
			BoxComponents.Add(BoxComp);
		}
	}

	UE_LOG(LogRV, Display, TEXT("[RV] art rig '%s': %d parts, %d boxes"),
		*SpecName, Spec.Parts.Num(), BoxComponents.Num());
	return true;
}

USceneComponent* URVArtRigComponent::GetPart(FName Id) const
{
	return PartRoots.FindRef(Id);
}

void URVArtRigComponent::SetPartPitch(FName Id, float Degrees)
{
	if (USceneComponent* Part = PartRoots.FindRef(Id))
	{
		Part->SetRelativeRotation(FRotator(Degrees, 0.0f, 0.0f));
	}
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
		RigRoot->SetRelativeRotation(FRotator(RigPitch, RigYaw, 0.0f));
	}
}

void URVArtRigComponent::SetRoleColor(FName Role, const FLinearColor& Color)
{
	if (TObjectPtr<UMaterialInstanceDynamic>* Found = RoleMIDs.Find(Role))
	{
		if (*Found)
		{
			(*Found)->SetVectorParameterValue(TEXT("Tint"), Color);
		}
	}
}

void URVArtRigComponent::SetFlash(float Amount, const FLinearColor& FlashColor)
{
	const float T = FMath::Clamp(Amount, 0.0f, 1.0f);
	for (const auto& Pair : BasePalette)
	{
		const FLinearColor Target = Pair.Value;
		SetRoleColor(Pair.Key, FMath::Lerp(Target, FlashColor, T));
	}
}

void URVArtRigComponent::SetDead(bool bInDead)
{
	bDead = bInDead;
	if (bDead)
	{
		for (const auto& Pair : BasePalette)
		{
			SetRoleColor(Pair.Key, Pair.Value * 0.18f);
		}
		SetRigPitch(-90.0f);   // 往前倒
	}
	else
	{
		SetRigPitch(0.0f);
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

	// 侧视下绕 Y 轴：正 pitch 把下垂的手臂往后甩，负 pitch 往前挥
	float Pitch = 0.0f;
	switch (Phase)
	{
	case ERVWeaponPhase::Windup:
		Pitch = 110.0f * FMath::Clamp(PhaseTime / FMath::Max(0.01f, WindupTime), 0.0f, 1.0f);
		break;
	case ERVWeaponPhase::Active:
		Pitch = FMath::Lerp(110.0f, -70.0f, FMath::Clamp(PhaseTime / FMath::Max(0.01f, ActiveTime), 0.0f, 1.0f));
		break;
	case ERVWeaponPhase::Recovery:
		Pitch = -70.0f * (1.0f - FMath::Clamp(PhaseTime / FMath::Max(0.01f, RecoveryTime), 0.0f, 1.0f));
		break;
	default:
		Pitch = 0.0f;
		break;
	}
	SetPartPitch(TEXT("armR"), Pitch);
}
