#include "Level/RVLevelBuilder.h"

#include "Art/RVArtMaterial.h"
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
	DestroyAll(Glows);
	DestroyAll(ParallaxLayers);
	ParallaxFactors.Reset();
	ParallaxBaseX.Reset();
	OneWayCount = 0;

	if (IsValid(Backdrop))
	{
		Backdrop->Destroy();
		Backdrop = nullptr;
	}
}

UMaterialInstanceDynamic* ARVLevelBuilder::MakeMID(const FLinearColor& Color)
{
	return RVArtMaterial::MakeShaded(this, Color);
}

void ARVLevelBuilder::AddBox(const FVector& Center, const FVector& Size, UMaterialInstanceDynamic* MID,
	bool bOneWay)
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

	if (bOneWay)
	{
		// 单向薄板（M6）：**只挡从上落下来的脚，不挡身体**。
		// 做法是彻底退出 Pawn 通道（QueryOnly + 全 Ignore），只留 Visibility，
		// 由 URVMovementComponent::UpdateGround 里一条向下的射线做"吸附"。
		// 为什么不用"上升时忽略它"：那要求每个固定步都过滤 actor 列表，
		// 而薄板在净空只有 1 格时会把站在下面的人顶进地板里。
		Mesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		Mesh->SetCollisionResponseToAllChannels(ECR_Ignore);
		Mesh->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
		Actor->Tags.Add(TEXT("RVOneWay"));
		++OneWayCount;
	}
	else
	{
		Mesh->SetCollisionProfileName(TEXT("BlockAll"));
	}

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

