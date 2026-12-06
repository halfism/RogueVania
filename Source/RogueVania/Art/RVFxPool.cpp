#include "Art/RVFxPool.h"

#include "Art/RVArtMaterial.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Core/RVGameMode.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "RogueVania.h"

ARVFxPool::ARVFxPool()
{
	PrimaryActorTick.bCanEverTick = false;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Root->SetMobility(EComponentMobility::Movable);
	RootComponent = Root;

	Data.SetNum(Capacity);
}

int32 ARVFxPool::SpawnBox(const FVector& Pos, const FVector& Velocity, const FVector& Size,
	const FLinearColor& Color, float Life)
{
	if (!CubeMesh)
	{
		CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	}
	if (!BaseMat)
	{
		// 弧线/火花是自发光特效：必须平涂，带高光带会变成带描边的碎片。
		BaseMat = RVArtMaterial::Flat();
	}
	if (!CubeMesh || !BaseMat || Life <= 0.0f)
	{
		return -1;
	}

	// 轮转复用：池满了就覆盖最老的那个，总量永远有上限。
	const int32 Slot = NextSlot;
	NextSlot = (NextSlot + 1) % Capacity;

	if (!Comps.IsValidIndex(Slot))
	{
		Comps.SetNum(Capacity);
		MIDs.SetNum(Capacity);
	}

	UStaticMeshComponent* Comp = Comps[Slot];
	if (!IsValid(Comp))
	{
		Comp = NewObject<UStaticMeshComponent>(this);
		Comp->SetMobility(EComponentMobility::Movable);
		Comp->SetStaticMesh(CubeMesh);
		Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Comp->SetCastShadow(false);
		Comp->SetupAttachment(Root);
		Comp->SetAbsolute(true, true, true);
		Comp->RegisterComponent();
		AddInstanceComponent(Comp);
		Comps[Slot] = Comp;
	}

	UMaterialInstanceDynamic* MID = MIDs[Slot];
	if (!IsValid(MID))
	{
		MID = UMaterialInstanceDynamic::Create(BaseMat, this);
		MIDs[Slot] = MID;
	}
	if (MID)
	{
		MID->SetVectorParameterValue(TEXT("Tint"), Color);
		Comp->SetMaterial(0, MID);
	}

	Comp->SetWorldLocation(Pos);
	Comp->SetWorldScale3D(Size / 100.0f);
	Comp->SetVisibility(true);

	FSlotData& D = Data[Slot];
	D.Velocity = Velocity;
	D.BaseSize = Size;
	D.Life = Life;
	D.MaxLife = Life;

	++TotalSpawned;
	return Slot;
}

void ARVFxPool::StepFx(float Dt)
{
	for (int32 Slot = 0; Slot < Data.Num(); ++Slot)
	{
		FSlotData& D = Data[Slot];
		if (D.Life <= 0.0f)
		{
			continue;
		}

		D.Life -= Dt;
		UStaticMeshComponent* Comp = Comps.IsValidIndex(Slot) ? Comps[Slot].Get() : nullptr;
		if (!IsValid(Comp))
		{
			D.Life = 0.0f;
			continue;
		}

		if (D.Life <= 0.0f)
		{
			D.Life = 0.0f;
			Comp->SetVisibility(false);
			continue;
		}

		const float T = D.Life / D.MaxLife;
		Comp->SetWorldLocation(Comp->GetComponentLocation() + D.Velocity * Dt);
		Comp->SetWorldScale3D(D.BaseSize * FMath::Max(0.15f, T) / 100.0f);
	}
}

void ARVFxPool::ClearAll()
{
	for (int32 Slot = 0; Slot < Data.Num(); ++Slot)
	{
		Data[Slot].Life = 0.0f;
		if (Comps.IsValidIndex(Slot) && IsValid(Comps[Slot]))
		{
			Comps[Slot]->SetVisibility(false);
		}
	}
}

int32 ARVFxPool::GetLiveCount() const
{
	int32 Live = 0;
	for (const FSlotData& D : Data)
	{
		if (D.Life > 0.0f)
		{
			++Live;
		}
	}
	return Live;
}

