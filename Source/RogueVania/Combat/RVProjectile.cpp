#include "Combat/RVProjectile.h"

#include "Art/RVArtRigComponent.h"
#include "Art/RVFxPool.h"
#include "CollisionShape.h"
#include "Combat/RVDamageable.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/OverlapResult.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "RogueVania.h"

namespace
{
	constexpr float RVProjectileFixedStep = 1.0f / 120.0f;
	/** 自转角速度（度/秒）。 */
	constexpr float RVProjectileSpin = 540.0f;
	/** 命中判定半边长（uu）。 */
	constexpr float RVProjectileHalfBox = 14.0f;
}

ARVProjectile::ARVProjectile()
{
	PrimaryActorTick.bCanEverTick = true;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Root->SetMobility(EComponentMobility::Movable);
	RootComponent = Root;

	ArtRig = CreateDefaultSubobject<URVArtRigComponent>(TEXT("ArtRig"));
}

void ARVProjectile::Init(const FVector& InVelocity, float InDamage, int32 InTeam, const FString& InSpecName)
{
	Velocity = InVelocity;
	Damage = InDamage;
	Team = InTeam;

	if (ArtRig && !ArtRig->GetBoxCount())
	{
		if (!ArtRig->Build(InSpecName, Root, 0.0f))
		{
			// 读不到 spec 就退化成一块纯色方块，投射物本身不能因为美术缺失而消失
			UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
			UMaterialInterface* BaseMat = LoadObject<UMaterialInterface>(
				nullptr, TEXT("/Game/Materials/M_RVFlat.M_RVFlat"));
			if (Cube)
			{
				UStaticMeshComponent* Box = NewObject<UStaticMeshComponent>(this);
				Box->SetMobility(EComponentMobility::Movable);
				Box->SetStaticMesh(Cube);
				Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				Box->SetCastShadow(false);
				Box->SetupAttachment(Root);
				Box->RegisterComponent();
				Box->SetRelativeScale3D(FVector(0.24f));
				AddInstanceComponent(Box);
				if (BaseMat)
				{
					if (UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(BaseMat, this))
					{
						MID->SetVectorParameterValue(TEXT("Tint"), FLinearColor(1.0f, 0.72f, 0.20f));
						Box->SetMaterial(0, MID);
					}
				}
			}
		}
	}
}

void ARVProjectile::BeginPlay()
{
	Super::BeginPlay();
}

void ARVProjectile::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (bExternallyStepped)
	{
		return;
	}

	Accumulator = FMath::Min(Accumulator + DeltaSeconds, 0.25f);
	int32 Steps = 0;
	while (Accumulator >= RVProjectileFixedStep && Steps < 16)
	{
		StepFixed(RVProjectileFixedStep);
		Accumulator -= RVProjectileFixedStep;
		++Steps;
		if (IsActorBeingDestroyed())
		{
			break;
		}
	}
}

void ARVProjectile::StepFixed(float Dt)
{
	UWorld* World = GetWorld();
	if (!World || IsActorBeingDestroyed())
	{
		return;
	}

	Age += Dt;
	if (Age > MaxLife)
	{
		Destroy();
		return;
	}

	const FVector Old = GetActorLocation();
	const FVector New = Old + Velocity * Dt;

	FCollisionQueryParams Params(SCENE_QUERY_STAT(RVProjectile), false, this);

	// 撞地形：只查 WorldStatic 物体类型 —— 装饰件无碰撞、角色胶囊是 Pawn，都不该拦子弹
	FCollisionObjectQueryParams ObjParams(ECC_WorldStatic);
	FHitResult Block;
	if (World->LineTraceSingleByObjectType(Block, Old, New, ObjParams, Params))
	{
		SetActorLocation(Block.ImpactPoint);
		Destroy();
		return;
	}

	SetActorLocation(New);

	SpinAngle += RVProjectileSpin * Dt;
	if (ArtRig)
	{
		ArtRig->SetRigYaw(SpinAngle);
		ArtRig->SetRigPitch(SpinAngle * 0.5f);
	}

	// 命中：和武器一样主动查重叠，不依赖物理事件
	const FCollisionShape Shape = FCollisionShape::MakeBox(FVector(RVProjectileHalfBox));
	TArray<FOverlapResult> Overlaps;
	if (!World->OverlapMultiByChannel(Overlaps, New, FQuat::Identity, ECC_Pawn, Shape, Params))
	{
		return;
	}

	for (const FOverlapResult& Overlap : Overlaps)
	{
		AActor* Other = Overlap.GetActor();
		IRVDamageable* Target = Other ? Cast<IRVDamageable>(Other) : nullptr;
		if (!Target || !Target->IsAlive() || Target->GetTeam() == Team)
		{
			continue;
		}

		const int32 Dir = (Velocity.X >= 0.0f) ? 1 : -1;
		FRVHitInfo Info;
		Info.Damage = Damage;
		Info.Knockback = 120.0f;
		Info.Dir = Dir;
		Info.SourceLocation = Old;
		Info.HitStop = 0.04f;
		Target->ReceiveHit(Info);

		RVFx::Sparks(World, New, static_cast<float>(Dir), 4);

		bHit = true;
		Destroy();
		return;
	}
}
