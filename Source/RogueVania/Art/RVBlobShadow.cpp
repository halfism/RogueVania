#include "Art/RVBlobShadow.h"

#include "Art/RVArtMaterial.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "RogueVania.h"

URVBlobShadowComponent::URVBlobShadowComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
}

void URVBlobShadowComponent::BeginPlay()
{
	Super::BeginPlay();

	AActor* Owner = GetOwner();
	if (!Owner)
	{
		return;
	}

	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (!Cube)
	{
		return;
	}

	Plate = NewObject<UStaticMeshComponent>(Owner);
	Plate->SetMobility(EComponentMobility::Movable);
	Plate->SetStaticMesh(Cube);
	Plate->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Plate->SetCollisionProfileName(TEXT("NoCollision"));
	Plate->SetCastShadow(false);
	Plate->SetCanEverAffectNavigation(false);
	Plate->SetupAttachment(Owner->GetRootComponent());
	// 绝对变换：影子不跟着角色转、也不跟着缩放
	Plate->SetUsingAbsoluteLocation(true);
	Plate->SetUsingAbsoluteRotation(true);
	Plate->SetUsingAbsoluteScale(true);
	Plate->RegisterComponent();
	Owner->AddInstanceComponent(Plate);

	// 影子是自发光件里最暗的一块：必须平涂，带高光带会在脚下一条亮线。
	MID = RVArtMaterial::MakeFlat(Owner, FLinearColor(0.03f, 0.035f, 0.05f));
	if (MID)
	{
		Plate->SetMaterial(0, MID);
	}
	Plate->SetVisibility(false);
}

void URVBlobShadowComponent::TickComponent(float DeltaTime, ELevelTick TickType,
	FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	AActor* Owner = GetOwner();
	UWorld* World = GetWorld();
	if (!Owner || !World || !Plate)
	{
		return;
	}

	const FVector Loc = Owner->GetActorLocation();

	FCollisionQueryParams Params(SCENE_QUERY_STAT(RVBlobShadow), false, Owner);
	FCollisionObjectQueryParams ObjParams;
	ObjParams.AddObjectTypesToQuery(ECC_WorldStatic);   // 只认地形，角色胶囊和装饰件都不算

	FHitResult Hit;
	bHasGround = World->LineTraceSingleByObjectType(
		Hit, FVector(Loc.X, 0.0f, Loc.Z), FVector(Loc.X, 0.0f, Loc.Z - MaxDrop), ObjParams, Params);

	if (!bHasGround)
	{
		Plate->SetVisibility(false);
		return;
	}

	GroundZ = Hit.ImpactPoint.Z;

	float HalfHeight = 0.0f;
	if (const UCapsuleComponent* Capsule = Owner->FindComponentByClass<UCapsuleComponent>())
	{
		HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
	}
	const float Air = FMath::Max(0.0f, (Loc.Z - HalfHeight) - GroundZ);
	if (Air > HideAbove)
	{
		Plate->SetVisibility(false);
		return;
	}

	// 离地越高影子越小越淡（不透明没法淡，就靠缩小）
	const float Shrink = 1.0f - 0.5f * FMath::Clamp(Air / 400.0f, 0.0f, 1.0f);
	Plate->SetWorldScale3D(FVector(ShadowWidth * Shrink / 100.0f, 0.2f, ShadowHeight / 100.0f));
	Plate->SetWorldLocation(FVector(Loc.X, ShadowY, GroundZ));
	Plate->SetVisibility(true);
}