ARVFxPool* RVFx::Pool(UWorld* World)
{
	if (!World)
	{
		return nullptr;
	}
	if (ARVGameMode* GM = Cast<ARVGameMode>(World->GetAuthGameMode()))
	{
		return GM->GetFxPool();
	}
	return nullptr;
}

void RVFx::Sparks(UWorld* World, const FVector& Pos, float Dir, int32 Count)
{
	ARVFxPool* Pool = RVFx::Pool(World);
	if (!Pool || Count <= 0)
	{
		return;
	}

	for (int32 i = 0; i < Count; ++i)
	{
		// 确定性角度：同一帧位置可复现，截图对比才有意义。
		const float T = (Count > 1) ? static_cast<float>(i) / static_cast<float>(Count - 1) : 0.5f;
		const float Angle = FMath::DegreesToRadians(FMath::Lerp(-65.0f, 65.0f, T));
		const float Speed = 260.0f + 180.0f * static_cast<float>((i * 37) % 5) / 4.0f;
		const FVector Velocity(
			FMath::Cos(Angle) * Speed * FMath::Sign(Dir), 0.0f, FMath::Sin(Angle) * Speed);
		const FLinearColor Color = (i % 2 == 0)
			? FLinearColor(1.0f, 0.92f, 0.55f)
			: FLinearColor::White;
		Pool->SpawnBox(Pos, Velocity, FVector(8.0f, 8.0f, 8.0f), Color, 0.16f);
	}
}

void RVFx::Trail(UWorld* World, const FVector& Pos, const FLinearColor& Color)
{
	if (ARVFxPool* Pool = RVFx::Pool(World))
	{
		Pool->SpawnBox(Pos, FVector::ZeroVector, FVector(10.0f, 10.0f, 10.0f), Color, 0.10f);
	}
}

void RVFx::Dust(UWorld* World, const FVector& Feet, int32 Count, float Spread)
{
	ARVFxPool* Pool = RVFx::Pool(World);
	if (!Pool || Count <= 0)
	{
		return;
	}

	// 尘土的线性值由 sRGB (126,116,100) 反推：比地形表层（92,102,130）更暖更暗。
	const FLinearColor DustColor(0.209f, 0.207f, 0.128f);

	for (int32 i = 0; i < Count; ++i)
	{
		const float Side = (i % 2 == 0) ? -1.0f : 1.0f;
		const float Speed = (90.0f + 40.0f * static_cast<float>((i * 5) % 3)) * Spread;
		const float Rise = 70.0f + 30.0f * static_cast<float>((i * 7) % 3);
		const float Size = 11.0f + 4.0f * static_cast<float>(i % 3);

		Pool->SpawnBox(
			Feet + FVector(Side * 6.0f, 0.0f, 5.0f),
			FVector(Side * Speed, 0.0f, Rise),
			FVector(Size, Size, Size),
			DustColor,
			0.24f);
	}
}

void RVFx::Ghost(UWorld* World, const FVector& Feet, int32 Facing)
{
	ARVFxPool* Pool = RVFx::Pool(World);
	if (!Pool)
	{
		return;
	}

	// sRGB (130,60,26)：玩家橙压两档，暗到只留剪影，又还能在近黑背景上看见。
	const FLinearColor GhostColor(0.223f, 0.045f, 0.012f);
	const float Dir = (Facing >= 0) ? 1.0f : -1.0f;

	// 拖尾偏在身后：读起来是"从哪边滚过来的"。
	// 翻滚是"团成一团"的姿态，所以残影做成低矮的宽块（总高约 110uu，站姿是 200uu），
	// 而不是站姿的三段 —— 三段在 4uu/px 下宽度只差 1px，会看成一排骨柱。
	const FVector Back = Feet + FVector(-Dir * 10.0f, 0.0f, 0.0f);
	Pool->SpawnBox(Back + FVector(0.0f, 0.0f, 44.0f),
		FVector::ZeroVector, FVector(46.0f, 26.0f, 80.0f), GhostColor, 0.16f);
	Pool->SpawnBox(Back + FVector(0.0f, 0.0f, 96.0f),
		FVector::ZeroVector, FVector(30.0f, 24.0f, 28.0f), GhostColor, 0.16f);
}
