#include "Level/RVLevelBuilder.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "Level/RVRoomLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "RogueVania.h"

namespace
{
	/** 该格往上连续实心多少格（0 = 顶面暴露在空气里）。 */
	int32 DepthAbove(const FRVRoomChunk& Chunk, int32 X, int32 Y)
	{
		int32 D = 0;
		for (int32 YY = Y + 1; YY < Chunk.Height; ++YY)
		{
			if (!Chunk.IsSolid(X, YY))
			{
				break;
			}
			++D;
		}
		return D;
	}
}

ARVLevelBuilder::ARVLevelBuilder()
{
	PrimaryActorTick.bCanEverTick = false;

	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
}

void ARVLevelBuilder::ClearLevel()
{
	auto DestroyAll = [](TArray<TObjectPtr<AActor>>& List)
	{
		for (AActor* Actor : List)
		{
			if (IsValid(Actor))
			{
				Actor->Destroy();
			}
		}
		List.Reset();
	};

	DestroyAll(Boxes);
	DestroyAll(Decos);
	DestroyAll(ParallaxLayers);
	ParallaxFactors.Reset();
	ParallaxBaseX.Reset();

	if (IsValid(Backdrop))
	{
		Backdrop->Destroy();
		Backdrop = nullptr;
	}
}

UMaterialInstanceDynamic* ARVLevelBuilder::MakeMID(const FLinearColor& Color)
{
	UMaterialInterface* BaseMat = LoadObject<UMaterialInterface>(
		nullptr, TEXT("/Game/Materials/M_RVFlat.M_RVFlat"));
	if (!BaseMat)
	{
		return nullptr;
	}
	UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(BaseMat, this);
	if (MID)
	{
		MID->SetVectorParameterValue(TEXT("Tint"), Color);
	}
	return MID;
}

void ARVLevelBuilder::AddBox(const FVector& Center, const FVector& Size, UMaterialInstanceDynamic* MID)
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

	if (MID)
	{
		Mesh->SetMaterial(0, MID);
	}

	Boxes.Add(Actor);
}

void ARVLevelBuilder::AddDeco(const FVector& Center, const FVector& Size, UMaterialInstanceDynamic* MID,
	AActor* Parent)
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
	// 装饰件**永远无碰撞**：M2 的木桩带碰撞，把 M1 探针的跳跃路线挡了。
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetCollisionProfileName(TEXT("NoCollision"));
	Mesh->SetCastShadow(false);
	Mesh->SetCanEverAffectNavigation(false);
	Mesh->SetWorldScale3D(Size / 100.0f);
	Mesh->SetWorldLocation(Center);

	if (MID)
	{
		Mesh->SetMaterial(0, MID);
	}

	if (Parent)
	{
		Actor->AttachToActor(Parent, FAttachmentTransformRules::KeepWorldTransform);
	}

	Decos.Add(Actor);
}