void ARVLevelBuilder::AddGlow(const FVector& Center, const FVector& Size,
	const FLinearColor& Color, float Gain)
{
	UWorld* World = GetWorld();
	UMaterialInstanceDynamic* MID = RVArtMaterial::MakeGlow(this, Color, Gain);
	if (!World || !CubeMesh || !MID)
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
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetCollisionProfileName(TEXT("NoCollision"));
	Mesh->SetCastShadow(false);
	Mesh->SetCanEverAffectNavigation(false);
	Mesh->SetWorldScale3D(Size / 100.0f);
	Mesh->SetWorldLocation(Center);
	Mesh->SetMaterial(0, MID);

	Glows.Add(Actor);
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
	// 颜色一律「先定 sRGB 目标，再反推线性」：管线有色调映射压缩，
	// 直接写线性值会让次要通道被提亮，深红变成粉色（实测 0.80/0.19/0.21 → 220/128/131）。
	SurfaceMID = MakeMID(FLinearColor(0.1070f, 0.1329f, 0.2232f));   // sRGB (92,102,130)
	BodyMID = MakeMID(FLinearColor(0.0395f, 0.0513f, 0.0976f));      // sRGB (56,64,88)
	DeepMID = MakeMID(FLinearColor(0.0160f, 0.0212f, 0.0452f));      // sRGB (34,40,60)
	PlatformMID = MakeMID(FLinearColor(0.1812f, 0.2232f, 0.3515f));  // sRGB (118,130,160)
	if (bFlatTerrain)
	{
		// -rvflat：全部退回同一色，用来和分层效果对比
		BodyMID = SurfaceMID;
		DeepMID = SurfaceMID;
	}

	BackdropMID = MakeMID(FLinearColor(0.0052f, 0.0060f, 0.0116f));  // sRGB (16,18,28)
	PipeMID = MakeMID(FLinearColor(0.0160f, 0.1070f, 0.1384f));      // sRGB (34,92,104)
	RubbleMID = MakeMID(FLinearColor(0.0685f, 0.0802f, 0.1274f));    // sRGB (74,80,100)
	ChainMID = MakeMID(FLinearColor(0.0423f, 0.0482f, 0.0762f));     // sRGB (58,62,78)
	FlameMID = RVArtMaterial::MakeFlat(this, FLinearColor(1.0000f, 0.3050f, 0.0212f));  // sRGB (255,150,40)
	DoorMID = MakeMID(FLinearColor(0.0130f, 0.0080f, 0.0080f));      // sRGB (30,22,22)
	FrameMID = MakeMID(FLinearColor(0.1620f, 0.0976f, 0.0423f));     // sRGB (112,88,58)
	// 视差层用偏紫的暗色：地形是灰蓝，背景柱如果也用灰蓝就跟深层岩体分不开了
	// （第一版 MidMID 和 DeepMID 同值，两层背景和深层地形渲染出来一模一样）。
	FarMID = MakeMID(FLinearColor(0.0103f, 0.0080f, 0.0296f));       // sRGB (26,22,48)
	MidMID = MakeMID(FLinearColor(0.0176f, 0.0130f, 0.0513f));       // sRGB (36,30,64)

	// 景深雾化：相机在 -Y 往 +Y 看，Y 越大越远。地形正面在 y=-120（不受影响），
	// 装饰在 y≈+60，视差层 y=420/520，背景板 y=600 —— 越远越往雾色沉。
	// 角色与武器的 MID 默认 FogAmount=0，所以前景永远最跳。
	const FLinearColor FogColor(0.0037f, 0.0044f, 0.0091f);          // sRGB (12,14,24)
	const float FogStart = 40.0f;
	const float FogRange = 560.0f;
	for (UMaterialInstanceDynamic* MID : { SurfaceMID.Get(), BodyMID.Get(), DeepMID.Get(),
		PlatformMID.Get(), PipeMID.Get(), RubbleMID.Get(), ChainMID.Get(),
		DoorMID.Get(), FrameMID.Get(), FarMID.Get(), MidMID.Get() })
	{
		RVArtMaterial::SetFog(MID, 0.85f, FogColor, FogStart, FogRange);
	}
	// 背景板：整块板吃满雾色（单一值，不会出现第二种背景色），并且关掉明暗带
	// —— 它比视野大得多，高光带会变成屏幕上一条横线。
	RVArtMaterial::SetFog(BackdropMID, 1.0f, FogColor, FogStart, FogRange);
	RVArtMaterial::SetNoShade(BackdropMID);

	for (const FRVRoomPlacement& Placement : Layout.Rooms)
	{
		if (RVRoomLibrary::Chunks().IsValidIndex(Placement.ChunkIndex))
		{
			BuildRoom(Placement);
		}
	}

	// 支线壁龛：和主房走同一条 BuildRoom（地形/装饰/薄板全都一样），
	// 区别只是它不一定有门，SpawnDoorFrames 里那段右门过滤会自然跳过它。
	for (const FRVRoomPlacement& Placement : Layout.Branches)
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

	UE_LOG(LogRV, Display, TEXT("[RV] level built: %d rooms, %d boxes, %d decos, %d glows, %d parallax layers%s"),
		Layout.Rooms.Num(), Boxes.Num(), Decos.Num(), Glows.Num(), ParallaxLayers.Num(),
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
			// 墙上的火把：深色支架 + 一团火 + 一圈加色光晕
			AddDeco(FVector(CellX, Depth * 0.5f - 70.0f, CellZ + 40.0f),
				FVector(12.0f, 20.0f, 40.0f), ChainMID);
			AddDeco(FVector(CellX, Depth * 0.5f - 72.0f, CellZ + 70.0f),
				FVector(20.0f, 20.0f, 24.0f), FlameMID);
			// 光晕放在火焰**前面**（更小的 Y = 更靠近相机），否则被火焰自己挡住。
			// 半径给到 3 倍火焰宽：暖色光打在周围墙面上，是"火把照亮墙"的主要来源。
			AddGlow(FVector(CellX, Depth * 0.5f - 80.0f, CellZ + 70.0f),
				FVector(300.0f, 4.0f, 300.0f),
				FLinearColor(0.55f, 0.26f, 0.06f), 0.55f);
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
				AddBox(Center, FVector(RunLength * RV_CELL_SIZE, Depth, 20.0f), PlatformMID, /*bOneWay=*/true);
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
