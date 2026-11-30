#include "Combat/RVDummy.h"

#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/RVGameMode.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "RogueVania.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	constexpr float RVDummyRadius = 30.0f;
	constexpr float RVDummyHalfHeight = 60.0f;
}

ARVDummy::ARVDummy()
{
	PrimaryActorTick.bCanEverTick = true;

	Capsule = CreateDefaultSubobject<UCapsuleComponent>(TEXT("Capsule"));
	Capsule->InitCapsuleSize(RVDummyRadius, RVDummyHalfHeight);
	Capsule->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Capsule->SetCollisionObjectType(ECC_Pawn);
	Capsule->SetCollisionResponseToAllChannels(ECR_Block);
	Capsule->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	Capsule->SetSimulatePhysics(false);
	Capsule->SetMobility(EComponentMobility::Movable);
	RootComponent = Capsule;

	VisualRoot = CreateDefaultSubobject<USceneComponent>(TEXT("VisualRoot"));
	VisualRoot->SetupAttachment(Capsule);
	VisualRoot->SetMobility(EComponentMobility::Movable);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));

	Body = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Body"));
	Body->SetupAttachment(VisualRoot);
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Body->SetCastShadow(false);
	Body->SetMobility(EComponentMobility::Movable);
	if (CubeFinder.Succeeded())
	{
		Body->SetStaticMesh(CubeFinder.Object);
	}
	// 60 x 60 x 120，和胶囊对齐
	Body->SetRelativeScale3D(FVector(0.60f, 0.60f, 1.20f));

	Head = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Head"));
	Head->SetupAttachment(VisualRoot);
	Head->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Head->SetCastShadow(false);
	Head->SetMobility(EComponentMobility::Movable);
	if (CubeFinder.Succeeded())
	{
		Head->SetStaticMesh(CubeFinder.Object);
	}
	// 顶上一个小方块，让"中了"和"朝哪边"都能一眼看出来
	Head->SetRelativeScale3D(FVector(0.34f, 0.34f, 0.24f));
	Head->SetRelativeLocation(FVector(0.0f, 0.0f, 48.0f));
}

void ARVDummy::BeginPlay()
{
	Super::BeginPlay();

	Health = MaxHealth;
	LastDamage = 0.0f;
	HitCount = 0;

	UMaterialInterface* BaseMat = LoadObject<UMaterialInterface>(
		nullptr, TEXT("/Game/Materials/M_RVFlat.M_RVFlat"));
	if (BaseMat)
	{
		BodyMID = UMaterialInstanceDynamic::Create(BaseMat, this);
		if (BodyMID)
		{
			BodyMID->SetVectorParameterValue(TEXT("Tint"), BaseColor);
			Body->SetMaterial(0, BodyMID);
			Head->SetMaterial(0, BodyMID);
		}
	}
}

void ARVDummy::ResetDummy()
{
	Health = MaxHealth;
	LastDamage = 0.0f;
	HitCount = 0;
	LastKnockDir = 0;
	FlashTimer = 0.0f;
	KnockOffset = 0.0f;
	KnockVelocity = 0.0f;
	if (BodyMID)
	{
		BodyMID->SetVectorParameterValue(TEXT("Tint"), BaseColor);
	}
}

void ARVDummy::ReceiveHit(const FRVHitInfo& Info)
{
	Health = FMath::Max(0.0f, Health - Info.Damage);
	LastDamage = Info.Damage;
	LastKnockDir = Info.Dir;
	++HitCount;

	FlashTimer = 0.12f;
	if (BodyMID)
	{
		BodyMID->SetVectorParameterValue(TEXT("Tint"), FLinearColor::White);
	}

	// 受击只做视觉位移，不动胶囊 —— 否则玩家会被推开的木桩顶来顶去。
	KnockVelocity = static_cast<float>(Info.Dir) * Info.Knockback * 6.0f;

	if (ARVGameMode* GM = Cast<ARVGameMode>(GetWorld() ? GetWorld()->GetAuthGameMode() : nullptr))
	{
		GM->TriggerHitStop(Info.HitStop, 0.06f);
		GM->AddDamageNumber(GetActorLocation() + FVector(0.0f, 0.0f, 40.0f), Info.Damage, Info.bCrit);
	}

	UE_LOG(LogRV, Verbose, TEXT("[RV] dummy hit dmg=%.1f hp=%.1f knock=%d"), Info.Damage, Health, Info.Dir);
}

void ARVDummy::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (FlashTimer > 0.0f)
	{
		FlashTimer -= DeltaSeconds;
		if (FlashTimer <= 0.0f && BodyMID)
		{
			BodyMID->SetVectorParameterValue(TEXT("Tint"), BaseColor);
		}
	}

	if (!FMath::IsNearlyZero(KnockVelocity) || !FMath::IsNearlyZero(KnockOffset))
	{
		KnockVelocity = FMath::FInterpTo(KnockVelocity, 0.0f, DeltaSeconds, 14.0f);
		KnockOffset = FMath::Clamp(KnockOffset + KnockVelocity * DeltaSeconds, -26.0f, 26.0f);
		if (VisualRoot)
		{
			VisualRoot->SetRelativeLocation(FVector(KnockOffset, 0.0f, 0.0f));
		}
	}
}