void ARVLevelBuilder::BuildLevel(const FRVLevelLayout& Layout)
{
	ClearLevel();

	bNoDeco = FParse::Param(FCommandLine::Get(), TEXT("rvnodeco"));
	bFlatTerrain = FParse::Param(FCommandLine::Get(), TEXT("rvflat"));

	CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (!CubeMesh)
	{
		UE_LOG(LogRV, Error, TEXT("[RV] basic cube not found"));
		return;
	}

	// 地形四档：表层 / 岩体 / 深层 / 薄板。验收要求地形主色 <= 4 种。
	SurfaceMID = MakeMID(FLinearColor(0.40f, 0.45f, 0.55f));
	BodyMID = MakeMID(FLinearColor(0.22f, 0.26f, 0.33f));
	DeepMID = MakeMID(FLinearColor(0.12f, 0.14f, 0.20f));
	PlatformMID = MakeMID(FLinearColor(0.52f, 0.58f, 0.70f));
	if (bFlatTerrain)
	{
		// -rvflat：全部退回同一色，用来和分层效果对比
		BodyMID = SurfaceMID;
		DeepMID = SurfaceMID;
	}

	BackdropMID = MakeMID(FLinearColor(0.055f, 0.065f, 0.09f));
	PipeMID = MakeMID(FLinearColor(0.14f, 0.30f, 0.34f));
	RubbleMID = MakeMID(FLinearColor(0.30f, 0.33f, 0.41f));
	ChainMID = MakeMID(FLinearColor(0.24f, 0.26f, 0.32f));
	FlameMID = MakeMID(FLinearColor(0.95f, 0.55f, 0.12f));
	DoorMID = MakeMID(FLinearColor(0.10f, 0.075f, 0.065f));
	FrameMID = MakeMID(FLinearColor(0.46f, 0.38f, 0.28f));
	// 视差层用偏紫的暗色：地形是灰蓝，背景柱如果也用灰蓝就跟深层岩体分不开了
	// （第一版 MidMID 和 DeepMID 同值，两层背景和深层地形渲染出来一模一样）。
	FarMID = MakeMID(FLinearColor(0.070f, 0.060f, 0.130f));
	MidMID = MakeMID(FLinearColor(0.100f, 0.090f, 0.190f));

	for (const FRVRoomPlacement& Placement : Layout.Rooms)
	{
		if (RVRoomLibrary::Chunks().IsValidIndex(Placement.ChunkIndex))
		{
			BuildRoom(Placement);
		}
	}

	SpawnBackdrop(Layout);
	if (!bNoDeco)
	{
		SpawnParallax(Layout);
	}

	UE_LOG(LogRV, Display, TEXT("[RV] level built: %d rooms, %d boxes, %d decos, %d parallax layers%s"),
		Layout.Rooms.Num(), Boxes.Num(), Decos.Num(), ParallaxLayers.Num(),
		bNoDeco ? TEXT(" (deco off)") : TEXT(""));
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

void ARVLevelBuilder::SpawnParallax(const FRVLevelLayout& Layout)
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
	const float HalfView = 960.0f;   // 1920uu 视野的一半

	// 相机 X 的活动范围（关卡两端各留一点余量）
	const float CamMin = MinX - 500.0f;
	const float CamMax = MaxX + 500.0f;

	FRandomStream Rng(Layout.Seed * 7919 + 13);

	struct FLayer
	{
		float Factor;
		float Y;
		float Spacing;
		float MinW;
		float MaxW;
		UMaterialInstanceDynamic* MID;
	};
	const FLayer LayerDefs[] = {
		{ 0.75f, 520.0f, 520.0f, 140.0f, 260.0f, FarMID },
		{ 0.50f, 420.0f, 760.0f, 100.0f, 200.0f, MidMID },
	};

	for (const FLayer& L : LayerDefs)
	{
		// 相机在 CamX 时，这一层的可见窗口是 [CamX*(1-f) - 半视野, CamX*(1-f) + 半视野]。
		// 相机走完整个关卡，窗口并集就是下面这段 —— 柱子必须铺满它。
		const float From = CamMin * (1.0f - L.Factor) - HalfView;
		const float To = CamMax * (1.0f - L.Factor) + HalfView;

		AActor* Parent = nullptr;
		float X = From;
		while (X < To)
		{
			const float W = Rng.FRandRange(L.MinW, L.MaxW);
			const float H = Rng.FRandRange(0.45f, 1.0f) * (MaxZ - MinZ + 400.0f);
			// 柱子底边对齐关卡最低点：再往下就会从地板底下露出来，像房间悬空
			const float Z = MinZ + H * 0.5f;
			const FVector Center(X + W * 0.5f, L.Y, Z);
			AddDeco(Center, FVector(W, 20.0f, H), L.MID, Parent);
			if (!Parent)
			{
				// 这一层的第一个柱子当父节点，之后整层只挪它一个
				Parent = Decos.Last();
				ParallaxLayers.Add(Parent);
				ParallaxFactors.Add(L.Factor);
				ParallaxBaseX.Add(Parent->GetActorLocation().X);
			}
			X += L.Spacing + Rng.FRandRange(-120.0f, 120.0f);
		}
	}
}

void ARVLevelBuilder::UpdateParallax(float CameraX)
{
	for (int32 i = 0; i < ParallaxLayers.Num(); ++i)
	{
		if (AActor* Layer = ParallaxLayers[i])
		{
			// 偏移吸附到 4uu 网格：视差层每走整数个像素，画面才不会闪。
			const float Offset = FMath::GridSnap(CameraX * ParallaxFactors[i], 4.0f);
			FVector Loc = Layer->GetActorLocation();
			Loc.X = ParallaxBaseX[i] + Offset;
			Layer->SetActorLocation(Loc);
		}
	}
}

float ARVLevelBuilder::GetParallaxFactor(int32 Index) const
{
	return ParallaxFactors.IsValidIndex(Index) ? ParallaxFactors[Index] : 0.0f;
}

bool ARVLevelBuilder::AllDecosNoCollision() const
{
	for (const AActor* Actor : Decos)
	{
		if (!IsValid(Actor))
		{
			continue;
		}
		const UStaticMeshComponent* Mesh = Actor->FindComponentByClass<UStaticMeshComponent>();
		if (Mesh && Mesh->GetCollisionEnabled() != ECollisionEnabled::NoCollision)
		{
			return false;
		}
	}
	return true;
}

