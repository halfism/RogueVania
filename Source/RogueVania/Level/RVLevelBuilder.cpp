#include "Level/RVLevelBuilder.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "Level/RVRoomLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "RogueVania.h"
#include "UObject/ConstructorHelpers.h"

ARVLevelBuilder::ARVLevelBuilder()
{
	PrimaryActorTick.bCanEverTick = false;

	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
}

void ARVLevelBuilder::ClearLevel()
{
	for (AActor* Box : Boxes)
	{
		if (IsValid(Box))
		{
			Box->Destroy();
		}
	}
	Boxes.Reset();

	if (IsValid(Backdrop))
	{
		Backdrop->Destroy();
		Backdrop = nullptr;
	}
}

void ARVLevelBuilder::AddBox(const FVector& Center, const FVector& Size, bool bPlatform)
{
	UWorld* World = GetWorld();
	if (!World || !CubeMesh)
	{
		return;
	}

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AStaticMeshActor* Actor = World->SpawnActor<AStaticMeshActor>(
		AStaticMeshActor::StaticClass(), Center, FRotator::ZeroRotator, Params);
	if (!Actor)
	{
		return;
	}

	Actor->SetMobility(EComponentMobility::Movable);
	UStaticMeshComponent* Mesh = Actor->GetStaticMeshComponent();
	Mesh->SetStaticMesh(CubeMesh);
	Mesh->SetCollisionProfileName(TEXT("BlockAll"));
	Mesh->SetCastShadow(false);
	Mesh->SetCanEverAffectNavigation(false);
	// 引擎基础 Cube 是 100uu 边长
	Mesh->SetWorldScale3D(Size / 100.0f);
	Mesh->SetWorldLocation(Center);

	UMaterialInstanceDynamic* MID = bPlatform ? PlatformMID : SolidMID;
	if (MID)
	{
		Mesh->SetMaterial(0, MID);
	}

	Boxes.Add(Actor);
}

void ARVLevelBuilder::BuildLevel(const FRVLevelLayout& Layout)
{
	ClearLevel();

	CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (!CubeMesh)
	{
		UE_LOG(LogRV, Error, TEXT("[RV] basic cube not found"));
		return;
	}

	UMaterialInterface* BaseMat = LoadObject<UMaterialInterface>(
		nullptr, TEXT("/Game/Materials/M_RVFlat.M_RVFlat"));
	if (BaseMat)
	{
		SolidMID = UMaterialInstanceDynamic::Create(BaseMat, this);
		if (SolidMID)
		{
			SolidMID->SetVectorParameterValue(TEXT("Tint"), FLinearColor(0.20f, 0.23f, 0.29f));
		}
		PlatformMID = UMaterialInstanceDynamic::Create(BaseMat, this);
		if (PlatformMID)
		{
			PlatformMID->SetVectorParameterValue(TEXT("Tint"), FLinearColor(0.40f, 0.45f, 0.55f));
		}
		BackdropMID = UMaterialInstanceDynamic::Create(BaseMat, this);
		if (BackdropMID)
		{
			BackdropMID->SetVectorParameterValue(TEXT("Tint"), FLinearColor(0.055f, 0.065f, 0.09f));
		}
	}

	for (const FRVRoomPlacement& Placement : Layout.Rooms)
	{
		if (RVRoomLibrary::Chunks().IsValidIndex(Placement.ChunkIndex))
		{
			BuildRoom(Placement);
		}
	}

	SpawnBackdrop(Layout);

	UE_LOG(LogRV, Display, TEXT("[RV] level built: %d rooms, %d boxes"),
		Layout.Rooms.Num(), Boxes.Num());
}

void ARVLevelBuilder::SpawnBackdrop(const FRVLevelLayout& Layout)
{
	UWorld* World = GetWorld();
	if (!World || !CubeMesh)
	{
		return;
	}

	const float MinX = Layout.Min.X * RV_CELL_SIZE;
	const float MaxX = Layout.Max.X * RV_CELL_SIZE;
	const float MinZ = Layout.Min.Y * RV_CELL_SIZE;
	const float MaxZ = Layout.Max.Y * RV_CELL_SIZE;

	// 放在地形后面（世界 +Y 方向），一块整板。没有它，房间内部和"关卡外"
	// 都是纯黑，门洞根本读不出来。
	const FVector Center((MinX + MaxX) * 0.5f, 600.0f, (MinZ + MaxZ) * 0.5f);
	const FVector Size(MaxX - MinX + 900.0f, 20.0f, MaxZ - MinZ + 900.0f);

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AStaticMeshActor* Actor = World->SpawnActor<AStaticMeshActor>(
		AStaticMeshActor::StaticClass(), Center, FRotator::ZeroRotator, Params);
	if (!Actor)
	{
		return;
	}

	Actor->SetMobility(EComponentMobility::Movable);
	UStaticMeshComponent* Mesh = Actor->GetStaticMeshComponent();
	Mesh->SetStaticMesh(CubeMesh);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetCastShadow(false);
	Mesh->SetWorldScale3D(Size / 100.0f);
	Mesh->SetWorldLocation(Center);
	if (BackdropMID)
	{
		Mesh->SetMaterial(0, BackdropMID);
	}
	Backdrop = Actor;
}

void ARVLevelBuilder::BuildRoom(const FRVRoomPlacement& Placement)
{
	const FRVRoomChunk& Chunk = RVRoomLibrary::Chunks()[Placement.ChunkIndex];
	const FVector RoomOrigin(
		Placement.Origin.X * RV_CELL_SIZE,
		0.0f,
		Placement.Origin.Y * RV_CELL_SIZE);

	for (int32 Y = 0; Y < Chunk.Height; ++Y)
	{
		int32 X = 0;
		while (X < Chunk.Width)
		{
			const uint8 Cell = Chunk.CellAt(X, Y);

			if (Cell == static_cast<uint8>(ERVCell::Solid))
			{
				const int32 Start = X;
				while (X < Chunk.Width && Chunk.CellAt(X, Y) == static_cast<uint8>(ERVCell::Solid))
				{
					++X;
				}
				const int32 RunLength = X - Start;
				const FVector Center = RoomOrigin + FVector(
					(Start + RunLength * 0.5f) * RV_CELL_SIZE,
					0.0f,
					(Y + 0.5f) * RV_CELL_SIZE);
				AddBox(Center, FVector(RunLength * RV_CELL_SIZE, Depth, RV_CELL_SIZE), false);
			}
			else if (Cell == static_cast<uint8>(ERVCell::Platform))
			{
				const int32 Start = X;
				while (X < Chunk.Width && Chunk.CellAt(X, Y) == static_cast<uint8>(ERVCell::Platform))
				{
					++X;
				}
				const int32 RunLength = X - Start;
				// 薄板贴着格子顶部，占 20uu
				const FVector Center = RoomOrigin + FVector(
					(Start + RunLength * 0.5f) * RV_CELL_SIZE,
					0.0f,
					Y * RV_CELL_SIZE + RV_CELL_SIZE - 10.0f);
				AddBox(Center, FVector(RunLength * RV_CELL_SIZE, Depth, 20.0f), true);
			}
			else
			{
				++X;
			}
		}
	}
}