void ARVLevelBuilder::SpawnDoorFrames(const FRVRoomChunk& Chunk, const FVector& RoomOrigin)
{
	// 只给**右门**画门框：房间是左→右串起来的，每个接缝正好是「上一块的右门 + 下一块的左门」，
	// 两个门列在世界坐标上紧挨着（各 100uu）。两边都画会拼成一个 200uu 的整块，门洞反而读不出来。
	for (const FRVDoorway& Door : Chunk.Doors)
	{
		if (Door.Side != ERVDoorSide::Right)
		{
			continue;
		}

		// 接缝中心 = 本房间右边界
		const float SeamX = RoomOrigin.X + Chunk.Width * RV_CELL_SIZE;
		const float DoorH = Door.Height * RV_CELL_SIZE;
		const float DoorZ = RoomOrigin.Z + (Door.Y + Door.Height * 0.5f) * RV_CELL_SIZE;
		const float TopZ = RoomOrigin.Z + (Door.Y + Door.Height) * RV_CELL_SIZE;
		const float HalfW = RV_CELL_SIZE;   // 盖住左右两个门列

		// 门洞背板：贴在房间后沿，侧视下把门洞填成一块暗色拱
		AddDeco(FVector(SeamX, Depth * 0.5f - 30.0f, DoorZ),
			FVector(HalfW * 2.0f, 40.0f, DoorH), DoorMID);

		// 门楣
		AddDeco(FVector(SeamX, Depth * 0.5f - 40.0f, TopZ - 10.0f),
			FVector(HalfW * 2.0f + 24.0f, 60.0f, 20.0f), FrameMID);

		// 两侧立柱
		AddDeco(FVector(SeamX - HalfW + 8.0f, Depth * 0.5f - 45.0f, DoorZ),
			FVector(16.0f, 50.0f, DoorH), FrameMID);
		AddDeco(FVector(SeamX + HalfW - 8.0f, Depth * 0.5f - 45.0f, DoorZ),
			FVector(16.0f, 50.0f, DoorH), FrameMID);
	}
}

void ARVLevelBuilder::SpawnDecorations(const FRVRoomChunk& Chunk, const FVector& RoomOrigin)
{
	for (const FRVDecoration& Deco : Chunk.Decorations)
	{
		const float CellX = RoomOrigin.X + (Deco.X + 0.5f) * RV_CELL_SIZE;
		const float CellZ = RoomOrigin.Z + Deco.Y * RV_CELL_SIZE;   // 这一格的底面

		switch (Deco.Kind)
		{
		case ERVDeco::Pipe:
			// 横管：贴后墙走，不占玩法平面
			AddDeco(FVector(CellX, Depth * 0.5f - 60.0f, CellZ + 50.0f),
				FVector(RV_CELL_SIZE, 28.0f, 28.0f), PipeMID);
			AddDeco(FVector(CellX, Depth * 0.5f - 62.0f, CellZ + 50.0f),
				FVector(20.0f, 36.0f, 40.0f), ChainMID);   // 法兰
			break;

		case ERVDeco::Rubble:
			// 碎石：两块大小不一的石头蹲在地板上
			AddDeco(FVector(CellX - 14.0f, Depth * 0.5f - 90.0f, CellZ + 12.0f),
				FVector(36.0f, 30.0f, 24.0f), RubbleMID);
			AddDeco(FVector(CellX + 20.0f, Depth * 0.5f - 90.0f, CellZ + 8.0f),
				FVector(24.0f, 26.0f, 16.0f), RubbleMID);
			break;

		case ERVDeco::Torch:
			// 墙上的火把：深色支架 + 一团火
			AddDeco(FVector(CellX, Depth * 0.5f - 70.0f, CellZ + 40.0f),
				FVector(12.0f, 20.0f, 40.0f), ChainMID);
			AddDeco(FVector(CellX, Depth * 0.5f - 72.0f, CellZ + 70.0f),
				FVector(20.0f, 20.0f, 24.0f), FlameMID);
			break;

		case ERVDeco::Chain:
			// 从天花板垂下来的锁链
			AddDeco(FVector(CellX, Depth * 0.5f - 80.0f, CellZ + RV_CELL_SIZE - 44.0f),
				FVector(10.0f, 10.0f, 88.0f), ChainMID);
			break;
		}
	}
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

				// 分层配色：这一行里最浅的埋深决定整条 box 的档位。
				// 埋深 0（顶面露在空气里）= 表层；1~2 = 岩体；更深 = 深层。
				int32 MinDepth = INT32_MAX;
				for (int32 i = Start; i < Start + RunLength; ++i)
				{
					MinDepth = FMath::Min(MinDepth, DepthAbove(Chunk, i, Y));
				}
				UMaterialInstanceDynamic* MID = SurfaceMID;
				if (MinDepth >= 3)
				{
					MID = DeepMID;
				}
				else if (MinDepth >= 1)
				{
					MID = BodyMID;
				}

				AddBox(Center, FVector(RunLength * RV_CELL_SIZE, Depth, RV_CELL_SIZE), MID);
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
				AddBox(Center, FVector(RunLength * RV_CELL_SIZE, Depth, 20.0f), PlatformMID);
			}
			else
			{
				++X;
			}
		}
	}

	if (!bNoDeco)
	{
		SpawnDoorFrames(Chunk, RoomOrigin);
		SpawnDecorations(Chunk, RoomOrigin);
	}
}
