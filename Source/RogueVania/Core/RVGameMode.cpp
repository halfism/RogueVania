#include "Core/RVGameMode.h"

#include "Components/SceneCaptureComponent2D.h"
#include "Components/StaticMeshComponent.h"
#include "Art/RVArtRigComponent.h"
#include "Art/RVArtMaterial.h"
#include "Art/RVArtTypes.h"
#include "Art/RVBlobShadow.h"
#include "Art/RVFxPool.h"
#include "Combat/RVEnemy.h"
#include "Combat/RVEnemyArchetype.h"
#include "Combat/RVPickup.h"
#include "Combat/RVProjectile.h"
#include "Combat/RVDummy.h"
#include "Combat/RVWeaponComponent.h"
#include "Core/RVHUD.h"
#include "Core/RVMovementComponent.h"
#include "Core/RVPixelRig.h"
#include "Core/RVGlyphs.h"
#include "Core/RVPlayerChar.h"
#include "Core/RVTune.h"
#include "Core/RVTypes.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/TextureRenderTarget.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Level/RVAltar.h"
#include "Level/RVChest.h"
#include "Level/RVPortal.h"
#include "Level/RVShop.h"
#include "Level/RVLevelBuilder.h"
#include "Level/RVLevelGenerator.h"
#include "Level/RVRoomLibrary.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "RogueVania.h"
#include "Save/RVProgression.h"
#include "Save/RVSaveGame.h"
#include "TimerManager.h"
#include "UnrealClient.h"

namespace
{
	/** 屏幕上某种主色的包围盒，用来把「多少像素」量出来。 */
	struct FRVBBox
	{
		int32 MinX = TNumericLimits<int32>::Max();
		int32 MinY = TNumericLimits<int32>::Max();
		int32 MaxX = -1;
		int32 MaxY = -1;

		bool IsValid() const { return MaxX >= MinX && MaxY >= MinY; }
		int32 Width() const { return IsValid() ? (MaxX - MinX + 1) : 0; }
		int32 Height() const { return IsValid() ? (MaxY - MinY + 1) : 0; }
	};

	/**
	 * 扫一遍像素，量出「某个通道明显压过另外两个通道」的区域。
	 * 阈值按 2 倍关系判，能容忍色调映射带来的通道串扰。
	 */
	void MeasureChannel(const TArray<FColor>& Pixels, int32 W, int32 H, int32 Channel, FRVBBox& Out)
	{
		for (int32 Y = 0; Y < H; ++Y)
		{
			for (int32 X = 0; X < W; ++X)
			{
				const FColor C = Pixels[Y * W + X];
				const int32 Values[3] = { C.R, C.G, C.B };
				const int32 Dominant = Values[Channel];
				if (Dominant < 100)
				{
					continue;
				}
				if (Values[(Channel + 1) % 3] * 2 > Dominant)
				{
					continue;
				}
				if (Values[(Channel + 2) % 3] * 2 > Dominant)
				{
					continue;
				}
				Out.MinX = FMath::Min(Out.MinX, X);
				Out.MinY = FMath::Min(Out.MinY, Y);
				Out.MaxX = FMath::Max(Out.MaxX, X);
				Out.MaxY = FMath::Max(Out.MaxY, Y);
			}
		}
	}
}

ARVGameMode::ARVGameMode()
{
	PrimaryActorTick.bCanEverTick = true;

	PlayerControllerClass = APlayerController::StaticClass();
	DefaultPawnClass = ARVPlayerChar::StaticClass();
	HUDClass = ARVHUD::StaticClass();
}

void ARVGameMode::BeginPlay()
{
	Super::BeginPlay();

	SpawnRig();

	if (UWorld* World = GetWorld())
	{
		FActorSpawnParameters FxParams;
		FxParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		FxPool = World->SpawnActor<ARVFxPool>(
			ARVFxPool::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, FxParams);
	}

	bM0Mode = FParse::Param(FCommandLine::Get(), TEXT("rvprobe"));
	const bool bM1Probe = FParse::Param(FCommandLine::Get(), TEXT("rvm1probe"));
	const bool bM2Probe = FParse::Param(FCommandLine::Get(), TEXT("rvm2probe"));
	const bool bArmsShots = FParse::Param(FCommandLine::Get(), TEXT("rvarms"));
	const bool bMenagerie = FParse::Param(FCommandLine::Get(), TEXT("rvmenagerie"));
	const bool bM5Probe = FParse::Param(FCommandLine::Get(), TEXT("rvm5probe"));
	// -rvbalance：B7 之前的手感体检 —— 连跑 3 局完整循环，量一遍细胞供给与价格的关系。
	// 它同样要关掉自动通关/死亡计时，否则探针自己搬运玩家时会被 Tick 抢着结算。
	const bool bBalance = FParse::Param(FCommandLine::Get(), TEXT("rvbalance"));
	const bool bB7Probe = FParse::Param(FCommandLine::Get(), TEXT("rvb7probe"));
	const bool bM6Probe = FParse::Param(FCommandLine::Get(), TEXT("rvm6probe"));
	bM5Mode = bM5Probe || bBalance || bB7Probe || bM6Probe;

	// 经济/存档。探针必须写独立的槽 —— 绝不能让一次验收把玩家真实存档冲掉。
	// -rvsave=<槽名> 是给手动调试用的第三档。
	Progression = NewObject<URVProgression>(this);
	{
		FString SlotOverride;
		if (FParse::Value(FCommandLine::Get(), TEXT("rvsave="), SlotOverride))
		{
			Progression->Init(SlotOverride);
		}
		else
		{
			Progression->Init((bM5Probe || bBalance || bB7Probe || bM6Probe)
				? FString(URVSaveGame::ProbeSlot) : FString(URVSaveGame::DefaultSlot));
		}
	}

	if (bM0Mode)
	{
		// M0 回归测试：三个尺寸标杆 + 固定机位，不跟随玩家。
		bCameraFollow = false;
		ShotName = TEXT("M0_Pixel");
		BuildM0Scene();

		FTimerHandle HProbe;
		FTimerHandle HShot;
		FTimerHandle HQuit;
		GetWorldTimerManager().SetTimer(HProbe, this, &ARVGameMode::RunProbe, 1.5f, false);
		GetWorldTimerManager().SetTimer(HShot, this, &ARVGameMode::TakeShot, 2.0f, false);
		GetWorldTimerManager().SetTimer(HQuit, this, &ARVGameMode::DoQuit, 3.5f, false);
		return;
	}

	const bool bM3Probe = FParse::Param(FCommandLine::Get(), TEXT("rvm3probe"));
	const bool bM4Probe = FParse::Param(FCommandLine::Get(), TEXT("rvm4probe"));
	const bool bFxShot = FParse::Param(FCommandLine::Get(), TEXT("rvfxshot"));

	// M1/M2 用手搭的沙盒；正常游玩和 M3 走程序化关卡。
	if (!bM1Probe && !bM2Probe && !bArmsShots && !bMenagerie && !bFxShot)
	{
		ShotName = bM3Probe ? TEXT("M3_Level") : TEXT("Level");

		int32 Seed = 2026;
		FParse::Value(FCommandLine::Get(), TEXT("rvseed="), Seed);
		BuildGeneratedLevel(Seed);

		CamFocus = SpawnPoint + FVector(0.0f, 0.0f, 60.0f);
		if (PixelRig)
		{
			PixelRig->SetFocusPoint(CamFocus);
		}
		if (!PlacePlayer())
		{
			FTimerHandle HPlace;
			GetWorldTimerManager().SetTimer(
				HPlace, FTimerDelegate::CreateWeakLambda(this, [this] { PlacePlayer(); }), 0.1f, false);
		}

		if (bM3Probe)
		{
			ShotName = TEXT("M3_Level");
			FTimerHandle HProbe;
			FTimerHandle HShot;
			FTimerHandle HQuit;
			GetWorldTimerManager().SetTimer(HProbe, this, &ARVGameMode::RunM3Probe, 0.35f, false);
			GetWorldTimerManager().SetTimer(HShot, this, &ARVGameMode::TakeShot, 1.2f, false);
			GetWorldTimerManager().SetTimer(HQuit, this, &ARVGameMode::DoQuit, 2.4f, false);
		}
		else if (bM4Probe)
		{
			ShotName = TEXT("M4_Enemy");
			FTimerHandle HProbe;
			FTimerHandle HShot;
			FTimerHandle HQuit;
			GetWorldTimerManager().SetTimer(HProbe, this, &ARVGameMode::RunM4Probe, 0.45f, false);
			GetWorldTimerManager().SetTimer(HShot, this, &ARVGameMode::TakeShot, 1.4f, false);
			GetWorldTimerManager().SetTimer(HQuit, this, &ARVGameMode::DoQuit, 2.6f, false);
		}
		else if (bM5Probe)
		{
			// M5 只在「真实关卡 + 起点房枢纽」上验，所以走和正常游玩同一条构建路径。
			ShotName = TEXT("M5_Economy");
			FTimerHandle HProbe;
			FTimerHandle HQuit;
			GetWorldTimerManager().SetTimer(HProbe, this, &ARVGameMode::RunM5Probe, 0.45f, false);
			// 探针内部摆好场景后自己安排拍照
			GetWorldTimerManager().SetTimer(HQuit, this, &ARVGameMode::DoQuit, 3.6f, false);
		}
		else if (bBalance)
		{
			// 手感体检：探针先连跑 3 局（纯逻辑，瞬间完成），再把玩家丢进第一间房拍实战画面。
			ShotName = TEXT("B_Playtest");
			FTimerHandle HProbe;
			FTimerHandle HShot;
			FTimerHandle HQuit;
			GetWorldTimerManager().SetTimer(HProbe, this, &ARVGameMode::RunBalanceProbe, 0.45f, false);
			GetWorldTimerManager().SetTimer(HShot, this, &ARVGameMode::TakeShot, 1.8f, false);
			GetWorldTimerManager().SetTimer(HQuit, this, &ARVGameMode::DoQuit, 2.8f, false);
		}
		else if (bB7Probe)
		{
			// B7：三件套的交互断言 + 四件并排的图鉴机位（探针内部自己安排拍照）。
			ShotName = TEXT("B7_Objects");
			FTimerHandle HProbe;
			FTimerHandle HQuit;
			GetWorldTimerManager().SetTimer(HProbe, this, &ARVGameMode::RunB7Probe, 0.45f, false);
			GetWorldTimerManager().SetTimer(HQuit, this, &ARVGameMode::DoQuit, 3.2f, false);
		}
		else if (bM6Probe)
		{
			// M6：房间类型 / 竖井支线 / 单向薄板。探针里含真实起跳与下穿，需要几帧落稳。
			ShotName = TEXT("M6_Branch");
			FTimerHandle HProbe;
			FTimerHandle HQuit;
			GetWorldTimerManager().SetTimer(HProbe, this, &ARVGameMode::RunM6Probe, 0.45f, false);
			GetWorldTimerManager().SetTimer(HQuit, this, &ARVGameMode::DoQuit, 3.0f, false);
		}
		return;
	}

	bSpawnDummies = !bM1Probe && !bMenagerie && !bFxShot;
	BuildSandbox();

	CamFocus = SpawnPoint + FVector(0.0f, 0.0f, 60.0f);
	if (PixelRig)
	{
		PixelRig->SetFocusPoint(CamFocus);
	}

	if (!PlacePlayer())
	{
		// SetTimer 的成员函数重载要求返回 void，这里用弱引用 lambda 兜一次重试。
		FTimerHandle HPlace;
		GetWorldTimerManager().SetTimer(
			HPlace,
			FTimerDelegate::CreateWeakLambda(this, [this] { PlacePlayer(); }),
			0.1f, false);
	}

	if (bM1Probe)
	{
		ShotName = TEXT("M1_Feel");
		FTimerHandle HProbe;
		FTimerHandle HShot;
		FTimerHandle HQuit;
		GetWorldTimerManager().SetTimer(HProbe, this, &ARVGameMode::RunM1Probe, 0.35f, false);
		GetWorldTimerManager().SetTimer(HShot, this, &ARVGameMode::TakeShot, 0.9f, false);
		GetWorldTimerManager().SetTimer(HQuit, this, &ARVGameMode::DoQuit, 1.6f, false);
	}
	else if (bM2Probe)
	{
		// 截图由 RunM2Probe 自己安排（要在挥击中途拍），这里只留退出。
		ShotName = TEXT("M2_Combat");
		FTimerHandle HProbe;
		FTimerHandle HQuit;
		GetWorldTimerManager().SetTimer(HProbe, this, &ARVGameMode::RunM2Probe, 0.35f, false);
		GetWorldTimerManager().SetTimer(HQuit, this, &ARVGameMode::DoQuit, 2.6f, false);
	}
	else if (bArmsShots)
	{
		ShotName = TEXT("Art_B2");
		FTimerHandle HProbe;
		FTimerHandle HQuit;
		GetWorldTimerManager().SetTimer(HProbe, this, &ARVGameMode::RunArmsShots, 0.35f, false);
		GetWorldTimerManager().SetTimer(HQuit, this, &ARVGameMode::DoQuit, 8.2f, false);
	}
	else if (bMenagerie)
	{
		// B4 图鉴机位：与正式关卡解耦，固定机位拍三只并排
		ShotName = TEXT("Art_B4");
		bCameraFollow = false;
		FTimerHandle HProbe;
		FTimerHandle HQuit;
		GetWorldTimerManager().SetTimer(HProbe, this, &ARVGameMode::RunMenagerieShots, 0.35f, false);
		GetWorldTimerManager().SetTimer(HQuit, this, &ARVGameMode::DoQuit, 3.4f, false);
	}
	else if (bFxShot)
	{
		// B6 特效机位：摆好尘土与翻滚残影后冻结特效池，让截图能稳定拍到它们
		ShotName = TEXT("Fx_B6");
		bCameraFollow = false;
		FTimerHandle HRun;
		FTimerHandle HShot;
		FTimerHandle HQuit;
		GetWorldTimerManager().SetTimer(HRun, this, &ARVGameMode::RunFxShot, 0.35f, false);
		GetWorldTimerManager().SetTimer(HShot, this, &ARVGameMode::TakeShot, 0.85f, false);
		GetWorldTimerManager().SetTimer(HQuit, this, &ARVGameMode::DoQuit, 1.5f, false);
	}
}

void ARVGameMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	++FrameCount;

	// 顿帧用**真实时间**倒计时。用 DeltaSeconds 会被自己压慢，永远退不出去。
	if (HitStopRemaining > 0.0f)
	{
		HitStopRemaining -= FApp::GetDeltaTime();
		if (HitStopRemaining <= 0.0f)
		{
			HitStopRemaining = 0.0f;
			UGameplayStatics::SetGlobalTimeDilation(this, 1.0f);
		}
	}

	for (int32 i = DamageNumbers.Num() - 1; i >= 0; --i)
	{
		DamageNumbers[i].Age += DeltaSeconds;
		if (DamageNumbers[i].Age > 0.75f)
		{
			DamageNumbers.RemoveAt(i);
		}
	}

	// 特效方块跟着游戏时间走：顿帧时它们也会慢下来，这正是想要的效果
	if (FxPool && !bFxPaused)
	{
		FxPool->StepFx(DeltaSeconds);
	}

	// 掉落物：拾取/过期之后真正销毁（拾取那一刻只隐藏，动画收尾由这里做）
	PrunePickups();

	ARVPlayerChar* Player = Cast<ARVPlayerChar>(UGameplayStatics::GetPlayerPawn(this, 0));

	// 死亡计时。M5 探针手动推进它，不让 Tick 抢着把局重开掉。
	if (bDeathPending && !bM5Mode)
	{
		StepDeathTimer(DeltaSeconds);
	}

	// 交互提示：站在哪座解锁台 / 宝箱 / 商店前（HUD 画底部那行 "F ..."）。
	// 三选一取最近的那个 —— 物件摆得再近，玩家按 F 也是开离自己最近的那件。
	PromptAltar = nullptr;
	PromptText.Reset();
	if (Player && !Player->IsDead())
	{
		float BestDist = TNumericLimits<float>::Max();

		for (ARVAltar* Altar : Altars)
		{
			if (!IsValid(Altar) || !Altar->IsPlayerInRange(Player))
			{
				continue;
			}
			const float Dist = FVector::Dist2D(Altar->GetActorLocation(), Player->GetActorLocation());
			if (Dist >= BestDist)
			{
				continue;
			}
			const FString Text = Altar->IsUnlocked()
				? FString::Printf(TEXT("%s  OWNED"), *Altar->GetLabel())
				: FString::Printf(TEXT("%s  %d"), *Altar->GetLabel(), Altar->GetCost());
			if (Text.IsEmpty())
			{
				continue;
			}
			BestDist = Dist;
			PromptAltar = Altar;
			PromptText = Text;
			PromptColor = Altar->IsUnlocked()
				? FLinearColor(0.90f, 0.68f, 0.28f)
				: ((Progression && Progression->GetBankCells() >= Altar->GetCost())
					? FLinearColor(1.0f, 0.86f, 0.50f)
					: FLinearColor(0.62f, 0.30f, 0.30f));
		}

		for (ARVChest* Chest : Chests)
		{
			if (!IsValid(Chest) || !Chest->IsPlayerInRange(Player))
			{
				continue;
			}
			const float Dist = FVector::Dist2D(Chest->GetActorLocation(), Player->GetActorLocation());
			if (Dist >= BestDist)
			{
				continue;
			}
			FLinearColor Color;
			const FString Text = Chest->GetPrompt(Progression, Color);
			if (Text.IsEmpty())
			{
				continue;
			}
			BestDist = Dist;
			PromptAltar = nullptr;
			PromptText = Text;
			PromptColor = Color;
		}

		for (ARVShop* Shop : Shops)
		{
			if (!IsValid(Shop) || !Shop->IsPlayerInRange(Player))
			{
				continue;
			}
			const float Dist = FVector::Dist2D(Shop->GetActorLocation(), Player->GetActorLocation());
			if (Dist >= BestDist)
			{
				continue;
			}
			FLinearColor Color;
			const FString Text = Shop->GetPrompt(Progression, Color);
			if (Text.IsEmpty())
			{
				continue;
			}
			BestDist = Dist;
			PromptAltar = nullptr;
			PromptText = Text;
			PromptColor = Color;
		}
	}

	// 通关：走进终点房的传送门（B7 起门是唯一通路，不再靠"走出右边缘"这条看不见的墙）。
	// 只在门没生成出来时退回旧的边缘判定 —— 否则玩家会被堵死在终点房。
	if (!bM5Mode && !bDeathPending && Player && !Player->IsDead())
	{
		if (Portal)
		{
			if (Portal->IsPlayerInside(Player))
			{
				OnLevelCleared();
			}
		}
		else if (Layout.Rooms.Num() > 0)
		{
			const float RightEdge = static_cast<float>(Layout.Max.X) * RV_CELL_SIZE;
			if (Player->GetActorLocation().X > RightEdge + 40.0f)
			{
				OnLevelCleared();
			}
		}
	}

	if (!bCameraFollow || !PixelRig)
	{
		return;
	}

	if (!Player)
	{
		return;
	}

	const int32 Facing = Player->Move ? Player->Move->GetFacing() : 1;
	const FVector Target = Player->GetActorLocation()
		+ FVector(RVTune::CamLookahead() * static_cast<float>(Facing), 0.0f, 60.0f);

	// 先平滑、后吸附。顺序反了等于每帧把像素对齐抹掉。
	CamFocus = FMath::VInterpTo(CamFocus, Target, DeltaSeconds, 6.0f);
	PixelRig->SetFocusPoint(CamFocus);

	// 背景视差层跟着相机走（偏移会吸附到 4uu 像素网格）
	if (LevelBuilder)
	{
		LevelBuilder->UpdateParallax(CamFocus.X);
	}
}

void ARVGameMode::SpawnRig()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	PixelRig = World->SpawnActor<ARVPixelRig>(ARVPixelRig::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator);
	if (PixelRig)
	{
		PixelRig->SetFocusPoint(FVector(0.0f, 0.0f, 500.0f));
	}
}

bool ARVGameMode::PlacePlayer()
{
	ARVPlayerChar* Player = Cast<ARVPlayerChar>(UGameplayStatics::GetPlayerPawn(this, 0));
	if (!Player || !Player->Move)
	{
		return false;
	}
	Player->Move->ResetState(SpawnPoint);
	Player->SetRespawnPoint(SpawnPoint);
	Player->ResetHealth();
	return true;
}

// ---------------------------------------------------------------- M0 场景

void ARVGameMode::BuildM0Scene()
{
	SpawnTestBox(FVector(0.0f, 0.0f, 100.0f), 200.0f, FLinearColor(1.0f, 0.0f, 0.0f));
	SpawnTestBox(FVector(-500.0f, 0.0f, 200.0f), 400.0f, FLinearColor(0.0f, 0.0f, 1.0f));
	SpawnTestBox(FVector(600.0f, 0.0f, 50.0f), 100.0f, FLinearColor(0.0f, 1.0f, 0.0f));

	if (APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr)
	{
		if (APawn* P = PC->GetPawn())
		{
			P->SetActorLocation(FVector(0.0f, -3000.0f, 500.0f));
		}
	}
}

void ARVGameMode::SpawnTestBox(const FVector& Center, float SizeUU, const FLinearColor& Tint)
{
	UWorld* World = GetWorld();
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (!World || !Cube)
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
	Mesh->SetStaticMesh(Cube);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetCastShadow(false);
	Mesh->SetWorldScale3D(FVector(SizeUU / 100.0f));
	Mesh->SetWorldLocation(Center);

	UMaterialInterface* BaseMat = LoadObject<UMaterialInterface>(
		nullptr, TEXT("/Game/Materials/M_RVFlat.M_RVFlat"));
	if (!BaseMat)
	{
		BaseMat = UMaterial::GetDefaultMaterial(MD_Surface);
	}

	if (UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(BaseMat, Actor))
	{
		MID->SetVectorParameterValue(TEXT("Tint"), Tint);
		Mesh->SetMaterial(0, MID);
	}
}

// ---------------------------------------------------------------- M1 沙盒

void ARVGameMode::BuildSandbox()
{
	// 颜色按 sRGB 目标反推线性（管线有色调映射压缩，直接写线性会发灰发粉）
	const FLinearColor GroundColor(0.0273f, 0.0319f, 0.0482f);   // sRGB (46,50,62)
	const FLinearColor StepColor(0.0612f, 0.0762f, 0.1274f);     // sRGB (70,78,100)
	const FLinearColor CeilColor(0.0423f, 0.0513f, 0.0844f);     // sRGB (58,64,82)

	// 地面：x -2200..3800，顶面 z=0
	AddBlock(FVector(800.0f, 0.0f, -50.0f), FVector(6000.0f, 400.0f, 100.0f), GroundColor);

	// 三级台阶，每级抬升 150uu（跳跃理论高度 176.8uu，留 26uu 余量）
	AddBlock(FVector(650.0f, 0.0f, 75.0f), FVector(500.0f, 400.0f, 150.0f), StepColor);
	AddBlock(FVector(1200.0f, 0.0f, 150.0f), FVector(400.0f, 400.0f, 300.0f), StepColor);
	AddBlock(FVector(1700.0f, 0.0f, 225.0f), FVector(400.0f, 400.0f, 450.0f), StepColor);

	// coyote 测试台：顶面 z=300，右端 x=2400 是断崖
	AddBlock(FVector(2200.0f, 0.0f, 150.0f), FVector(400.0f, 400.0f, 300.0f), StepColor);

	// 天花板：撞头测试
	AddBlock(FVector(900.0f, 0.0f, 950.0f), FVector(1000.0f, 400.0f, 100.0f), CeilColor);

	// 两个木桩：一个在面前、一个在背后，用来验判定框朝向。
	UWorld* World = GetWorld();
	if (!World || !bSpawnDummies)
	{
		return;
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	FrontDummy = World->SpawnActor<ARVDummy>(
		ARVDummy::StaticClass(), SpawnPoint + FVector(85.0f, 0.0f, -40.0f), FRotator::ZeroRotator, Params);
	BackDummy = World->SpawnActor<ARVDummy>(
		ARVDummy::StaticClass(), SpawnPoint + FVector(-85.0f, 0.0f, -40.0f), FRotator::ZeroRotator, Params);
}

void ARVGameMode::BuildGeneratedLevel(int32 Seed)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	CurrentSeed = Seed;
	Layout = RVLevelGenerator::Generate(Seed, 8);

	FString Error;
	if (!RVLevelGenerator::Validate(Layout, Error))
	{
		UE_LOG(LogRV, Error, TEXT("[RV] layout invalid (seed=%d): %s"), Seed, *Error);
	}

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	if (LevelBuilder)
	{
		LevelBuilder->Destroy();
		LevelBuilder = nullptr;
	}
	LevelBuilder = World->SpawnActor<ARVLevelBuilder>(
		ARVLevelBuilder::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, Params);
	if (LevelBuilder)
	{
		LevelBuilder->BuildLevel(Layout);
	}

	SpawnPoint = Layout.PlayerStart;

	// 枢纽台建在起点房，随关卡一起重建（重开一局地图全换，台子也得跟着搬到新起点房）。
	for (ARVAltar* Altar : Altars)
	{
		if (IsValid(Altar))
		{
			Altar->Destroy();
		}
	}
	Altars.Reset();
	PromptAltar = nullptr;
	PromptText.Reset();
	SpawnAltars();

	SpawnEnemies(Seed);
	SpawnProps(Seed);
}

void ARVGameMode::SpawnAltars()
{
	UWorld* World = GetWorld();
	if (!World || Layout.Rooms.Num() == 0)
	{
		return;
	}

	const TArray<FRVRoomChunk>& Library = RVRoomLibrary::Chunks();
	const FRVRoomPlacement& First = Layout.Rooms[0];
	if (!Library.IsValidIndex(First.ChunkIndex))
	{
		return;
	}
	const FRVRoomChunk& Chunk = Library[First.ChunkIndex];
	if (Chunk.Tag != TEXT("start"))
	{
		return;
	}

	// 站立面：第 0 列最下面那格实心格的顶面。
	int32 FloorY = 1;
	for (int32 Y = 0; Y < Chunk.Height; ++Y)
	{
		if (Chunk.IsSolid(0, Y))
		{
			FloorY = Y + 1;
			break;
		}
	}

	// 出生点落在第 2 格，台子从第 5 格起排，玩家一进场往右走两步就看见。
	const int32 ColumnCells[2] = { 5, 10 };
	const TArray<FName>& Items = RVUnlock::All();

	for (int32 i = 0; i < 2 && i < Items.Num(); ++i)
	{
		const int32 CellX = FMath::Clamp(ColumnCells[i], 1, FMath::Max(1, Chunk.Width - 2));
		const FVector Location(
			(First.Origin.X + CellX + 0.5f) * RV_CELL_SIZE,
			0.0f,
			(First.Origin.Y + FloorY) * RV_CELL_SIZE);

		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ARVAltar* Altar = World->SpawnActor<ARVAltar>(
			ARVAltar::StaticClass(), Location, FRotator::ZeroRotator, Params);
		if (Altar)
		{
			Altar->InitUnlock(Items[i]);
			Altars.Add(Altar);
		}
	}

	UE_LOG(LogRV, Display, TEXT("[RV] spawned %d altars in start room"), Altars.Num());
}

void ARVGameMode::SpawnEnemies(int32 Seed)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	// 重开一局时先把上一批清干净，否则数组中会攒下越来越多已销毁的指针。
	for (ARVEnemy* Enemy : Enemies)
	{
		if (IsValid(Enemy))
		{
			Enemy->Destroy();
		}
	}
	Enemies.Reset();

	const TArray<FRVRoomChunk>& Library = RVRoomLibrary::Chunks();
	FRandomStream Rng(Seed * 7919 + 13);

	// 起点房和终点房不放怪；其余直通房按 1~3 只撒。
	for (int32 i = 1; i + 1 < Layout.Rooms.Num(); ++i)
	{
		const FRVRoomPlacement& Room = Layout.Rooms[i];
		if (!Library.IsValidIndex(Room.ChunkIndex))
		{
			continue;
		}
		const FRVRoomChunk& Chunk = Library[Room.ChunkIndex];

		// fork 房也算战斗房：它只是多了一条通往壁龛的梯子，地面照样是平的。
		// 漏掉它的话一局少一间能打的房，`-rvbalance` 的细胞供给会掉到 17/局（实测）。
		const bool bCombatRoom = (Chunk.Tag == TEXT("straight") || Chunk.Tag == TEXT("fork"));
		if (!bCombatRoom || Chunk.Width < 6)
		{
			continue;
		}

		// 2~4 只：原来的 1~3 只让一局只有 6~7 个敌人（8 间房里只有 4 间直通房），
		// 全清才 12 个细胞 —— 连第一件解锁（40）都要打 3.3 局，前期太磨。
		const int32 Count = Rng.RandRange(2, 4);
		for (int32 k = 0; k < Count; ++k)
		{
			const int32 CellX = Rng.RandRange(2, Chunk.Width - 3);

			// 找这一列最下面的实心格，敌人站在它上面
			int32 FloorY = -1;
			for (int32 Y = 0; Y < Chunk.Height; ++Y)
			{
				if (Chunk.IsSolid(CellX, Y))
				{
					FloorY = Y;
					break;
				}
			}
			if (FloorY < 0)
			{
				continue;
			}
			// 头顶两格要空，否则塞进去会卡住
			if (Chunk.IsSolid(CellX, FloorY + 1) || Chunk.IsSolid(CellX, FloorY + 2))
			{
				continue;
			}

			const FVector Location(
				(Room.Origin.X + CellX + 0.5f) * RV_CELL_SIZE,
				0.0f,
				(Room.Origin.Y + FloorY + 1) * RV_CELL_SIZE + 80.0f);

			// 兵种按投放顺序轮转：第 0 只永远是冲锋兵（探针的近战断言依赖它），
			// 第 1 只投掷兵、第 2 只盾兵。M6 才会换成真正的房间刷怪表。
			const ERVEnemyArchetype Arch =
				static_cast<ERVEnemyArchetype>(Enemies.Num() % static_cast<int32>(ERVEnemyArchetype::Count));

			// 骨架在 BeginPlay 里建，兵种必须在 FinishSpawning 之前定好
			const FTransform SpawnTM(FRotator::ZeroRotator, Location);
			ARVEnemy* Enemy = World->SpawnActorDeferred<ARVEnemy>(
				ARVEnemy::StaticClass(), SpawnTM, nullptr, nullptr,
				ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
			if (Enemy)
			{
				Enemy->SetArchetype(Arch);
				Enemy->SetHomeLocation(Location);
				Enemy->FinishSpawning(SpawnTM);
				Enemies.Add(Enemy);
			}
		}
	}

	UE_LOG(LogRV, Display, TEXT("[RV] spawned %d enemies"), Enemies.Num());
}

void ARVGameMode::SpawnProps(int32 Seed)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	// 重开一局地图全换，上一批物件必须先清掉，否则会残留在旧坐标的空中。
	for (ARVChest* Chest : Chests)
	{
		if (IsValid(Chest))
		{
			Chest->Destroy();
		}
	}
	Chests.Reset();
	for (ARVShop* Shop : Shops)
	{
		if (IsValid(Shop))
		{
			Shop->Destroy();
		}
	}
	Shops.Reset();
	if (IsValid(Portal))
	{
		Portal->Destroy();
	}
	Portal = nullptr;

	const TArray<FRVRoomChunk>& Library = RVRoomLibrary::Chunks();
	if (Layout.Rooms.Num() < 3)
	{
		return;
	}

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// 这一列能不能站人：从上往下找第一格实心，它上面一格就是站立面。
	auto FindFloorY = [](const FRVRoomChunk& Chunk, int32 CellX, int32& OutFloorY)
	{
		if (CellX < 0 || CellX >= Chunk.Width)
		{
			return false;
		}
		for (int32 Y = 0; Y < Chunk.Height; ++Y)
		{
			if (Chunk.IsSolid(CellX, Y))
			{
				OutFloorY = Y + 1;
				return true;
			}
		}
		return false;
	};

	// 只挑中间那些够宽的直通房：起点房已经有枢纽台，终点房要留给传送门。
	TArray<int32> Candidates;
	for (int32 i = 1; i + 1 < Layout.Rooms.Num(); ++i)
	{
		const FRVRoomPlacement& Room = Layout.Rooms[i];
		if (!Library.IsValidIndex(Room.ChunkIndex))
		{
			continue;
		}
		const FRVRoomChunk& Chunk = Library[Room.ChunkIndex];
		if (Chunk.Tag != TEXT("straight") || Chunk.Width < 8)
		{
			continue;
		}
		Candidates.Add(i);
	}

	FRandomStream Rng(Seed * 31 + 7);

	TArray<float> PlacedX;

	// 落位：从想要的列往两边扫，找第一个"脚下有实心、头顶一格空"的列。
	// 直接用"房宽/2"当落点是错的 —— 掷坑、阶梯、柱阵房间里，中间那列经常是空的。
	auto TryFindSpot = [&](const FRVRoomPlacement& Room, const FRVRoomChunk& Chunk,
		int32 PreferX, int32& OutX, FVector& OutLoc) -> bool
	{
		for (int32 Step = 0; Step < Chunk.Width; ++Step)
		{
			for (int32 Sign = -1; Sign <= 1; Sign += 2)
			{
				const int32 X = PreferX + Step * Sign;
				if (X < 2 || X > Chunk.Width - 3)
				{
					continue;
				}

				int32 FloorY = 0;
				if (!FindFloorY(Chunk, X, FloorY))
				{
					continue;
				}
				if (Chunk.IsSolid(X, FloorY) || Chunk.IsSolid(X, FloorY + 1))
				{
					continue;
				}

				const float WorldX = (Room.Origin.X + X + 0.5f) * RV_CELL_SIZE;
				// 已经摆过的东西别挨太近：交互半径 120/140，两件离不到 320uu 时按 F 会点错。
				bool bTooClose = false;
				for (const float Other : PlacedX)
				{
					if (FMath::Abs(Other - WorldX) < 320.0f)
					{
						bTooClose = true;
						break;
					}
				}
				if (bTooClose)
				{
					continue;
				}

				OutX = X;
				OutLoc = FVector(WorldX, 0.0f, (Room.Origin.Y + FloorY) * RV_CELL_SIZE);
				return true;
			}
		}
		return false;
	};

	// 候选房顺序按种子打乱：同一个种子每次一致，不同种子摆在不同房。
	TArray<int32> Order = Candidates;
	for (int32 i = Order.Num() - 1; i > 0; --i)
	{
		Order.Swap(i, Rng.RandRange(0, i));
	}

	bool bChestPlaced = false;
	bool bShopPlaced = false;

	// 两遍：第一遍尽量分房摆（宝箱一间、商店另一间）；第二遍才允许同一间房的另一列 ——
	// 候选房只剩一间时也得把两件都摆出来，否则"商店"这个功能在某局里等于不存在。
	for (int32 Attempt = 0; Attempt < 2 && Candidates.Num() > 0; ++Attempt)
	{
		for (int32 Idx : Order)
		{
			if (bChestPlaced && bShopPlaced)
			{
				break;
			}

			const FRVRoomPlacement& Room = Layout.Rooms[Idx];
			if (!Library.IsValidIndex(Room.ChunkIndex))
			{
				continue;
			}
			const FRVRoomChunk& Chunk = Library[Room.ChunkIndex];

			int32 CellX = 0;
			FVector Location = FVector::ZeroVector;

			if (!bChestPlaced && TryFindSpot(Room, Chunk, Chunk.Width / 2, CellX, Location))
			{
				ARVChest* Chest = World->SpawnActor<ARVChest>(
					ARVChest::StaticClass(), Location, FRotator::ZeroRotator, Params);
				if (Chest)
				{
					// 4~6 个，1/3 概率带封印（花 8 换 12）：给玩家一个"值不值得赌"的选择。
					const bool bSealed = (Rng.RandRange(0, 2) == 0);
					Chest->InitChest(bSealed ? 12 : Rng.RandRange(4, 6), bSealed ? 8 : 0);
					Chests.Add(Chest);
					PlacedX.Add(Location.X);
					bChestPlaced = true;
					continue;
				}
			}

			if (!bShopPlaced && TryFindSpot(Room, Chunk, Chunk.Width * 2 / 3, CellX, Location))
			{
				ARVShop* Shop = World->SpawnActor<ARVShop>(
					ARVShop::StaticClass(), Location, FRotator::ZeroRotator, Params);
				if (Shop)
				{
					Shops.Add(Shop);
					PlacedX.Add(Location.X);
					bShopPlaced = true;
				}
			}
		}
	}

	// 终点房最右端立一道门。放在 Width-4 列：离右边缘 400uu，玩家进门前不会误触。
	{
		const int32 EndIdx = Layout.Rooms.Num() - 1;
		const FRVRoomPlacement& Room = Layout.Rooms[EndIdx];
		if (Library.IsValidIndex(Room.ChunkIndex))
		{
			const FRVRoomChunk& Chunk = Library[Room.ChunkIndex];

			// 门高 2.2 格：要从最右边往左扫，找第一列"脚下有地板、头顶三格空"的位置。
			// 固定在 Width-4 列在阶梯/柱子房里会半个门插进地里。
			int32 CellX = -1;
			int32 FloorY = 0;
			for (int32 X = Chunk.Width - 3; X >= 2 && CellX < 0; --X)
			{
				int32 FY = 0;
				if (!FindFloorY(Chunk, X, FY))
				{
					continue;
				}
				if (Chunk.IsSolid(X, FY) || Chunk.IsSolid(X, FY + 1) || Chunk.IsSolid(X, FY + 2))
				{
					continue;
				}
				CellX = X;
				FloorY = FY;
			}

			if (CellX >= 0)
			{
				const FVector Location(
					(Room.Origin.X + CellX + 0.5f) * RV_CELL_SIZE,
					0.0f,
					(Room.Origin.Y + FloorY) * RV_CELL_SIZE);

				Portal = World->SpawnActor<ARVPortal>(
					ARVPortal::StaticClass(), Location, FRotator::ZeroRotator, Params);
			}
		}
	}

	// 支线壁龛里的奖励（M6）：爬上去才有。主线那两只宝箱/商店照样还在 —— 支线是加餐，不是替代，
	// 所以"上不上"不会变成"不上去这局就亏了"。
	for (const FRVRoomPlacement& Branch : Layout.Branches)
	{
		if (!Library.IsValidIndex(Branch.ChunkIndex))
		{
			continue;
		}
		const FRVRoomChunk& Vault = Library[Branch.ChunkIndex];

		// 壁龛地板是最后一行薄板，站立面 = 它的顶面 = (Origin.Y + 1) * CELL。
		const FVector Location(
			(Branch.Origin.X + Vault.Width * 0.5f) * RV_CELL_SIZE,
			0.0f,
			(Branch.Origin.Y + 1) * RV_CELL_SIZE);

		if (Vault.Tag == TEXT("vault_shop"))
		{
			if (ARVShop* Shop = World->SpawnActor<ARVShop>(
				ARVShop::StaticClass(), Location, FRotator::ZeroRotator, Params))
			{
				Shops.Add(Shop);
			}
		}
		else if (ARVChest* Chest = World->SpawnActor<ARVChest>(
			ARVChest::StaticClass(), Location, FRotator::ZeroRotator, Params))
		{
			// 壁龛里的箱子**一律是封印箱**：12 颗细胞、8 个开锁费。
			// 普通箱（4~6 颗）不值得玩家专门爬一趟梯子。
			Chest->InitChest(12, 8);
			Chests.Add(Chest);
		}
	}

	UE_LOG(LogRV, Display, TEXT("[RV] props: chests=%d shops=%d portal=%d"),
		Chests.Num(), Shops.Num(), Portal ? 1 : 0);
}

int32 ARVGameMode::GetChestCount() const
{
	int32 Count = 0;
	for (const ARVChest* Chest : Chests)
	{
		if (IsValid(Chest))
		{
			++Count;
		}
	}
	return Count;
}

int32 ARVGameMode::GetShopCount() const
{
	int32 Count = 0;
	for (const ARVShop* Shop : Shops)
	{
		if (IsValid(Shop))
		{
			++Count;
		}
	}
	return Count;
}

// ---------------------------------------------------------------- M5 经济闭环

ARVPickup* ARVGameMode::SpawnPickup(const FVector& Location, int32 Cells)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return nullptr;
	}

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ARVPickup* Pickup = World->SpawnActor<ARVPickup>(
		ARVPickup::StaticClass(), Location, FRotator::ZeroRotator, Params);
	if (!Pickup)
	{
		return nullptr;
	}

	Pickup->InitCells(Cells);
	if (ARVPlayerChar* Player = Cast<ARVPlayerChar>(UGameplayStatics::GetPlayerPawn(this, 0)))
	{
		Pickup->SetTarget(Player);
	}
	Pickups.Add(Pickup);
	++PickupsSpawned;
	return Pickup;
}

void ARVGameMode::OnEnemyKilled(ARVEnemy* Enemy)
{
	if (!Enemy)
	{
		return;
	}

	const int32 Drop = Enemy->GetArchetypeData().CellDrop;
	if (Drop <= 0)
	{
		return;
	}

	// 敌人胶囊半高 80uu，中心减 80 就是脚底；再抬 12uu 免得晶石下半截埋进地板。
	const FVector Feet = Enemy->GetActorLocation() - FVector(0.0f, 0.0f, 80.0f - 12.0f);

	// 一次掉多个时横向摊开，否则叠成一块看起来只掉了一个。
	for (int32 i = 0; i < Drop; ++i)
	{
		const float Offset = (static_cast<float>(i) - (static_cast<float>(Drop) - 1.0f) * 0.5f) * 34.0f;
		SpawnPickup(Feet + FVector(Offset, 0.0f, 0.0f), 1);
	}

	UE_LOG(LogRV, Verbose, TEXT("[RV] enemy dropped %d cells"), Drop);
}

void ARVGameMode::OnPickupCollected(ARVPickup* Pickup, int32 Cells)
{
	if (!Pickup || !Progression)
	{
		return;
	}

	Progression->AddRunCells(Cells);
	// 金色 +N 飘字：捡东西必须立刻有反馈，否则玩家不知道自己捡到了没有。
	AddDamageNumber(Pickup->GetActorLocation() + FVector(0.0f, 0.0f, 40.0f),
		static_cast<float>(Cells), false, true);
}

int32 ARVGameMode::GetLivePickupCount() const
{
	int32 Count = 0;
	for (const ARVPickup* Pickup : Pickups)
	{
		if (IsValid(Pickup) && !Pickup->IsCollected())
		{
			++Count;
		}
	}
	return Count;
}

void ARVGameMode::StepPickups(float Dt)
{
	for (ARVPickup* Pickup : Pickups)
	{
		if (IsValid(Pickup))
		{
			Pickup->StepFixed(Dt);
		}
	}
}

void ARVGameMode::ClearPickups()
{
	for (ARVPickup* Pickup : Pickups)
	{
		if (IsValid(Pickup))
		{
			Pickup->Destroy();
		}
	}
	Pickups.Reset();
}

void ARVGameMode::PrunePickups()
{
	for (int32 i = Pickups.Num() - 1; i >= 0; --i)
	{
		ARVPickup* Pickup = Pickups[i];
		if (!IsValid(Pickup) || Pickup->IsCollected())
		{
			// 拾取过的已经被隐藏，这里只负责真正销毁
			if (IsValid(Pickup))
			{
				Pickup->Destroy();
			}
			Pickups.RemoveAt(i);
		}
	}
}

void ARVGameMode::OnPlayerDied()
{
	if (bDeathPending)
	{
		return;
	}

	bDeathPending = true;
	DeathTimer = RespawnDelay;
	DeathLostCells = Progression ? Progression->GetRunCells() : 0;

	// 细胞清零 + 记一次死亡。这一步之后就再也拿不回来了。
	if (Progression)
	{
		Progression->OnDeath();
	}
}

void ARVGameMode::StepDeathTimer(float Dt)
{
	if (!bDeathPending)
	{
		return;
	}
	DeathTimer -= Dt;
	if (DeathTimer <= 0.0f)
	{
		DeathTimer = 0.0f;
		bDeathPending = false;
		// 死了就重开一局（新地图），不在旧地图上复活 —— 否则"死了还能接着打"就不成立。
		RestartRun(CurrentSeed + 1);
	}
}

void ARVGameMode::RestartRun(int32 NewSeed)
{
	ClearPickups();
	if (FxPool)
	{
		FxPool->ClearAll();
	}
	for (ARVProjectile* Projectile : Projectiles)
	{
		if (IsValid(Projectile))
		{
			Projectile->Destroy();
		}
	}
	Projectiles.Reset();

	BuildGeneratedLevel(NewSeed);

	if (ARVPlayerChar* Player = Cast<ARVPlayerChar>(UGameplayStatics::GetPlayerPawn(this, 0)))
	{
		Player->ReviveAt(SpawnPoint);
	}

	// 相机瞬移过去，不然会从死点慢慢飘回来（那一秒全是黑屏）。
	CamFocus = SpawnPoint + FVector(0.0f, 0.0f, 60.0f);
	if (PixelRig)
	{
		PixelRig->SetFocusPoint(CamFocus);
	}
	if (LevelBuilder)
	{
		LevelBuilder->UpdateParallax(CamFocus.X);
	}

	UE_LOG(LogRV, Display, TEXT("[RV] run restarted seed=%d"), NewSeed);
}

void ARVGameMode::OnLevelCleared()
{
	if (!Progression)
	{
		return;
	}

	// 通关 = 活着把本轮细胞带回枢纽：这一刻才允许进存档。
	const int32 Banked = Progression->Deposit();
	const int32 NextSeed = CurrentSeed + 1;
	UE_LOG(LogRV, Display, TEXT("[RV] level cleared, banked %d cells, bank=%d"),
		Banked, Progression->GetBankCells());
	RestartRun(NextSeed);
}

void ARVGameMode::TryInteract()
{
	if (bDeathPending || !Progression)
	{
		return;
	}

	ARVPlayerChar* Player = Cast<ARVPlayerChar>(UGameplayStatics::GetPlayerPawn(this, 0));
	if (!Player || Player->IsDead())
	{
		return;
	}

	// 最近的可交互物件优先：摆得近时，玩家按 F 应该操作脚下/手边那一件。
	// 判定顺序与 Tick 里生成提示的顺序一致 —— 屏幕上看得到什么，按 F 就是它。
	AActor* BestActor = nullptr;
	int32 BestKind = 0;   // 0 = 解锁台, 1 = 宝箱, 2 = 商店
	float BestDist = TNumericLimits<float>::Max();

	for (ARVAltar* Altar : Altars)
	{
		if (!IsValid(Altar) || !Altar->IsPlayerInRange(Player))
		{
			continue;
		}
		const float Dist = FVector::Dist2D(Altar->GetActorLocation(), Player->GetActorLocation());
		if (Dist < BestDist)
		{
			BestDist = Dist;
			BestActor = Altar;
			BestKind = 0;
		}
	}
	for (ARVChest* Chest : Chests)
	{
		if (!IsValid(Chest) || Chest->IsOpened() || !Chest->IsPlayerInRange(Player))
		{
			continue;
		}
		const float Dist = FVector::Dist2D(Chest->GetActorLocation(), Player->GetActorLocation());
		if (Dist < BestDist)
		{
			BestDist = Dist;
			BestActor = Chest;
			BestKind = 1;
		}
	}
	for (ARVShop* Shop : Shops)
	{
		if (!IsValid(Shop) || Shop->GetUnsoldCount() == 0 || !Shop->IsPlayerInRange(Player))
		{
			continue;
		}
		const float Dist = FVector::Dist2D(Shop->GetActorLocation(), Player->GetActorLocation());
		if (Dist < BestDist)
		{
			BestDist = Dist;
			BestActor = Shop;
			BestKind = 2;
		}
	}

	if (!BestActor)
	{
		return;
	}

	bool bOk = false;
	if (BestKind == 0)
	{
		bOk = CastChecked<ARVAltar>(BestActor)->Interact(Progression, Player);
	}
	else if (BestKind == 1)
	{
		bOk = CastChecked<ARVChest>(BestActor)->Interact(Progression, Player);
	}
	else
	{
		bOk = CastChecked<ARVShop>(BestActor)->Interact(Progression, Player);
	}

	UE_LOG(LogRV, Display, TEXT("[RV] interact kind=%d ok=%d (%s)"),
		BestKind, bOk ? 1 : 0, *Progression->GetLastFailReason());
}

ARVProjectile* ARVGameMode::SpawnProjectile(const FVector& Start, const FVector& Velocity, float Damage,
	int32 Team, const FString& SpecName)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return nullptr;
	}

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ARVProjectile* Proj = World->SpawnActor<ARVProjectile>(
		ARVProjectile::StaticClass(), Start, FRotator::ZeroRotator, Params);
	if (Proj)
	{
		Proj->Init(Velocity, Damage, Team, SpecName);
		Projectiles.Add(Proj);
		++ProjectilesSpawned;
	}
	return Proj;
}

void ARVGameMode::StepProjectiles(float Dt)
{
	for (int32 i = Projectiles.Num() - 1; i >= 0; --i)
	{
		ARVProjectile* Proj = Projectiles[i];
		if (!IsValid(Proj) || Proj->IsActorBeingDestroyed())
		{
			Projectiles.RemoveAt(i);
			continue;
		}
		Proj->SetExternallyStepped(true);
		Proj->StepFixed(Dt);
		if (Proj->IsActorBeingDestroyed())
		{
			Projectiles.RemoveAt(i);
		}
	}
}

int32 ARVGameMode::GetLiveProjectileCount() const
{
	int32 Count = 0;
	for (const TObjectPtr<ARVProjectile>& Proj : Projectiles)
	{
		if (IsValid(Proj) && !Proj->IsActorBeingDestroyed())
		{
			++Count;
		}
	}
	return Count;
}

void ARVGameMode::TriggerHitStop(float Duration, float Scale){
	if (!bHitStopEnabled || Duration <= 0.0f)
	{
		return;
	}
	HitStopRemaining = FMath::Max(HitStopRemaining, Duration);
	UGameplayStatics::SetGlobalTimeDilation(this, FMath::Clamp(Scale, 0.01f, 1.0f));
}

void ARVGameMode::AddDamageNumber(const FVector& World, float Value, bool bCrit, bool bPickup)
{
	FRVDamageNumber Number;
	Number.World = World;
	Number.Value = Value;
	Number.Age = 0.0f;
	Number.bCrit = bCrit;
	Number.bPickup = bPickup;
	DamageNumbers.Add(Number);
}

void ARVGameMode::AddBlock(const FVector& Center, const FVector& Size, const FLinearColor& Tint)
{
	UWorld* World = GetWorld();
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (!World || !Cube)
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
	Mesh->SetStaticMesh(Cube);
	Mesh->SetCollisionProfileName(TEXT("BlockAll"));
	Mesh->SetCastShadow(false);
	Mesh->SetWorldScale3D(Size / 100.0f);
	Mesh->SetWorldLocation(Center);

	if (UMaterialInstanceDynamic* MID = RVArtMaterial::MakeShaded(Actor, Tint))
	{
		Mesh->SetMaterial(0, MID);
	}
}

// ---------------------------------------------------------------- M0 探针

void ARVGameMode::RunProbe()
{
	ProbePass = 0;
	ProbeFail = 0;

	ARVPixelRig* Rig = PixelRig;
	if (!Rig || !Rig->RenderTarget)
	{
		UE_LOG(LogRV, Error, TEXT("[RVPROBE] FAIL no-rig"));
		ProbeSummary = TEXT("RVPROBE_FAIL no-rig");
		ProbeFail = 1;
		return;
	}

	UTextureRenderTarget2D* RT = Rig->RenderTarget;

	auto Check = [this](bool bOk, const FString& Name, const FString& Detail)
	{
		if (bOk)
		{
			++ProbePass;
			UE_LOG(LogRV, Display, TEXT("[RVPROBE] PASS %s  %s"), *Name, *Detail);
		}
		else
		{
			++ProbeFail;
			UE_LOG(LogRV, Error, TEXT("[RVPROBE] FAIL %s  %s"), *Name, *Detail);
		}
	};

	Check(RT->SizeX == Rig->InternalWidth && RT->SizeY == Rig->InternalHeight, TEXT("rt-size"),
		FString::Printf(TEXT("%dx%d"), RT->SizeX, RT->SizeY));

	Check(FMath::IsNearlyEqual(Rig->Capture->OrthoWidth, 1920.0f, 0.5f), TEXT("ortho-width-1920uu"),
		FString::Printf(TEXT("%.1f"), Rig->Capture->OrthoWidth));

	Check(RT->Filter == TF_Nearest, TEXT("rt-filter-nearest"),
		RT->Filter == TF_Nearest ? TEXT("TF_Nearest") : TEXT("NOT nearest"));

	const FVector Q = Rig->QuantizeToPixelGrid(FVector(1.7f, -3.1f, 5.9f));
	Check(Q.Equals(FVector(0.0f, -4.0f, 4.0f), 0.01f), TEXT("camera-quantize-4uu"),
		FString::Printf(TEXT("(%.1f, %.1f, %.1f)"), Q.X, Q.Y, Q.Z));

	FTextureRenderTargetResource* Res = RT->GameThread_GetRenderTargetResource();
	TArray<FColor> Pixels;
	if (!Res || !Res->ReadPixels(Pixels) || Pixels.Num() != RT->SizeX * RT->SizeY)
	{
		Check(false, TEXT("pixel-readback"), FString::Printf(TEXT("got %d px"), Pixels.Num()));
	}
	else
	{
		FRVBBox Red;
		FRVBBox Green;
		FRVBBox Blue;
		MeasureChannel(Pixels, RT->SizeX, RT->SizeY, 0, Red);
		MeasureChannel(Pixels, RT->SizeX, RT->SizeY, 1, Green);
		MeasureChannel(Pixels, RT->SizeX, RT->SizeY, 2, Blue);

		Check(FMath::Abs(Red.Width() - 50) <= 1 && FMath::Abs(Red.Height() - 50) <= 1,
			TEXT("200uu-shows-50px"), FString::Printf(TEXT("%dx%d"), Red.Width(), Red.Height()));
		Check(FMath::Abs(Blue.Width() - 100) <= 1 && FMath::Abs(Blue.Height() - 100) <= 1,
			TEXT("400uu-shows-100px"), FString::Printf(TEXT("%dx%d"), Blue.Width(), Blue.Height()));
		Check(FMath::Abs(Green.Width() - 25) <= 1 && FMath::Abs(Green.Height() - 25) <= 1,
			TEXT("100uu-shows-25px"), FString::Printf(TEXT("%dx%d"), Green.Width(), Green.Height()));
	}

	// --- 字形表：HUD 全部文字都走它，缺一个字符就等于某个数字/提示画不出来 ---
	{
		// M5 起 HUD 要成句（YOU DIED / CELLS / 解锁台提示），所以字母表也在检查范围内
		const FString Required = TEXT("0123456789+-/!%x.:? ABCDEFGHIJKLMNOPQRSTUVWXYZ");
		int32 Missing = 0;
		bool bInside = true;
		for (int32 i = 0; i < Required.Len(); ++i)
		{
			// 空格的字形本来就是全 0，不能拿"点亮数为 0"当成缺失
			if (Required[i] == TEXT(' '))
			{
				continue;
			}

			const uint8* Rows = RVGlyphs::Get(Required[i]);
			if (!Rows)
			{
				++Missing;
				continue;
			}
			int32 Lit = 0;
			for (int32 Row = 0; Row < RVGlyphs::GlyphH; ++Row)
			{
				if ((Rows[Row] & 0xE0) != 0)
				{
					bInside = false;   // 用了第 5 列以后，字形会比 5 宽
				}
				uint8 Bits = Rows[Row];
				while (Bits != 0)
				{
					Lit += (Bits & 1);
					Bits >>= 1;
				}
			}
			if (Lit == 0)
			{
				++Missing;   // 全空字形等于没这个字符
			}
		}
		Check(Missing == 0 && bInside, TEXT("glyphs-complete"),
			FString::Printf(TEXT("missing=%d inside5col=%d glyphs=%d"),
				Missing, bInside ? 1 : 0, RVGlyphs::GetGlyphCount()));

		// "100/100"：7 个字形 x 5 列 + 6 个字距 = 41 内部像素
		const int32 W = RVGlyphs::Measure(TEXT("100/100"));
		Check(W == 41, TEXT("glyph-width"), FString::Printf(TEXT("%dpx (expect 41)"), W));
	}

	ProbeSummary = FString::Printf(TEXT("M0 probe pass=%d fail=%d"), ProbePass, ProbeFail);
	if (ProbeFail == 0)
	{
		UE_LOG(LogRV, Display, TEXT("RVPROBE_OK pass=%d"), ProbePass);
	}
	else
	{
		UE_LOG(LogRV, Error, TEXT("RVPROBE_FAIL pass=%d fail=%d"), ProbePass, ProbeFail);
	}
}

// ---------------------------------------------------------------- M1 探针

void ARVGameMode::RunM1Probe()
{
	ARVPlayerChar* Player = Cast<ARVPlayerChar>(UGameplayStatics::GetPlayerPawn(this, 0));
	if (!Player || !Player->Move)
	{
		ProbeFail = 1;
		ProbeSummary = TEXT("M1 probe FAIL no-player");
		UE_LOG(LogRV, Error, TEXT("[RVPROBE_M1] FAIL no-player"));
		return;
	}

	URVMovementComponent* M = Player->Move;
	Player->bSimulatedInput = true;
	M->SetSimulatedExternal(true);

	ProbePass = 0;
	ProbeFail = 0;

	auto Check = [this](bool bOk, const FString& Name, const FString& Detail)
	{
		if (bOk)
		{
			++ProbePass;
			UE_LOG(LogRV, Display, TEXT("[RVPROBE_M1] PASS %s  %s"), *Name, *Detail);
		}
		else
		{
			++ProbeFail;
			UE_LOG(LogRV, Error, TEXT("[RVPROBE_M1] FAIL %s  %s"), *Name, *Detail);
		}
	};

	const float Dt = 1.0f / 120.0f;
	const FVector Ground(-500.0f, 0.0f, 100.0f);

	auto StepOnce = [M, Dt](const FRVInputState& In)
	{
		M->SetInput(In);
		M->StepFixed(Dt);
	};

	auto StepTrackZ = [M, Dt, Player](const FRVInputState& In) -> float
	{
		M->SetInput(In);
		M->StepFixed(Dt);
		return Player->GetActorLocation().Z;
	};

	auto RunN = [&StepOnce](FRVInputState In, int32 Count)
	{
		for (int32 i = 0; i < Count; ++i)
		{
			if (i > 0)
			{
				In.ClearEdges();
			}
			StepOnce(In);
		}
	};

	// --- 1. 地面速度 ---
	M->ResetState(Ground);
	{
		FRVInputState In;
		In.MoveX = -1.0f;
		RunN(In, 180);
	}
	const float RunVX = M->GetRVVelocity().X;
	Check(FMath::Abs(RunVX + RVTune::Speed()) < 8.0f, TEXT("run-speed"),
		FString::Printf(TEXT("vx=%.1f target=%.1f"), RunVX, -RVTune::Speed()));

	// --- 2. 满按跳跃高度 ---
	M->ResetState(Ground);
	float Peak = Ground.Z;
	{
		FRVInputState In;
		In.bJumpPressed = true;
		In.bJumpHeld = true;
		for (int32 i = 0; i < 240; ++i)
		{
			if (i > 0)
			{
				In.ClearEdges();
			}
			Peak = FMath::Max(Peak, StepTrackZ(In));
		}
	}
	const float JumpHeight = Peak - Ground.Z;
	Check(JumpHeight > 150.0f && JumpHeight < 215.0f, TEXT("jump-height"),
		FString::Printf(TEXT("%.1fuu (theory %.1f)"), JumpHeight,
			1030.0f * 1030.0f / (2.0f * RVTune::Gravity())));

	// --- 3. 可变跳跃高度（点一下 vs 按住） ---
	M->ResetState(Ground);
	float ShortPeak = Ground.Z;
	{
		FRVInputState Tap;
		Tap.bJumpPressed = true;
		Tap.bJumpHeld = true;
		RunN(Tap, 1);

		FRVInputState Release;
		Release.bJumpHeld = false;
		for (int32 i = 0; i < 240; ++i)
		{
			ShortPeak = FMath::Max(ShortPeak, StepTrackZ(Release));
		}
	}
	const float TapHeight = ShortPeak - Ground.Z;
	Check(TapHeight > 10.0f && TapHeight < 110.0f, TEXT("variable-jump-cut"),
		FString::Printf(TEXT("tap=%.1fuu vs hold=%.1fuu"), TapHeight, JumpHeight));

	// --- 4. Coyote time：走出断崖后仍能起跳 ---
	M->ResetState(FVector(2300.0f, 0.0f, 400.0f));
	int32 OffLedgeSteps = 0;
	float CoyoteVZ = 0.0f;
	{
		FRVInputState Walk;
		Walk.MoveX = 1.0f;
		StepOnce(Walk);
		while (M->IsOnGround() && OffLedgeSteps < 300)
		{
			StepOnce(Walk);
			++OffLedgeSteps;
		}

		FRVInputState Jump;
		Jump.MoveX = 1.0f;
		Jump.bJumpPressed = true;
		Jump.bJumpHeld = true;
		StepOnce(Jump);
		CoyoteVZ = M->GetRVVelocity().Z;
	}
	Check(CoyoteVZ > 900.0f, TEXT("coyote-jump-after-ledge"),
		FString::Printf(TEXT("off-ledge-after %d steps, vz=%.1f"), OffLedgeSteps, CoyoteVZ));

	// --- 5. 跳跃缓冲：太早按，落地不应该起跳 ---
	M->ResetState(FVector(-500.0f, 0.0f, 400.0f));
	float EarlyMaxVZ = -1.0e9f;
	{
		FRVInputState Jump;
		Jump.bJumpPressed = true;
		Jump.bJumpHeld = true;
		StepOnce(Jump);
		EarlyMaxVZ = M->GetRVVelocity().Z;

		FRVInputState Hold;
		Hold.bJumpHeld = true;
		for (int32 i = 0; i < 200; ++i)
		{
			StepOnce(Hold);
			EarlyMaxVZ = FMath::Max(EarlyMaxVZ, M->GetRVVelocity().Z);
		}
	}
	Check(EarlyMaxVZ < 100.0f, TEXT("buffer-too-early-does-not-jump"),
		FString::Printf(TEXT("max vz=%.1f"), EarlyMaxVZ));

	// --- 6. 跳跃缓冲：临落地按，落地瞬间应该起跳 ---
	M->ResetState(FVector(-500.0f, 0.0f, 400.0f));
	float LateMaxVZ = -1.0e9f;
	{
		FRVInputState Fall;
		int32 Guard = 0;
		while (Player->GetActorLocation().Z > 170.0f && Guard++ < 400)
		{
			StepOnce(Fall);
		}

		FRVInputState Jump;
		Jump.bJumpPressed = true;
		Jump.bJumpHeld = true;
		StepOnce(Jump);
		LateMaxVZ = M->GetRVVelocity().Z;

		FRVInputState Hold;
		Hold.bJumpHeld = true;
		for (int32 i = 0; i < 60; ++i)
		{
			StepOnce(Hold);
			LateMaxVZ = FMath::Max(LateMaxVZ, M->GetRVVelocity().Z);
		}
	}
	Check(LateMaxVZ > 800.0f, TEXT("buffer-just-in-time-jumps"),
		FString::Printf(TEXT("max vz=%.1f"), LateMaxVZ));

	// --- 7~9. 翻滚无敌帧窗口 ---
	// 采样点按 elapsed 精确排布：0.008 / 0.042 / 0.067 / 0.208 / 0.333
	M->ResetState(Ground);
	bool bRollStarted = false;
	float RollT[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
	bool bRollInv[4] = { true, true, true, true };
	bool bRollInvEnd = true;
	{
		FRVInputState Idle;
		RunN(Idle, 20);

		FRVInputState Roll;
		Roll.bRollPressed = true;
		StepOnce(Roll);
		bRollStarted = M->IsRolling();
		RollT[0] = M->GetRollElapsed();
		bRollInv[0] = M->IsInvulnerable();

		RunN(Idle, 4);   // 0.042s，仍在无敌窗口之前
		RollT[1] = M->GetRollElapsed();
		bRollInv[1] = M->IsInvulnerable();

		RunN(Idle, 3);   // 0.067s，进入无敌
		RollT[2] = M->GetRollElapsed();
		bRollInv[2] = M->IsInvulnerable();

		RunN(Idle, 17);  // 0.208s，仍在无敌
		RollT[3] = M->GetRollElapsed();
		bRollInv[3] = M->IsInvulnerable();

		RunN(Idle, 15);  // 0.333s，已过无敌但还在翻滚
		bRollInvEnd = M->IsInvulnerable();
	}
	Check(bRollStarted &&
			!bRollInv[0] && !bRollInv[1] && bRollInv[2] && bRollInv[3] && !bRollInvEnd,
		TEXT("roll-iframe-window"),
		FString::Printf(TEXT("t=%.3f/%d %.3f/%d %.3f/%d %.3f/%d end=%.3f/%d"),
			RollT[0], bRollInv[0] ? 1 : 0, RollT[1], bRollInv[1] ? 1 : 0,
			RollT[2], bRollInv[2] ? 1 : 0, RollT[3], bRollInv[3] ? 1 : 0,
			M->GetRollElapsed(), bRollInvEnd ? 1 : 0));

	// --- 10. 翻滚位移 ---
	M->ResetState(Ground);
	float RollTravel = 0.0f;
	{
		FRVInputState Idle;
		RunN(Idle, 10);
		FRVInputState Roll;
		Roll.bRollPressed = true;
		StepOnce(Roll);

		const float X0 = Player->GetActorLocation().X;
		int32 Guard = 0;
		while (M->IsRolling() && Guard++ < 200)
		{
			StepOnce(Idle);
		}
		RollTravel = FMath::Abs(Player->GetActorLocation().X - X0);
	}
	Check(FMath::Abs(RollTravel - RVTune::RollDist()) < 45.0f, TEXT("roll-distance"),
		FString::Printf(TEXT("%.1fuu target %.1f"), RollTravel, RVTune::RollDist()));

	// --- 10c. 起跳与落地各溅一次尘土（纯表现，不该影响上面的物理断言） ---
	if (FxPool)
	{
		M->ResetState(Ground);
		Player->TickFx(Dt);          // 让"是否在地面"的快照先归位
		Player->TickFx(Dt);
		FxPool->ClearAll();
		const int32 Before = FxPool->GetTotalSpawned();

		{
			FRVInputState Jump;
			Jump.bJumpPressed = true;
			Jump.bJumpHeld = true;
			for (int32 i = 0; i < 400; ++i)
			{
				if (i > 0)
				{
					Jump.ClearEdges();
				}
				M->SetInput(Jump);
				M->StepFixed(Dt);
				Player->TickFx(Dt);
			}
		}

		// 起跳 3 块 + 落地 5 块；>= 6 说明两个时机都抓到了
		const int32 Spawned = FxPool->GetTotalSpawned() - Before;
		Check(Spawned >= 6, TEXT("jump-and-land-dust"),
			FString::Printf(TEXT("spawned=%d"), Spawned));
		FxPool->ClearAll();
	}
	else
	{
		Check(false, TEXT("jump-and-land-dust"), TEXT("no pool"));
	}

	// --- 11. 相机吸附：给定焦点，位置必须落在 4uu 网格上 ---
	// 不依赖"相机 Tick 已经跑过"，直接算给确定答案。
	if (PixelRig)
	{
		PixelRig->SetFocusPoint(FVector(-1234.5f, 0.0f, 777.7f));
		PixelRig->SnapToFocus();
		const FVector L = PixelRig->GetActorLocation();
		// -1234.5 -> -1236，777.7 -> 776，Y 固定 -2000
		const bool bSnapped = L.Equals(FVector(-1236.0f, -2000.0f, 776.0f), 0.01f);
		Check(bSnapped, TEXT("camera-snap-to-4uu-grid"),
			FString::Printf(TEXT("(%.2f, %.2f, %.2f)"), L.X, L.Y, L.Z));
	}
	else
	{
		Check(false, TEXT("camera-snap-to-4uu-grid"), TEXT("no rig"));
	}

	// 交还控制权，截图里角色应该是站着的
	Player->bSimulatedInput = false;
	M->SetSimulatedExternal(false);
	M->ResetState(SpawnPoint);
	CamFocus = SpawnPoint + FVector(0.0f, 0.0f, 60.0f);
	if (PixelRig)
	{
		PixelRig->SetFocusPoint(CamFocus);
	}

	ProbeSummary = FString::Printf(TEXT("M1 probe pass=%d fail=%d"), ProbePass, ProbeFail);
	if (ProbeFail == 0)
	{
		UE_LOG(LogRV, Display, TEXT("RVPROBE_M1_OK pass=%d"), ProbePass);
	}
	else
	{
		UE_LOG(LogRV, Error, TEXT("RVPROBE_M1_FAIL pass=%d fail=%d"), ProbePass, ProbeFail);
	}
}

// ---------------------------------------------------------------- M2 探针

void ARVGameMode::RunM2Probe()
{
	ARVPlayerChar* Player = Cast<ARVPlayerChar>(UGameplayStatics::GetPlayerPawn(this, 0));
	if (!Player || !Player->Move || !Player->Weapon || !FrontDummy || !BackDummy)
	{
		ProbeFail = 1;
		ProbeSummary = TEXT("M2 probe FAIL missing actor");
		UE_LOG(LogRV, Error, TEXT("[RVPROBE_M2] FAIL missing actor"));
		return;
	}

	URVMovementComponent* M = Player->Move;
	URVWeaponComponent* W = Player->Weapon;
	ARVDummy* Front = FrontDummy;
	ARVDummy* Back = BackDummy;

	Player->bSimulatedInput = true;
	M->SetSimulatedExternal(true);
	W->SetSimulatedExternal(true);
	W->AdvanceScale = 0.0f;   // 隔离前冲，只验状态机与判定
	bHitStopEnabled = false;

	ProbePass = 0;
	ProbeFail = 0;

	auto Check = [this](bool bOk, const FString& Name, const FString& Detail)
	{
		if (bOk)
		{
			++ProbePass;
			UE_LOG(LogRV, Display, TEXT("[RVPROBE_M2] PASS %s  %s"), *Name, *Detail);
		}
		else
		{
			++ProbeFail;
			UE_LOG(LogRV, Error, TEXT("[RVPROBE_M2] FAIL %s  %s"), *Name, *Detail);
		}
	};

	const float Dt = 1.0f / 120.0f;

	auto ResetAll = [&]()
	{
		M->ResetState(SpawnPoint);
		M->SetFacing(1);   // 朝向是跨测试残留的，必须显式复位
		W->ResetWeapon();
		Front->ResetDummy();
		Back->ResetDummy();
	};

	auto Tick1 = [&](int32 Count, float MoveX = 0.0f)
	{
		for (int32 i = 0; i < Count; ++i)
		{
			FRVInputState In;
			In.MoveX = MoveX;
			M->SetInput(In);
			M->StepFixed(Dt);
			W->StepFixed(Dt);
		}
	};

	// --- 1. 出手必须从第 0 段开始 ---
	ResetAll();
	W->QueueAttack();
	Tick1(1);
	Check(W->GetPhase() == ERVWeaponPhase::Windup && W->GetComboIndex() == 0,
		TEXT("attack-starts-at-combo-0"),
		FString::Printf(TEXT("phase=%d combo=%d"), static_cast<int32>(W->GetPhase()), W->GetComboIndex()));

	// --- 2. 三段式时间表：前摇 -> 判定 -> 后摇 -> 待机 ---
	int32 Guard = 0;
	while (W->GetPhase() == ERVWeaponPhase::Windup && Guard++ < 200)
	{
		Tick1(1);
	}
	const bool bReachedActive = (W->GetPhase() == ERVWeaponPhase::Active);
	Guard = 0;
	while (W->GetPhase() != ERVWeaponPhase::Idle && Guard++ < 400)
	{
		Tick1(1);
	}
	Check(bReachedActive && W->GetPhase() == ERVWeaponPhase::Idle, TEXT("phase-schedule"),
		FString::Printf(TEXT("active=%d, steps-to-idle=%d"), bReachedActive, Guard));

	// --- 3. 一次挥击只命中一次（判定窗持续 8 步也不许重复扣血） ---
	ResetAll();
	W->QueueAttack();
	Tick1(60);
	const float SingleDamage = Front->GetMaxHealth() - Front->GetHealth();
	Check(Front->GetHitCount() == 1 && FMath::IsNearlyEqual(SingleDamage, 10.0f, 0.01f),
		TEXT("one-hit-per-swing"),
		FString::Printf(TEXT("hits=%d dmg=%.1f"), Front->GetHitCount(), SingleDamage));

	// --- 4. 击退方向跟随朝向 ---
	Check(Front->GetLastKnockDir() == 1, TEXT("knockback-follows-facing"),
		FString::Printf(TEXT("dir=%d"), Front->GetLastKnockDir()));

	// --- 5. 后摇取消接第二段、第三段 ---
	ResetAll();
	W->QueueAttack();
	Tick1(1);
	const int32 I0 = W->GetComboIndex();
	Tick1(10);
	W->QueueAttack();
	Guard = 0;
	while (W->GetComboIndex() == I0 && Guard++ < 400)
	{
		Tick1(1);
	}
	const bool bChain1 = (W->GetComboIndex() == 1);

	// 第二段打出去之后再按，模拟"看到命中才接下一段"
	Tick1(10);
	W->QueueAttack();
	Guard = 0;
	while (W->GetComboIndex() == 1 && Guard++ < 400)
	{
		Tick1(1);
	}
	Check(bChain1 && W->GetComboIndex() == 2, TEXT("combo-cancel-chain"),
		FString::Printf(TEXT("0->%d->%d"), bChain1 ? 1 : 0, W->GetComboIndex()));

	// --- 6. 三连击总伤害 = 10 + 12 + 22 ---
	Tick1(200);
	const float ComboDamage = Front->GetMaxHealth() - Front->GetHealth();
	Check(Front->GetHitCount() == 3 && FMath::IsNearlyEqual(ComboDamage, 44.0f, 0.5f),
		TEXT("combo-3-total-44"),
		FString::Printf(TEXT("hits=%d dmg=%.1f"), Front->GetHitCount(), ComboDamage));

	// --- 7. 判定框跟随朝向：朝左打，前面的木桩不该掉血 ---
	ResetAll();
	Tick1(20, -1.0f);          // 先往左跑几步把朝向翻成 -1
	M->ResetState(SpawnPoint); // 回原位，朝向保留
	W->ResetWeapon();
	W->QueueAttack();
	Tick1(60);
	Check(Front->GetHitCount() == 0 && Back->GetHitCount() == 1, TEXT("facing-left-hits-back-only"),
		FString::Printf(TEXT("front=%d back=%d"), Front->GetHitCount(), Back->GetHitCount()));

	// --- 8. 顿帧：命中瞬间全局时间被压下去 ---
	ResetAll();
	UGameplayStatics::SetGlobalTimeDilation(this, 1.0f);
	bHitStopEnabled = true;
	W->QueueAttack();
	Guard = 0;
	while (Front->GetHitCount() == 0 && Guard++ < 400)
	{
		Tick1(1);
	}
	const float Dilation = UGameplayStatics::GetGlobalTimeDilation(this);
	Check(Dilation < 0.5f && Guard < 60, TEXT("hitstop-freezes-time"),
		FString::Printf(TEXT("dilation=%.3f after %d steps (should be <60)"), Dilation, Guard));

	// 立刻还原，否则后面所有东西都在 0.06 倍速里跑
	bHitStopEnabled = false;
	HitStopRemaining = 0.0f;
	UGameplayStatics::SetGlobalTimeDilation(this, 1.0f);

	// --- 9. 武器确实挂在持刀手上 ---
	URVArtRigComponent* Rig = Player->ArtRig;
	Check(Rig && Rig->GetAttachedParentId() == TEXT("armR")
			&& Rig->GetAttachedBoxCount() >= 3 && Rig->HasAttachedTip(),
		TEXT("weapon-attached-to-armR"),
		Rig ? FString::Printf(TEXT("parent=%s boxes=%d tip=%d spec=%s"),
			*Rig->GetAttachedParentId().ToString(), Rig->GetAttachedBoxCount(),
			Rig->HasAttachedTip() ? 1 : 0, *Rig->GetAttachedSpecName())
			: TEXT("no rig"));

	// --- 10. 挥击方向：前摇往后上方举刀，判定窗口末尾已经劈到身前 ---
	// 注意：不能用 GetRelativeRotation().Pitch 判 —— UE 会把 -110 的 pitch 归一化成
	// 「pitch -70 + yaw 180」，角度读回来是错的。要量方向向量本身。
	if (Rig)
	{
		auto ArmDir = [Rig]() -> FVector
		{
			if (const USceneComponent* Arm = Rig->GetPart(TEXT("armR")))
			{
				return Arm->GetRelativeTransform().TransformVectorNoScale(FVector(0.0f, 0.0f, -1.0f));
			}
			return FVector::ZeroVector;
		};

		Rig->AnimateSwing(ERVWeaponPhase::Windup, 0.06f, 0.06f, 0.07f, 0.16f);
		const FVector WindupDir = ArmDir();
		Rig->AnimateSwing(ERVWeaponPhase::Active, 0.07f, 0.06f, 0.07f, 0.16f);
		const FVector ActiveEndDir = ArmDir();
		Rig->AnimateSwing(ERVWeaponPhase::Idle, 0.0f, 0.06f, 0.07f, 0.16f);

		// 前摇：手在身后（-X）且高于肩（+Z）；出手末：手在身前（+X）且低于肩（-Z）
		Check(WindupDir.X < -0.5f && WindupDir.Z > 0.1f && ActiveEndDir.X > 0.5f && ActiveEndDir.Z < -0.1f,
			TEXT("swing-back-then-forward"),
			FString::Printf(TEXT("windup=(%.2f,%.2f) activeEnd=(%.2f,%.2f)"),
				WindupDir.X, WindupDir.Z, ActiveEndDir.X, ActiveEndDir.Z));
	}
	else
	{
		Check(false, TEXT("swing-back-then-forward"), TEXT("no rig"));
	}

	// --- 10b. 朝向翻转走 X 镜像：持刀手仍在相机一侧（-Y），挥砍方向跟着前后对调 ---
	// 旧的实现是把 VisualRoot 转 180°，那样 armR(y=-17) 会转到 +Y，剑整个被身体挡住。
	if (Rig)
	{
		Rig->SetMirrored(true);
		float SideY = 0.0f;
		if (const USceneComponent* Arm = Rig->GetPart(TEXT("armR")))
		{
			if (const USceneComponent* Torso = Rig->GetPart(TEXT("torso")))
			{
				SideY = Arm->GetComponentLocation().Y - Torso->GetComponentLocation().Y;
			}
		}
		Rig->AnimateSwing(ERVWeaponPhase::Windup, 0.06f, 0.06f, 0.07f, 0.16f);
		FVector LeftWindup = FVector::ZeroVector;
		if (const USceneComponent* Arm = Rig->GetPart(TEXT("armR")))
		{
			LeftWindup = Arm->GetRelativeTransform().TransformVectorNoScale(FVector(0.0f, 0.0f, -1.0f));
		}
		Rig->AnimateSwing(ERVWeaponPhase::Idle, 0.0f, 0.06f, 0.07f, 0.16f);
		Rig->SetMirrored(false);

		Check(SideY < -10.0f && LeftWindup.X > 0.5f && LeftWindup.Z > 0.1f,
			TEXT("mirror-keeps-sword-arm-near"),
			FString::Printf(TEXT("armSideY=%.1f leftWindup=(%.2f,%.2f)"), SideY, LeftWindup.X, LeftWindup.Z));
	}
	else
	{
		Check(false, TEXT("mirror-keeps-sword-arm-near"), TEXT("no rig"));
	}

	// --- 11. 弧线：判定窗口内生成，离开窗口 0.25s 后全部消失 ---
	if (Rig && FxPool)
	{
		FxPool->ClearAll();
		Rig->AnimateSwing(ERVWeaponPhase::Active, 0.0f, 0.06f, 0.07f, 0.16f);
		Rig->AnimateSwing(ERVWeaponPhase::Active, 0.02f, 0.06f, 0.07f, 0.16f);
		const int32 TrailLive = FxPool->GetLiveCount();
		Rig->AnimateSwing(ERVWeaponPhase::Idle, 0.0f, 0.06f, 0.07f, 0.16f);
		FxPool->StepFx(0.25f);
		Check(TrailLive > 0 && FxPool->GetLiveCount() == 0, TEXT("trail-spawns-and-expires"),
			FString::Printf(TEXT("live=%d then %d"), TrailLive, FxPool->GetLiveCount()));
	}
	else
	{
		Check(false, TEXT("trail-spawns-and-expires"), TEXT("no rig or pool"));
	}

	// --- 11b. 翻滚留三帧残影（每帧两块：躯干 + 头） ---
	if (FxPool)
	{
		ResetAll();
		// 先让落地快照归位，否则"刚落地"会多溅一次尘土，把残影数掩盖掉
		Player->TickFx(Dt);
		Player->TickFx(Dt);
		FxPool->ClearAll();
		const int32 Before = FxPool->GetTotalSpawned();

		FRVInputState Roll;
		Roll.bRollPressed = true;
		M->SetInput(Roll);
		M->StepFixed(Dt);
		Player->TickFx(Dt);

		FRVInputState Idle;
		for (int32 i = 0; i < 80 && M->IsRolling(); ++i)
		{
			M->SetInput(Idle);
			M->StepFixed(Dt);
			Player->TickFx(Dt);
		}

		const int32 Spawned = FxPool->GetTotalSpawned() - Before;
		Check(Spawned >= 6, TEXT("roll-spawns-afterimages"),
			FString::Printf(TEXT("%d boxes = 3 frames x 2 (rolling end=%d)"),
				Spawned, M->IsRolling() ? 1 : 0));
		FxPool->ClearAll();
	}
	else
	{
		Check(false, TEXT("roll-spawns-afterimages"), TEXT("no pool"));
	}

	// --- 12. 命中火花：一次真实命中至少溅出 4 个 ---
	if (FxPool)
	{
		const int32 SparksBefore = FxPool->GetTotalSpawned();
		ResetAll();
		W->QueueAttack();
		Tick1(60);
		const int32 Sparks = FxPool->GetTotalSpawned() - SparksBefore;
		Check(Sparks >= 4, TEXT("hit-spawns-sparks"), FString::Printf(TEXT("sparks=%d"), Sparks));
	}
	else
	{
		Check(false, TEXT("hit-spawns-sparks"), TEXT("no pool"));
	}

	// --- 13. 旧部件表（没有 rot 字段）仍然能解析，且基础旋转为零 ---
	{
		FRVArtSpec Legacy;
		const bool bLoaded = RVArtLibrary::LoadSpec(TEXT("player"), Legacy);
		bool bAllZero = bLoaded && Legacy.Parts.Num() > 0;
		for (const FRVArtPart& Part : Legacy.Parts)
		{
			if (!Part.Rotation.IsZero())
			{
				bAllZero = false;
			}
		}
		Check(bAllZero, TEXT("legacy-spec-without-rot"),
			FString::Printf(TEXT("parts=%d"), Legacy.Parts.Num()));
	}

	// --- 14. 四把武器的部件表都能解析 ---
	{
		static const TCHAR* WeaponSpecs[] = {
			TEXT("weapon_shortsword"), TEXT("weapon_greatsword"), TEXT("weapon_bow"), TEXT("weapon_shield") };
		bool bAllOk = true;
		int32 TotalParts = 0;
		for (const TCHAR* Name : WeaponSpecs)
		{
			FRVArtSpec Spec;
			if (!RVArtLibrary::LoadSpec(Name, Spec) || Spec.Parts.Num() == 0)
			{
				bAllOk = false;
			}
			else
			{
				TotalParts += Spec.Parts.Num();
			}
		}
		Check(bAllOk, TEXT("all-weapon-specs-load"),
			FString::Printf(TEXT("%d specs, %d parts"), UE_ARRAY_COUNT(WeaponSpecs), TotalParts));
	}

	// 交还控制权
	Player->bSimulatedInput = false;
	M->SetSimulatedExternal(false);
	W->SetSimulatedExternal(false);
	W->AdvanceScale = 1.0f;
	M->ResetState(SpawnPoint);
	W->ResetWeapon();
	Front->ResetDummy();
	Back->ResetDummy();
	DamageNumbers.Reset();

	ProbeSummary = FString::Printf(TEXT("M2 probe pass=%d fail=%d"), ProbePass, ProbeFail);
	if (ProbeFail == 0)
	{
		UE_LOG(LogRV, Display, TEXT("RVPROBE_M2_OK pass=%d"), ProbePass);
	}
	else
	{
		UE_LOG(LogRV, Error, TEXT("RVPROBE_M2_FAIL pass=%d fail=%d"), ProbePass, ProbeFail);
	}

	// 安排一次真实挥击，把截图拍在判定窗口正中间（顺带能看到伤害飘字）。
	FTimerHandle HDemo;
	FTimerHandle HShot;
	GetWorldTimerManager().SetTimer(
		HDemo, FTimerDelegate::CreateWeakLambda(this, [W] { W->QueueAttack(); }), 0.30f, false);
	GetWorldTimerManager().SetTimer(HShot, this, &ARVGameMode::TakeShot, 0.40f, false);
}

// ---------------------------------------------------------------- M3 探针

void ARVGameMode::RunM3Probe()
{
	ProbePass = 0;
	ProbeFail = 0;

	auto Check = [this](bool bOk, const FString& Name, const FString& Detail)
	{
		if (bOk)
		{
			++ProbePass;
			UE_LOG(LogRV, Display, TEXT("[RVPROBE_M3] PASS %s  %s"), *Name, *Detail);
		}
		else
		{
			++ProbeFail;
			UE_LOG(LogRV, Error, TEXT("[RVPROBE_M3] FAIL %s  %s"), *Name, *Detail);
		}
	};

	// --- 1. 房间库自检 ---
	TArray<FString> Problems;
	RVRoomLibrary::Validate(Problems);
	Check(Problems.Num() == 0, TEXT("room-library-valid"),
		Problems.Num() > 0 ? Problems[0] : FString::Printf(TEXT("%d chunks"), RVRoomLibrary::Chunks().Num()));

	// --- 2. 同种子必须完全一致 ---
	const FRVLevelLayout A = RVLevelGenerator::Generate(2026, 8);
	const FRVLevelLayout B = RVLevelGenerator::Generate(2026, 8);
	Check(A.HashLayout() == B.HashLayout(), TEXT("same-seed-same-layout"),
		FString::Printf(TEXT("0x%08X vs 0x%08X"), A.HashLayout(), B.HashLayout()));

	// --- 3. 不同种子应当不同 ---
	const FRVLevelLayout C = RVLevelGenerator::Generate(9999, 8);
	Check(C.HashLayout() != A.HashLayout(), TEXT("different-seed-differs"),
		FString::Printf(TEXT("0x%08X vs 0x%08X"), C.HashLayout(), A.HashLayout()));

	// --- 4. 单关：门对齐 / 无缝 / 无重叠 / 出生点 ---
	FString Error;
	const bool bValid = RVLevelGenerator::Validate(A, Error);
	Check(bValid, TEXT("layout-valid"), bValid ? TEXT("ok") : Error);

	// --- 5. 连续 50 关全部合法 ---
	int32 BadCount = 0;
	FString FirstError;
	int32 MinRooms = 999;
	int32 MaxRooms = 0;
	for (int32 Seed = 1; Seed <= 50; ++Seed)
	{
		const FRVLevelLayout Level = RVLevelGenerator::Generate(Seed, 6 + (Seed % 5));
		MinRooms = FMath::Min(MinRooms, Level.Rooms.Num());
		MaxRooms = FMath::Max(MaxRooms, Level.Rooms.Num());
		FString LevelError;
		if (!RVLevelGenerator::Validate(Level, LevelError))
		{
			++BadCount;
			if (FirstError.IsEmpty())
			{
				FirstError = FString::Printf(TEXT("seed %d: %s"), Seed, *LevelError);
			}
		}
	}
	Check(BadCount == 0, TEXT("50-levels-all-valid"),
		BadCount == 0
			? FString::Printf(TEXT("rooms %d..%d"), MinRooms, MaxRooms)
			: FString::Printf(TEXT("bad=%d %s"), BadCount, *FirstError));

	// --- 6. 几何体确实建出来了 ---
	const int32 Instances = LevelBuilder ? LevelBuilder->GetBoxCount() : 0;
	Check(LevelBuilder != nullptr && Instances > 0, TEXT("geometry-built"),
		FString::Printf(TEXT("%d boxes, %d rooms"), Instances, Layout.Rooms.Num()));

	// --- 7. 合并确实生效：实例数应远小于实心格数 ---
	int32 SolidCells = 0;
	for (const FRVRoomPlacement& Room : Layout.Rooms)
	{
		const FRVRoomChunk& Chunk = RVRoomLibrary::Chunks()[Room.ChunkIndex];
		for (int32 Y = 0; Y < Chunk.Height; ++Y)
		{
			for (int32 X = 0; X < Chunk.Width; ++X)
			{
				if (Chunk.IsSolid(X, Y))
				{
					++SolidCells;
				}
			}
		}
	}
	Check(Instances < SolidCells && SolidCells > 0, TEXT("row-merge-reduces-boxes"),
		FString::Printf(TEXT("%d boxes vs %d cells (%.1f%%)"),
			Instances, SolidCells, SolidCells > 0 ? 100.0f * Instances / SolidCells : 0.0f));

	// --- 8. 出生点落在第一间房里，且不在实心格 ---
	FString StartError;
	const bool bStartOk = RVLevelGenerator::Validate(Layout, StartError);
	Check(bStartOk, TEXT("player-start-valid"),
		FString::Printf(TEXT("(%.0f, %.0f) %s"), Layout.PlayerStart.X, Layout.PlayerStart.Z,
			bStartOk ? TEXT("ok") : *StartError));

	// --- 9. B3：装饰件全部无碰撞，且一个都不许混进地形 box ---
	if (LevelBuilder)
	{
		Check(LevelBuilder->GetDecoCount() > 0 && LevelBuilder->AllDecosNoCollision(),
			TEXT("deco-no-collision"),
			FString::Printf(TEXT("decos=%d"), LevelBuilder->GetDecoCount()));

		// "装饰/门框/视差都不进 Boxes" 这条性质，过去是写死 122 来守的 ——
		// 但一加房间块这个数就变（M6 加了 fork + vault 变成 138），每次改布局改基线等于假绿。
		// 改成用**同一套分行合并规则**从布局独立算一遍期望值：多一个 box、少一个 box 都会红，
		// 而且装饰件无论怎么加都不会影响它。
		auto CountMergedBoxes = [](const FRVRoomChunk& Chunk)
		{
			int32 Count = 0;
			for (int32 Y = 0; Y < Chunk.Height; ++Y)
			{
				int32 X = 0;
				while (X < Chunk.Width)
				{
					const uint8 Cell = Chunk.CellAt(X, Y);
					if (Cell != static_cast<uint8>(ERVCell::Solid)
						&& Cell != static_cast<uint8>(ERVCell::Platform))
					{
						++X;
						continue;
					}
					while (X < Chunk.Width && Chunk.CellAt(X, Y) == Cell)
					{
						++X;
					}
					++Count;
				}
			}
			return Count;
		};

		int32 ExpectedBoxes = 0;
		auto Accumulate = [&ExpectedBoxes, &CountMergedBoxes](const TArray<FRVRoomPlacement>& List)
		{
			for (const FRVRoomPlacement& Room : List)
			{
				if (RVRoomLibrary::Chunks().IsValidIndex(Room.ChunkIndex))
				{
					ExpectedBoxes += CountMergedBoxes(RVRoomLibrary::Chunks()[Room.ChunkIndex]);
				}
			}
		};
		Accumulate(Layout.Rooms);
		Accumulate(Layout.Branches);

		Check(Instances == ExpectedBoxes, TEXT("terrain-box-count-unchanged"),
			FString::Printf(TEXT("%d boxes (expected %d from %d rooms + %d branches)"),
				Instances, ExpectedBoxes, Layout.Rooms.Num(), Layout.Branches.Num()));

		Check(LevelBuilder->GetParallaxLayerCount() == 2
				&& FMath::IsNearlyEqual(LevelBuilder->GetParallaxFactor(0), 0.75f)
				&& FMath::IsNearlyEqual(LevelBuilder->GetParallaxFactor(1), 0.5f),
			TEXT("parallax-layers"),
			FString::Printf(TEXT("layers=%d f=%.2f/%.2f"),
				LevelBuilder->GetParallaxLayerCount(),
				LevelBuilder->GetParallaxFactor(0), LevelBuilder->GetParallaxFactor(1)));
	}
	else
	{
		Check(false, TEXT("deco-no-collision"), TEXT("no builder"));
		Check(false, TEXT("terrain-box-count-unchanged"), TEXT("no builder"));
		Check(false, TEXT("parallax-layers"), TEXT("no builder"));
	}

	// --- 10. blob shadow 找到了脚下的地面 ---
	// 探针本身是定时器触发的，到这里游戏已经跑过若干帧，影子组件必然 Tick 过。
	if (ARVPlayerChar* Player = Cast<ARVPlayerChar>(UGameplayStatics::GetPlayerPawn(this, 0)))
	{
		const URVBlobShadowComponent* Shadow = Player->BlobShadow;
		const float PlayerZ = Player->GetActorLocation().Z;
		const bool bShadowOk = Shadow && Shadow->HasGround() && Shadow->GetGroundZ() <= PlayerZ + 1.0f;
		Check(bShadowOk, TEXT("blob-shadow-on-ground"),
			Shadow ? FString::Printf(TEXT("ground=%.1f player=%.1f"), Shadow->GetGroundZ(), PlayerZ)
				: TEXT("no shadow component"));
	}
	else
	{
		Check(false, TEXT("blob-shadow-on-ground"), TEXT("no player"));
	}

	// 总览机位：把 1 像素放宽到 16uu，一屏装下整关，专门用来核对房间是否连成一条。
	// 这是调试视图，正式游玩仍然是 4uu/px。
	if (PixelRig)
	{
		bCameraFollow = false;
		PixelRig->UUPerPixel = 16.0f;
		PixelRig->SetupRig();
		CamFocus = FVector(
			(Layout.Min.X + Layout.Max.X) * 0.5f * RV_CELL_SIZE,
			0.0f,
			(Layout.Min.Y + Layout.Max.Y) * 0.5f * RV_CELL_SIZE);
		PixelRig->SetFocusPoint(CamFocus);
	}

	ProbeSummary = FString::Printf(TEXT("M3 probe pass=%d fail=%d"), ProbePass, ProbeFail);
	if (ProbeFail == 0)
	{
		UE_LOG(LogRV, Display, TEXT("RVPROBE_M3_OK pass=%d"), ProbePass);
	}
	else
	{
		UE_LOG(LogRV, Error, TEXT("RVPROBE_M3_FAIL pass=%d fail=%d"), ProbePass, ProbeFail);
	}
}

// ---------------------------------------------------------------- M4 探针

void ARVGameMode::RunM4Probe()
{
	ARVPlayerChar* Player = Cast<ARVPlayerChar>(UGameplayStatics::GetPlayerPawn(this, 0));
	if (!Player || !Player->Move || !Player->Weapon || Enemies.Num() < 2)
	{
		ProbeFail = 1;
		ProbeSummary = TEXT("M4 probe FAIL missing actor");
		UE_LOG(LogRV, Error, TEXT("[RVPROBE_M4] FAIL missing actor (enemies=%d)"), Enemies.Num());
		return;
	}

	ProbePass = 0;
	ProbeFail = 0;

	auto Check = [this](bool bOk, const FString& Name, const FString& Detail)
	{
		if (bOk)
		{
			++ProbePass;
			UE_LOG(LogRV, Display, TEXT("[RVPROBE_M4] PASS %s  %s"), *Name, *Detail);
		}
		else
		{
			++ProbeFail;
			UE_LOG(LogRV, Error, TEXT("[RVPROBE_M4] FAIL %s  %s"), *Name, *Detail);
		}
	};

	URVMovementComponent* PM = Player->Move;
	ARVEnemy* E0 = Enemies[0];
	ARVEnemy* E1 = Enemies[1];

	Player->bSimulatedInput = true;
	PM->SetSimulatedExternal(true);
	Player->Weapon->SetSimulatedExternal(true);
	for (ARVEnemy* Enemy : Enemies)
	{
		Enemy->SetSimulated(true);
	}
	bHitStopEnabled = false;

	const float Dt = 1.0f / 120.0f;

	// 主体只推进 E0：E1 现在是投掷兵，跟着一起跑会在近战断言里横插一块石块。
	// 投射物统一由 StepProjectiles 接管（外部步进），命中时机才可控。
	auto Step1 = [&]()
	{
		Player->StepTimers(Dt);
		PM->StepFixed(Dt);
		E0->StepFixed(Dt);
		StepProjectiles(Dt);
	};
	auto StepN = [&](int32 Count)
	{
		for (int32 i = 0; i < Count; ++i)
		{
			Step1();
		}
	};
	auto StepBoth = [&]()
	{
		Player->StepTimers(Dt);
		PM->StepFixed(Dt);
		E0->StepFixed(Dt);
		E1->StepFixed(Dt);
		StepProjectiles(Dt);
	};
	auto StepE1 = [&]()
	{
		Player->StepTimers(Dt);
		PM->StepFixed(Dt);
		E1->StepFixed(Dt);
		StepProjectiles(Dt);
	};

	// --- 1. 数量与存活 ---
	int32 AliveCount = 0;
	for (const ARVEnemy* Enemy : Enemies)
	{
		if (Enemy && Enemy->IsAlive())
		{
			++AliveCount;
		}
	}
	Check(Enemies.Num() >= 3 && AliveCount == Enemies.Num(), TEXT("enemies-spawned"),
		FString::Printf(TEXT("%d enemies, %d alive"), Enemies.Num(), AliveCount));

	// --- 2. 落地站稳 ---
	for (int32 i = 0; i < 40; ++i)
	{
		StepBoth();
	}
	Check(E0->GetMove() && E0->GetMove()->IsOnGround() && E1->GetMove() && E1->GetMove()->IsOnGround(),
		TEXT("enemies-on-ground"),
		FString::Printf(TEXT("E0=%d E1=%d"), E0->GetMove() ? (E0->GetMove()->IsOnGround() ? 1 : 0) : -1,
			E1->GetMove() ? (E1->GetMove()->IsOnGround() ? 1 : 0) : -1));

	const FVector E0Loc = E0->GetActorLocation();

	// --- 3. 玩家在很远的地方时不该察觉 ---
	PM->ResetState(E0Loc + FVector(2400.0f, 0.0f, 0.0f));
	StepN(80);
	const bool bStayedPatrol = (E0->GetState() == ERVEnemyState::Patrol);
	Check(bStayedPatrol, TEXT("no-detect-when-far"),
		FString::Printf(TEXT("state=%d dist=2400"), static_cast<int32>(E0->GetState())));

	// --- 4. 进入察觉范围就转追击 ---
	PM->ResetState(E0Loc + FVector(420.0f, 0.0f, 0.0f));
	StepN(40);
	const bool bChasing = (E0->GetState() == ERVEnemyState::Chase);
	Check(bChasing, TEXT("detect-and-chase"),
		FString::Printf(TEXT("state=%d dist=420"), static_cast<int32>(E0->GetState())));

	// --- 5. 抬手可见，且只在判定窗口内掉血 ---
	PM->ResetState(E0Loc + FVector(90.0f, 0.0f, 0.0f));
	Player->ResetHealth();
	StepN(3);
	const float HpBefore = Player->GetHealth();
	bool bSawWindup = false;
	bool bDamagedDuringWindup = false;
	bool bDamaged = false;
	for (int32 i = 0; i < 300; ++i)
	{
		Step1();
		const bool bHurt = (Player->GetHealth() < HpBefore);
		if (E0->IsTelegraphing())
		{
			bSawWindup = true;
			if (bHurt)
			{
				bDamagedDuringWindup = true;
			}
		}
		if (bHurt)
		{
			bDamaged = true;
			break;
		}
	}
	Check(bSawWindup && bDamaged && !bDamagedDuringWindup, TEXT("telegraph-then-hit"),
		FString::Printf(TEXT("windup=%d hit=%d earlyDamage=%d hp %.0f->%.0f"),
			bSawWindup ? 1 : 0, bDamaged ? 1 : 0, bDamagedDuringWindup ? 1 : 0,
			HpBefore, Player->GetHealth()));

	// --- 6. 友伤过滤：把队友摆进同一个判定框，不该掉血 ---
	PM->ResetState(E0Loc + FVector(2400.0f, 0.0f, 0.0f));   // 玩家挪开，避免干扰
	StepN(30);
	const FVector E1Backup = E1->GetActorLocation();
	if (E1->GetMove())
	{
		E1->GetMove()->ResetState(E0Loc + FVector(90.0f, 0.0f, 0.0f));
	}
	const float E1HpBefore = E1->GetHealth();
	if (E0->GetWeapon())
	{
		E0->GetWeapon()->ResetWeapon();
		E0->GetWeapon()->QueueAttack();
	}
	StepN(80);
	const float E1HpAfter = E1->GetHealth();
	Check(FMath::IsNearlyEqual(E1HpBefore, E1HpAfter, 0.01f), TEXT("no-friendly-fire"),
		FString::Printf(TEXT("teammate hp %.0f->%.0f（同一判定框里玩家会被打，队友不会）"),
			E1HpBefore, E1HpAfter));
	if (E1->GetMove())
	{
		E1->GetMove()->ResetState(E1Backup);
	}

	// --- 6b. 兵种按投放顺序轮转：0=冲锋 1=投掷 2=盾 ---
	{
		const bool bOrder = Enemies.Num() >= 3
			&& Enemies[0]->GetArchetype() == ERVEnemyArchetype::Charger
			&& Enemies[1]->GetArchetype() == ERVEnemyArchetype::Thrower
			&& Enemies[2]->GetArchetype() == ERVEnemyArchetype::Shield;
		Check(bOrder, TEXT("archetype-order"),
			FString::Printf(TEXT("E0=%s E1=%s E2=%s"),
				Enemies.Num() > 0 ? Enemies[0]->GetArchetypeData().DisplayName : TEXT("-"),
				Enemies.Num() > 1 ? Enemies[1]->GetArchetypeData().DisplayName : TEXT("-"),
				Enemies.Num() > 2 ? Enemies[2]->GetArchetypeData().DisplayName : TEXT("-")));
	}

	// --- 6c. 三只都建起来了，且每只不超过 20 个方块（绘制调用预算） ---
	{
		int32 Built = 0;
		int32 Attached = 0;
		int32 MaxBoxes = 0;
		for (int32 i = 0; i < Enemies.Num() && i < 3; ++i)
		{
			ARVEnemy* E = Enemies[i];
			if (!E || !E->ArtRig)
			{
				continue;
			}
			const int32 Boxes = E->ArtRig->GetBoxCount();
			MaxBoxes = FMath::Max(MaxBoxes, Boxes);
			if (E->bArtRigActive && Boxes > 0 && Boxes <= 20)
			{
				++Built;
			}
			if (E->ArtRig->GetAttachedBoxCount() > 0)
			{
				++Attached;
			}
		}
		Check(Built == 3 && Attached == 3, TEXT("archetype-rigs-built"),
			FString::Printf(TEXT("built=%d/3 attached=%d/3 maxBoxes=%d（上限 20）"), Built, Attached, MaxBoxes));
	}

	// --- 6d. 三份 spec 数据本身拉得开：高度、主体色两两不同 ---
	{
		TArray<FRVArtSpec> Specs;
		bool bLoaded = true;
		for (const FRVEnemyArchetype& A : RVEnemyArchetypes::All())
		{
			FRVArtSpec S;
			if (!RVArtLibrary::LoadSpec(A.BodySpec, S))
			{
				bLoaded = false;
				break;
			}
			Specs.Add(S);
		}

		bool bDistinct = bLoaded && Specs.Num() == 3;
		int32 MaxBoxes = 0;
		float MinColorDist = 99.0f;
		if (bDistinct)
		{
			for (int32 i = 0; i < Specs.Num(); ++i)
			{
				int32 Boxes = 0;
				for (const FRVArtPart& Part : Specs[i].Parts)
				{
					Boxes += Part.Boxes.Num();
				}
				MaxBoxes = FMath::Max(MaxBoxes, Boxes);

				for (int32 j = i + 1; j < Specs.Num(); ++j)
				{
					if (FMath::Abs(Specs[i].Height - Specs[j].Height) < 8.0f)
					{
						bDistinct = false;
					}
					const FLinearColor* Ci = Specs[i].Palette.Find(TEXT("body"));
					const FLinearColor* Cj = Specs[j].Palette.Find(TEXT("body"));
					if (!Ci || !Cj)
					{
						bDistinct = false;
						continue;
					}
					// 在 sRGB 空间比，不在线性空间比：调色板是按 sRGB 目标写的，
					// 而且线性 L1 会把「肉眼差得很开」的两色判成接近 ——
					// 青绿 (28,138,130) 与钢蓝 (64,86,148) 线性只差 0.27，sRGB 差 0.42。
					const FColor Si = Ci->ToFColor(true);
					const FColor Sj = Cj->ToFColor(true);
					const float Dist = (FMath::Abs(Si.R - Sj.R) + FMath::Abs(Si.G - Sj.G)
						+ FMath::Abs(Si.B - Sj.B)) / 255.0f;
					MinColorDist = FMath::Min(MinColorDist, Dist);
					if (Dist < 0.30f)
					{
						bDistinct = false;
					}
				}
			}
		}
		Check(bDistinct && MaxBoxes <= 20, TEXT("specs-distinct"),
			FString::Printf(TEXT("heights=%.0f/%.0f/%.0f maxBoxes=%d minColorDist(sRGB)=%.2f"),
				Specs.Num() > 0 ? Specs[0].Height : 0.0f,
				Specs.Num() > 1 ? Specs[1].Height : 0.0f,
				Specs.Num() > 2 ? Specs[2].Height : 0.0f,
				MaxBoxes, MinColorDist));
	}

	// --- 6e. 投掷兵：站定 → 前摇 → 出手生成投射物 → 飞行命中玩家 ---
	{
		const FVector E1Home = E1->GetActorLocation();
		// 把投掷兵摆到 E0 的位置、玩家摆在它右边 300uu：这段地板近战断言已经走过
		if (E1->GetMove())
		{
			E1->GetMove()->ResetState(E0Loc);
			E1->GetMove()->SetFacing(1);
		}
		if (E1->GetWeapon())
		{
			E1->GetWeapon()->ResetWeapon();
		}
		PM->ResetState(E0Loc + FVector(300.0f, 0.0f, 0.0f));
		Player->ResetHealth();

		const float HpThrow = Player->GetHealth();
		const int32 SpawnedBefore = GetProjectileSpawnedCount();
		bool bHitPlayer = false;
		for (int32 i = 0; i < 600 && !bHitPlayer; ++i)
		{
			StepE1();
			if (Player->GetHealth() < HpThrow)
			{
				bHitPlayer = true;
			}
		}
		const int32 Spawned = GetProjectileSpawnedCount() - SpawnedBefore;
		const int32 Live = GetLiveProjectileCount();
		Check(Spawned == 1 && bHitPlayer && Live == 0, TEXT("thrower-projectile-hits"),
			FString::Printf(TEXT("spawned=%d hit=%d live=%d hp %.0f->%.0f"),
				Spawned, bHitPlayer ? 1 : 0, Live, HpThrow, Player->GetHealth()));
		Check(E1->GetWeapon() && E1->GetWeapon()->GetAttackDef(0).bNoMeleeHitbox,
			TEXT("thrower-no-melee-hitbox"), TEXT("近战判定框关闭，伤害只走投射物"));

		// 复位，别把后面几条断言的地形搅乱
		Player->ResetHealth();
		PM->ResetState(E0Loc + FVector(2400.0f, 0.0f, 0.0f));
		if (E1->GetMove())
		{
			E1->GetMove()->ResetState(E1Home);
		}
		if (E1->GetWeapon())
		{
			E1->GetWeapon()->ResetWeapon();
		}
	}

	// --- 7. 无敌帧：连续两下只吃一下 ---
	PM->ResetState(E0Loc + FVector(2400.0f, 0.0f, 0.0f));
	StepN(150);   // 等无敌过期
	Player->ResetHealth();
	const float HpIframe = Player->GetHealth();
	FRVHitInfo Hit;
	Hit.Damage = 5.0f;
	Hit.Dir = 1;
	Hit.Knockback = 0.0f;
	Player->ReceiveHit(Hit);
	const float HpAfterFirst = Player->GetHealth();
	Player->ReceiveHit(Hit);
	const float HpAfterSecond = Player->GetHealth();
	Check(FMath::IsNearlyEqual(HpAfterFirst, HpIframe - 5.0f, 0.01f)
			&& FMath::IsNearlyEqual(HpAfterSecond, HpAfterFirst, 0.01f),
		TEXT("hurt-iframes"),
		FString::Printf(TEXT("%.0f -> %.0f -> %.0f"), HpIframe, HpAfterFirst, HpAfterSecond));

	// --- 8. 敌人会死 ---
	FRVHitInfo Kill;
	Kill.Damage = 999.0f;
	Kill.Dir = 1;
	E1->ReceiveHit(Kill);
	Check(!E1->IsAlive() && E1->GetState() == ERVEnemyState::Dead, TEXT("enemy-dies"),
		FString::Printf(TEXT("alive=%d state=%d hp=%.0f"),
			E1->IsAlive() ? 1 : 0, static_cast<int32>(E1->GetState()), E1->GetHealth()));

	// 交还控制权，并把人和敌人摆在同一个画面里，截图才看得出"敌人在抬手"
	Player->bSimulatedInput = false;
	PM->SetSimulatedExternal(false);
	Player->Weapon->SetSimulatedExternal(false);
	for (ARVEnemy* Enemy : Enemies)
	{
		Enemy->SetSimulated(false);
	}
	Player->ResetHealth();

	if (E0 && E0->IsAlive())
	{
		const FVector EnemyLoc = E0->GetActorLocation();
		PM->ResetState(EnemyLoc + FVector(240.0f, 0.0f, 0.0f));
		CamFocus = EnemyLoc + FVector(120.0f, 0.0f, 60.0f);
	}
	else
	{
		PM->ResetState(SpawnPoint);
		CamFocus = SpawnPoint + FVector(0.0f, 0.0f, 60.0f);
	}
	if (PixelRig)
	{
		PixelRig->SetFocusPoint(CamFocus);
	}

	// 截图用：让 HUD 上同时出现敌人血条与伤害飘字。只影响截图，不参与断言 ——
	// 飘字寿命 0.62s，而截图在 1.4s，所以这里用定时器在拍照前 0.25s 才生成。
	if (E0 && E0->IsAlive())
	{
		FTimerHandle HHudDemo;
		GetWorldTimerManager().SetTimer(HHudDemo,
			FTimerDelegate::CreateWeakLambda(this, [this, E0]()
			{
				if (!IsValid(E0) || !E0->IsAlive())
				{
					return;
				}
				// 只削到"还剩一点"，避免把演示用的敌人打死（死了血条就不画了）
				const float Hp = E0->GetHealth();
				FRVHitInfo Demo;
				Demo.Damage = FMath::Min(6.0f, FMath::Max(0.0f, Hp - 1.0f));
				Demo.Knockback = 0.0f;
				Demo.Dir = -1;
				Demo.SourceLocation = E0->GetActorLocation() + FVector(60.0f, 0.0f, 0.0f);
				E0->ReceiveHit(Demo);

				const FVector P = E0->GetActorLocation();
				AddDamageNumber(P + FVector(0.0f, 0.0f, 130.0f), 6.0f, false);
				AddDamageNumber(P + FVector(-30.0f, 0.0f, 190.0f), 21.0f, true);
			}), 0.72f, false);
	}

	ProbeSummary = FString::Printf(TEXT("M4 probe pass=%d fail=%d"), ProbePass, ProbeFail);
	if (ProbeFail == 0)
	{
		UE_LOG(LogRV, Display, TEXT("RVPROBE_M4_OK pass=%d"), ProbePass);
	}
	else
	{
		UE_LOG(LogRV, Error, TEXT("RVPROBE_M4_FAIL pass=%d fail=%d"), ProbePass, ProbeFail);
	}
}

// ---------------------------------------------------------------- M5 探针

void ARVGameMode::RunM5Probe()
{
	ARVPlayerChar* Player = Cast<ARVPlayerChar>(UGameplayStatics::GetPlayerPawn(this, 0));
	if (!Player || !Player->Move || !Player->Weapon || !Progression || Enemies.Num() < 1 || Altars.Num() < 2)
	{
		ProbeFail = 1;
		ProbeSummary = TEXT("M5 probe FAIL missing actor");
		UE_LOG(LogRV, Error, TEXT("[RVPROBE_M5] FAIL missing actor (enemies=%d altars=%d prog=%d)"),
			Enemies.Num(), Altars.Num(), Progression ? 1 : 0);
		return;
	}

	ProbePass = 0;
	ProbeFail = 0;

	auto Check = [this](bool bOk, const FString& Name, const FString& Detail)
	{
		if (bOk)
		{
			++ProbePass;
			UE_LOG(LogRV, Display, TEXT("[RVPROBE_M5] PASS %s  %s"), *Name, *Detail);
		}
		else
		{
			++ProbeFail;
			UE_LOG(LogRV, Error, TEXT("[RVPROBE_M5] FAIL %s  %s"), *Name, *Detail);
		}
	};

	URVMovementComponent* PM = Player->Move;
	const float Dt = 1.0f / 120.0f;

	Player->bSimulatedInput = true;
	PM->SetSimulatedExternal(true);
	Player->Weapon->SetSimulatedExternal(true);
	for (ARVEnemy* Enemy : Enemies)
	{
		Enemy->SetSimulated(true);
	}
	bHitStopEnabled = false;
	bFxPaused = true;

	auto StepPickupsN = [this, Dt](int32 Count)
	{
		for (int32 i = 0; i < Count; ++i)
		{
			StepPickups(Dt);
		}
	};

	// --- 1. 存档槽隔离：探针绝不能碰到玩家真实存档 ---
	Check(Progression->GetSlotName() == FString(URVSaveGame::ProbeSlot), TEXT("save-slot-isolated"),
		FString::Printf(TEXT("slot='%s'"), *Progression->GetSlotName()));

	// --- 2. 存读档往返：写进去的数，另一个实例读出来必须一模一样 ---
	Progression->ResetStorage();
	Progression->AddRunCells(123);
	const int32 Banked = Progression->Deposit();
	int32 ReloadedBank = -1;
	{
		URVProgression* Reload = NewObject<URVProgression>(this);
		Reload->Init(URVSaveGame::ProbeSlot);
		ReloadedBank = Reload->GetBankCells();
	}
	Check(Banked == 123 && ReloadedBank == 123, TEXT("save-roundtrip"),
		FString::Printf(TEXT("deposited=%d reloaded=%d"), Banked, ReloadedBank));

	// --- 3. 起点房（枢纽）两座解锁台 ---
	Check(Altars.Num() == 2
			&& Altars[0]->GetUnlockId() == RVUnlock::DoubleJump()
			&& Altars[1]->GetUnlockId() == RVUnlock::MaxHealth(),
		TEXT("altars-in-start-room"),
		FString::Printf(TEXT("%d altars: %s / %s"), Altars.Num(),
			Altars.Num() > 0 ? *Altars[0]->GetUnlockId().ToString() : TEXT("-"),
			Altars.Num() > 1 ? *Altars[1]->GetUnlockId().ToString() : TEXT("-")));

	// --- 4. 敌人死亡掉细胞（数量按兵种表） ---
	ARVEnemy* E0 = Enemies[0];
	const int32 SpawnBefore = PickupsSpawned;
	{
		FRVHitInfo Kill;
		Kill.Damage = 9999.0f;
		Kill.Knockback = 0.0f;
		Kill.Dir = 1;
		Kill.SourceLocation = E0->GetActorLocation() + FVector(60.0f, 0.0f, 0.0f);
		E0->ReceiveHit(Kill);
	}
	const int32 Dropped = PickupsSpawned - SpawnBefore;
	Check(Dropped == E0->GetArchetypeData().CellDrop && GetLivePickupCount() == Dropped,
		TEXT("enemy-drops-cells"),
		FString::Printf(TEXT("archetype=%s drop=%d spawned=%d live=%d"),
			E0->GetArchetypeData().DisplayName, E0->GetArchetypeData().CellDrop,
			Dropped, GetLivePickupCount()));

	// --- 5. 磁吸：站在磁吸圈里，细胞必须朝玩家靠 ---
	ARVPickup* Pick = nullptr;
	for (const TObjectPtr<ARVPickup>& Candidate : Pickups)
	{
		if (IsValid(Candidate) && !Candidate->IsCollected())
		{
			Pick = Candidate;
			break;
		}
	}

	if (!Pick)
	{
		Check(false, TEXT("pickup-magnet-moves"), TEXT("no live pickup"));
	}
	else
	{
		const FVector PickLoc = Pick->GetActorLocation();
		PM->ResetState(PickLoc + FVector(200.0f, 0.0f, 40.0f));
		const float D0 = Pick->GetDistanceToTarget();

		// 只推 0.1s：磁吸全程 0.33s 就飞完了，推太远会直接吸到身上，
		// 那样「还在朝我靠近」这个中间状态就没得验了。
		StepPickupsN(12);
		const float D1 = Pick->GetDistanceToTarget();
		Check(D1 < D0 - 40.0f && !Pick->IsCollected(), TEXT("pickup-magnet-moves"),
			FString::Printf(TEXT("dist %.1f -> %.1f (magnet=%d collected=%d)"),
				D0, D1, Pick->IsMagnetized() ? 1 : 0, Pick->IsCollected() ? 1 : 0));

		// --- 6. 吸到身上：计数必须入账 ---
		// 先清零再推进，否则"收集发生在清账之前"会让 runCells 读成 0（踩过一次）。
		Progression->ResetStorage();
		StepPickupsN(180);
		Check(Pick->IsCollected() && Progression->GetRunCells() == Pick->GetCellValue(),
			TEXT("pickup-collects"),
			FString::Printf(TEXT("collected=%d runCells=%d value=%d"),
				Pick->IsCollected() ? 1 : 0, Progression->GetRunCells(), Pick->GetCellValue()));
	}

	// --- 7. 站到二段跳台前：交互范围必须命中 ---
	ARVAltar* DjAltar = Altars[0];
	PM->ResetState(DjAltar->GetActorLocation() + FVector(0.0f, 0.0f, 100.0f));
	Check(DjAltar->IsPlayerInRange(Player), TEXT("altar-interact-range"),
		FString::Printf(TEXT("dist=%.1f radius=%.0f"),
			FVector::Dist2D(DjAltar->GetActorLocation(), Player->GetActorLocation()),
			ARVAltar::InteractRadius));

	// --- 8. 细胞不足：买不动，且状态一个字都不改 ---
	Progression->ResetStorage();
	const bool bBoughtPoor = DjAltar->Interact(Progression, Player);
	Check(!bBoughtPoor && !Progression->IsUnlocked(RVUnlock::DoubleJump())
			&& Progression->GetBankCells() == 0,
		TEXT("unlock-needs-cells"),
		FString::Printf(TEXT("bought=%d bank=%d reason='%s'"),
			bBoughtPoor ? 1 : 0, Progression->GetBankCells(), *Progression->GetLastFailReason()));

	// --- 9. 细胞够：扣费 + 立刻生效（存档 100 -> 花 40 -> 剩 60） ---
	{
		URVSaveGame* Save = Progression->GetSave();
		Save->BankCells = 100;
		Progression->Save();
	}
	const bool bBought = DjAltar->Interact(Progression, Player);
	Check(bBought && Progression->GetBankCells() == 60
			&& Progression->IsUnlocked(RVUnlock::DoubleJump()) && PM->IsAirJumpEnabled(),
		TEXT("unlock-spends-applies"),
		FString::Printf(TEXT("bought=%d bank=%d airJump=%d"),
			bBought ? 1 : 0, Progression->GetBankCells(), PM->IsAirJumpEnabled() ? 1 : 0));

	// --- 10. 解锁入档：新实例读回来仍然是已解锁 ---
	{
		URVProgression* Reload = NewObject<URVProgression>(this);
		Reload->Init(URVSaveGame::ProbeSlot);
		Check(Reload->IsUnlocked(RVUnlock::DoubleJump()) && Reload->GetBankCells() == 60,
			TEXT("unlock-persists"),
			FString::Printf(TEXT("unlocked=%d bank=%d"),
				Reload->IsUnlocked(RVUnlock::DoubleJump()) ? 1 : 0, Reload->GetBankCells()));
	}

	// --- 11. 二段跳真的更高：单跳基线约 172.8uu，空跳后应再多出一个跳跃的高度 ---
	auto JumpHeight = [&](bool bDouble) -> float
	{
		PM->SetAirJumpEnabled(bDouble);
		PM->ResetState(Player->GetRespawnPoint());
		const float Z0 = Player->GetActorLocation().Z;

		FRVInputState Jump;
		Jump.bJumpHeld = true;
		Jump.bJumpPressed = true;
		PM->SimulateSteps(1, Dt, Jump);

		float Peak = Z0;
		for (int32 i = 0; i < 100; ++i)
		{
			if (bDouble && i == 20)
			{
				// 在上升中段补一脚：这正是玩家实际操作二段跳的时机
				PM->SimulateSteps(1, Dt, Jump);
			}
			else
			{
				PM->StepFixed(Dt);
			}
			Peak = FMath::Max(Peak, Player->GetActorLocation().Z);
		}
		return Peak - Z0;
	};

	const float HSingle = JumpHeight(false);
	const float HDouble = JumpHeight(true);
	PM->SetAirJumpEnabled(true);
	Check(HSingle > 150.0f && HSingle < 200.0f && HDouble > HSingle + 60.0f,
		TEXT("double-jump-extra-height"),
		FString::Printf(TEXT("single=%.1f double=%.1f"), HSingle, HDouble));

	// --- 12. 死亡：本轮细胞清零，存款一分不动，计一次死亡 ---
	Progression->ResetStorage();
	Progression->AddRunCells(10);
	const int32 BankBefore = Progression->GetBankCells();
	const int32 RunsBefore = Progression->GetRunsPlayed();
	Player->Die();
	Check(Progression->GetRunCells() == 0 && Progression->GetBankCells() == BankBefore
			&& bDeathPending && Progression->GetRunsPlayed() == RunsBefore + 1,
		TEXT("death-clears-run"),
		FString::Printf(TEXT("run=%d bank=%d->%d runs=%d->%d pending=%d"),
			Progression->GetRunCells(), BankBefore, Progression->GetBankCells(),
			RunsBefore, Progression->GetRunsPlayed(), bDeathPending ? 1 : 0));

	// --- 13. 死亡后重开：换种子、玩家满血回起点 ---
	const int32 SeedBefore = CurrentSeed;
	StepDeathTimer(RespawnDelay + 0.1f);
	const bool bBackAtStart =
		FMath::Abs(Player->GetActorLocation().X - SpawnPoint.X) < 60.0f
		&& FMath::Abs(Player->GetActorLocation().Z - SpawnPoint.Z) < 60.0f;
	Check(!bDeathPending && CurrentSeed == SeedBefore + 1 && !Player->IsDead()
			&& Player->GetHealth() >= Player->GetMaxHealth() - 0.01f && bBackAtStart,
		TEXT("death-restarts-run"),
		FString::Printf(TEXT("seed %d->%d dead=%d hp=%.0f/%.0f atStart=%d"),
			SeedBefore, CurrentSeed, Player->IsDead() ? 1 : 0,
			Player->GetHealth(), Player->GetMaxHealth(), bBackAtStart ? 1 : 0));

	// ---- 摆场景拍照：站在解锁台左边、地上散几个细胞、HUD 显示 RUN/BANK ----
	if (Altars.Num() > 1 && Progression->GetSave())
	{
		// 先把存档清干净再摆：前面几步为了验"细胞不足"把解锁项都抹过，
		// 不清的话会带着上一次的状态进画面。
		Progression->ResetStorage();
		Progression->GetSave()->BankCells = 100;
		Progression->Save();

		ARVAltar* FrontAltar = Altars[0];   // 二段跳：留作"未购买"的暗台
		ARVAltar* BackAltar = Altars[1];    // 最大生命：买下来当"已购买"的亮台
		const FVector AltarLoc = FrontAltar->GetActorLocation();

		// 站在台前 100uu（交互半径 130 以内）—— 截图里必须能看到底部那行 F 提示
		PM->ResetState(AltarLoc + FVector(-100.0f, 0.0f, 100.0f));
		PM->SetFacing(1);

		BackAltar->Interact(Progression, Player);

		// 两个细胞停在磁吸半路：截图能读出"正在朝玩家飞"
		SpawnPickup(AltarLoc + FVector(-170.0f, 0.0f, 60.0f), 1);
		SpawnPickup(AltarLoc + FVector(120.0f, 0.0f, 55.0f), 1);
		StepPickupsN(18);

		Progression->AddRunCells(13);

		// 机位钉在两座台中间：玩家站在前一座台前（底部提示可见），
		// 后一座台已经买下（亮）—— 一张图里同时交代"可买/已买"两种状态。
		bCameraFollow = false;
		const FVector MidPoint = (AltarLoc + BackAltar->GetActorLocation()) * 0.5f;
		CamFocus = MidPoint + FVector(0.0f, 0.0f, 60.0f);
		if (PixelRig)
		{
			PixelRig->SetFocusPoint(CamFocus);
		}
	}

	FTimerHandle HShot;
	GetWorldTimerManager().SetTimer(HShot, this, &ARVGameMode::TakeShot, 0.45f, false);

	ProbeSummary = FString::Printf(TEXT("M5 probe pass=%d fail=%d"), ProbePass, ProbeFail);
	if (ProbeFail == 0)
	{
		UE_LOG(LogRV, Display, TEXT("RVPROBE_M5_OK pass=%d"), ProbePass);
	}
	else
	{
		UE_LOG(LogRV, Error, TEXT("RVPROBE_M5_FAIL pass=%d fail=%d"), ProbePass, ProbeFail);
	}
}

// ---------------------------------------------------------------- 手感体检（B7 之前）

void ARVGameMode::RunBalanceProbe()
{
	ARVPlayerChar* Player = Cast<ARVPlayerChar>(UGameplayStatics::GetPlayerPawn(this, 0));
	if (!Player || !Player->Move || !Player->Weapon || !Progression || Enemies.Num() < 1)
	{
		ProbeFail = 1;
		ProbeSummary = TEXT("RVPROBE_BAL_FAIL missing actor");
		UE_LOG(LogRV, Error, TEXT("[RVBAL] FAIL missing actor (enemies=%d prog=%d)"),
			Enemies.Num(), Progression ? 1 : 0);
		return;
	}

	ProbePass = 0;
	ProbeFail = 0;

	auto Check = [this](bool bOk, const FString& Name, const FString& Detail)
	{
		if (bOk)
		{
			++ProbePass;
			UE_LOG(LogRV, Display, TEXT("[RVBAL] PASS %s  %s"), *Name, *Detail);
		}
		else
		{
			++ProbeFail;
			UE_LOG(LogRV, Error, TEXT("[RVBAL] FAIL %s  %s"), *Name, *Detail);
		}
	};

	URVMovementComponent* PM = Player->Move;
	const float Dt = 1.0f / 120.0f;

	Player->bSimulatedInput = true;
	PM->SetSimulatedExternal(true);
	Player->Weapon->SetSimulatedExternal(true);
	bHitStopEnabled = false;
	bFxPaused = true;

	auto StepPickupsN = [this, Dt](int32 Count)
	{
		for (int32 i = 0; i < Count; ++i)
		{
			StepPickups(Dt);
		}
	};

	// 从零存款开始体检：否则上一次留下的存款会把"要几局才买得起"算小。
	Progression->ResetStorage();

	const int32 RunCount = 3;
	TArray<int32> RunCells;
	TArray<int32> RunEnemies;
	TArray<int32> RunDrop;

	// 兵种配比（三局累计）。它不是"手感"，是难度梯度是否真的生效的旁证。
	int32 ArchCount[3] = { 0, 0, 0 };
	int32 ArchCells[3] = { 0, 0, 0 };
	int32 FirstBuyRun = 0;   // 第几局结束时买得起第一件（0 = 三局都没攒够）

	const int32 DJCost = RVUnlock::GetCost(RVUnlock::DoubleJump());
	const int32 HPCost = RVUnlock::GetCost(RVUnlock::MaxHealth());

	for (int32 Run = 0; Run < RunCount; ++Run)
	{
		int32 Drop = 0;
		for (ARVEnemy* Enemy : Enemies)
		{
			if (!IsValid(Enemy))
			{
				continue;
			}
			// 敌人自己乱跑会跑出拾取路径，测的是"全清一局能拿到多少"，先钉住。
			Enemy->SetSimulated(true);

			const int32 Idx = FMath::Clamp(static_cast<int32>(Enemy->GetArchetype()), 0, 2);
			++ArchCount[Idx];
			ArchCells[Idx] += Enemy->GetArchetypeData().CellDrop;
			Drop += Enemy->GetArchetypeData().CellDrop;
		}

		// 真实击杀路径：和玩家砍死敌人走同一个 ReceiveHit → OnEnemyKilled → SpawnPickup。
		// 不直接调 OnEnemyKilled，是为了连带验证"死亡 → 掉落"这一环没断。
		for (ARVEnemy* Enemy : Enemies)
		{
			if (!IsValid(Enemy) || !Enemy->IsAlive())
			{
				continue;
			}
			FRVHitInfo Kill;
			Kill.Damage = 9999.0f;
			Kill.Knockback = 0.0f;
			Kill.Dir = 1;
			Kill.SourceLocation = Enemy->GetActorLocation() + FVector(40.0f, 0.0f, 0.0f);
			Enemy->ReceiveHit(Kill);
		}

		// 掉落先弹开（约 0.35s），再逐颗"走过去捡"：瞬移重合，磁吸判定必中。
		StepPickupsN(42);
		for (int32 Guard = 0; Guard < 96 && GetLivePickupCount() > 0; ++Guard)
		{
			ARVPickup* Next = nullptr;
			for (ARVPickup* Pick : Pickups)
			{
				if (IsValid(Pick) && !Pick->IsCollected())
				{
					Next = Pick;
					break;
				}
			}
			if (!Next)
			{
				break;
			}
			PM->ResetState(Next->GetActorLocation());
			StepPickupsN(8);
		}
		StepPickupsN(120);

		const int32 Gained = Progression->GetRunCells();
		RunCells.Add(Gained);
		RunEnemies.Add(Enemies.Num());
		RunDrop.Add(Drop);

		Check(Gained == Drop, FString::Printf(TEXT("run%d-all-cells-collected"), Run + 1),
			FString::Printf(TEXT("enemies=%d drop=%d picked=%d"), Enemies.Num(), Drop, Gained));

		// 活着走到终点 == Deposit（OnLevelCleared 里就是这一句）。
		Progression->Deposit();

		if (FirstBuyRun == 0 && Progression->GetBankCells() >= DJCost)
		{
			FirstBuyRun = Run + 1;
		}

		// 真重开一局：换种子、重建关卡/敌人/枢纽台，下一轮统计的是全新的一局。
		RestartRun(CurrentSeed + 1);

		Player = Cast<ARVPlayerChar>(UGameplayStatics::GetPlayerPawn(this, 0));
		if (!Player || !Player->Move || !Player->Weapon)
		{
			Check(false, TEXT("restart-keeps-player"), TEXT("null player after restart"));
			break;
		}
		PM = Player->Move;
		Player->bSimulatedInput = true;
		PM->SetSimulatedExternal(true);
		Player->Weapon->SetSimulatedExternal(true);
	}

	const int32 TotalBanked = Progression->GetBankCells();
	const int32 Runs = FMath::Max(1, RunCells.Num());
	const int32 AvgCells = TotalBanked / Runs;

	int32 MinCells = MAX_int32;
	int32 MaxCells = 0;
	int32 MinEnemies = MAX_int32;
	int32 MaxEnemies = 0;
	for (int32 i = 0; i < RunCells.Num(); ++i)
	{
		MinCells = FMath::Min(MinCells, RunCells[i]);
		MaxCells = FMath::Max(MaxCells, RunCells[i]);
		MinEnemies = FMath::Min(MinEnemies, RunEnemies[i]);
		MaxEnemies = FMath::Max(MaxEnemies, RunEnemies[i]);
	}
	if (RunCells.Num() == 0)
	{
		MinCells = 0;
		MinEnemies = 0;
	}

	// 一行把结论写完 —— 这一行就是本次体检要的答案。
	UE_LOG(LogRV, Display,
		TEXT("[RVBAL] summary: runs=%d enemies/run=%d..%d cells/run avg=%d (%d..%d) bank3=%d "
			 "djCost=%d hpCost=%d firstBuyRun=%d archetypes=%d/%d/%d cells=%d/%d/%d"),
		RunCells.Num(), MinEnemies, MaxEnemies, AvgCells, MinCells, MaxCells, TotalBanked,
		DJCost, HPCost, FirstBuyRun, ArchCount[0], ArchCount[1], ArchCount[2],
		ArchCells[0], ArchCells[1], ArchCells[2]);

	// 判据 1：一局的供给量要撑得起"局内能看到进展"，又不能一局就把商店搬空。
	// 下限 18 ≈ 第一件（40）两局内可达；上限 45 ≈ 三局内两件都买齐且还有余。
	Check(AvgCells >= 18 && AvgCells <= 45, TEXT("cells-per-run-sane"),
		FString::Printf(TEXT("avg=%d (want 18..45)"), AvgCells));

	// 判据 2：第一件解锁必须在前两局买到 —— 这是"再来一局"的动机，第三局才买到就太磨
	Check(FirstBuyRun >= 1 && FirstBuyRun <= 2, TEXT("first-unlock-within-2-runs"),
		FString::Printf(TEXT("firstBuyRun=%d cost=%d (want 1..2)"), FirstBuyRun, DJCost));

	// 判据 3：三局内两件都买齐，否则前期成长太慢
	Check(TotalBanked >= DJCost + HPCost, TEXT("both-unlocks-within-3-runs"),
		FString::Printf(TEXT("bank3=%d need=%d"), TotalBanked, DJCost + HPCost));

	// 判据 4：密度合理。6 间直通房 × 1~3 只 = 6..18
	Check(MinEnemies >= 4 && MaxEnemies <= 20, TEXT("enemy-density-sane"),
		FString::Printf(TEXT("enemies/run=%d..%d (want 4..20)"), MinEnemies, MaxEnemies));

	// 判据 5：三种兵种都要出现，否则难度梯度只是纸面上的
	Check(ArchCount[0] > 0 && ArchCount[1] > 0 && ArchCount[2] > 0, TEXT("three-archetypes-present"),
		FString::Printf(TEXT("charger=%d thrower=%d shield=%d"),
			ArchCount[0], ArchCount[1], ArchCount[2]));

	// ---- 实战画面：挑敌人最密的那间房，把玩家丢进去，让它们真的追过来 ----
	RestartRun(CurrentSeed);
	Player = Cast<ARVPlayerChar>(UGameplayStatics::GetPlayerPawn(this, 0));
	if (Player && Player->Move && Enemies.Num() >= 2)
	{
		// 同房邻居最多的那只当锚点。房间之间有墙，X 差 700uu 以内基本就是同一间。
		ARVEnemy* Anchor = nullptr;
		int32 BestNear = 0;
		for (ARVEnemy* Enemy : Enemies)
		{
			if (!IsValid(Enemy))
			{
				continue;
			}
			int32 Near = 0;
			for (ARVEnemy* Other : Enemies)
			{
				if (IsValid(Other) &&
					FMath::Abs(Other->GetActorLocation().X - Enemy->GetActorLocation().X) < 700.0f)
				{
					++Near;
				}
			}
			if (Near > BestNear)
			{
				BestNear = Near;
				Anchor = Enemy;
			}
		}

		if (Anchor)
		{
			const FVector Base = Anchor->GetActorLocation();
			const float StandX = Base.X + 230.0f;

			Player->Move->ResetState(FVector(StandX, 0.0f, Base.Z + 20.0f));
			Player->Move->SetFacing(-1);

			// 演出用无敌：敌人贴脸挥砍时不会把玩家打成闪白剪影
			// （受击闪白 0.12s + 无敌 0.8s，随机截图有 15% 概率正好拍到白剪影）。
			Player->SetInvulnerable(3.0f);

			// 杀掉一只离玩家 300~600uu 的：细胞落在地上够不着 260 磁吸圈，画面才看得见。
			ARVEnemy* Victim = nullptr;
			float BestDist = 1.0e9f;
			for (ARVEnemy* Enemy : Enemies)
			{
				if (!IsValid(Enemy) || !Enemy->IsAlive() || Enemy == Anchor)
				{
					continue;
				}
				const float Dist = FMath::Abs(Enemy->GetActorLocation().X - StandX);
				if (Dist > 300.0f && Dist < 600.0f && Dist < BestDist)
				{
					BestDist = Dist;
					Victim = Enemy;
				}
			}
			if (Victim)
			{
				FRVHitInfo Kill;
				Kill.Damage = 9999.0f;
				Kill.Knockback = 0.0f;
				Kill.Dir = 1;
				Kill.SourceLocation = Victim->GetActorLocation() + FVector(40.0f, 0.0f, 0.0f);
				Victim->ReceiveHit(Kill);
			}
			StepPickupsN(24);

			// 其余敌人醒过来追人（不设 simulated = 走真实 AI）
			for (ARVEnemy* Enemy : Enemies)
			{
				if (IsValid(Enemy) && Enemy->IsAlive())
				{
					Enemy->SetSimulated(false);
				}
			}

			bCameraFollow = true;
			CamFocus = Player->GetActorLocation() + FVector(0.0f, 0.0f, 60.0f);
			if (PixelRig)
			{
				PixelRig->SetFocusPoint(CamFocus);
			}
		}
	}

	ProbeSummary = FString::Printf(TEXT("balance probe pass=%d fail=%d"), ProbePass, ProbeFail);
	if (ProbeFail == 0)
	{
		UE_LOG(LogRV, Display, TEXT("RVPROBE_BAL_OK pass=%d"), ProbePass);
	}
	else
	{
		UE_LOG(LogRV, Error, TEXT("RVPROBE_BAL_FAIL pass=%d fail=%d"), ProbePass, ProbeFail);
	}

	// 拍照前才撒细胞（探针本身是 0.45s 才被调起的，所以这里的 0.9 是"绝对 1.35s"，
	// 距 1.8s 的截图还有 0.45s —— 太早撒会被磁吸吞掉，太晚就拍不到）。
	FTimerHandle HPose;
	GetWorldTimerManager().SetTimer(HPose, this, &ARVGameMode::PosePlaytestShot, 0.9f, false);
}

void ARVGameMode::PosePlaytestShot()
{
	ARVPlayerChar* Player = Cast<ARVPlayerChar>(UGameplayStatics::GetPlayerPawn(this, 0));
	if (!Player || !Player->Move)
	{
		return;
	}

	const FVector Feet = Player->GetActorLocation() - FVector(0.0f, 0.0f, Player->GetHalfHeight());
	const float Facing = static_cast<float>(Player->Move->GetFacing());

	// 落在磁吸圈（260uu）边缘以内一点点，但此刻不再推进拾取 —— 于是它们就停在
	// 半空中朝玩家倾斜的位置，正是"刚打出来、正要飞来"那一瞬。
	SpawnPickup(Feet + FVector(95.0f * Facing, 0.0f, 46.0f), 1);
	SpawnPickup(Feet + FVector(150.0f * Facing, 0.0f, 30.0f), 1);
	SpawnPickup(Feet + FVector(205.0f * Facing, 0.0f, 24.0f), 1);

	for (int32 i = 0; i < 9; ++i)
	{
		StepPickups(1.0f / 120.0f);
	}
}

// ---------------------------------------------------------------- B7 探针（经济物件）

void ARVGameMode::RunB7Probe()
{
	ARVPlayerChar* Player = Cast<ARVPlayerChar>(UGameplayStatics::GetPlayerPawn(this, 0));
	UWorld* World = GetWorld();
	if (!Player || !Player->Move || !Player->Weapon || !Progression || !World)
	{
		ProbeFail = 1;
		ProbeSummary = TEXT("RVPROBE_B7_FAIL missing actor");
		UE_LOG(LogRV, Error, TEXT("[RVB7] FAIL missing actor"));
		return;
	}

	ProbePass = 0;
	ProbeFail = 0;

	auto Check = [this](bool bOk, const FString& Name, const FString& Detail)
	{
		if (bOk)
		{
			++ProbePass;
			UE_LOG(LogRV, Display, TEXT("[RVB7] PASS %s  %s"), *Name, *Detail);
		}
		else
		{
			++ProbeFail;
			UE_LOG(LogRV, Error, TEXT("[RVB7] FAIL %s  %s"), *Name, *Detail);
		}
	};

	URVMovementComponent* PM = Player->Move;
	const float Dt = 1.0f / 120.0f;
	Player->bSimulatedInput = true;
	PM->SetSimulatedExternal(true);
	Player->Weapon->SetSimulatedExternal(true);
	bHitStopEnabled = false;

	auto StepPickupsN = [this, Dt](int32 Count)
	{
		for (int32 i = 0; i < Count; ++i)
		{
			StepPickups(Dt);
		}
	};

	Progression->ResetStorage();

	// --- 1. 关卡里真的摆出来了 ---
	Check(Chests.Num() >= 1 && Shops.Num() >= 1 && Portal != nullptr, TEXT("props-present"),
		FString::Printf(TEXT("chests=%d shops=%d portal=%d"),
			Chests.Num(), Shops.Num(), Portal ? 1 : 0));

	// --- 2. 全是无碰撞：物件不能挡跑动，也不能改 M3 的碰撞 box 数 ---
	{
		bool bNoCollision = true;
		for (const ARVChest* Chest : Chests)
		{
			bNoCollision &= Chest->Body->GetCollisionEnabled() == ECollisionEnabled::NoCollision;
			bNoCollision &= Chest->Lid->GetCollisionEnabled() == ECollisionEnabled::NoCollision;
		}
		for (const ARVShop* Shop : Shops)
		{
			bNoCollision &= Shop->Base->GetCollisionEnabled() == ECollisionEnabled::NoCollision;
		}
		if (Portal)
		{
			bNoCollision &= Portal->FrameL->GetCollisionEnabled() == ECollisionEnabled::NoCollision;
			bNoCollision &= Portal->FrameR->GetCollisionEnabled() == ECollisionEnabled::NoCollision;
		}
		Check(bNoCollision, TEXT("props-no-collision"), TEXT("all parts NoCollision"));
	}

	// --- 3. 宝箱开箱：掉落的细胞数 == 箱内数 ---
	{
		// 现摆一个普通箱来测：关卡里那个可能是封印箱（还得先解锁），混在一起就验不清"开箱掉几个"。
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ARVChest* ProbeChest = World->SpawnActor<ARVChest>(
			ARVChest::StaticClass(), SpawnPoint + FVector(-200.0f, 0.0f, 0.0f),
			FRotator::ZeroRotator, Params);
		if (ProbeChest)
		{
			ProbeChest->InitChest(5, 0);
			const int32 SpawnedBefore = PickupsSpawned;
			const bool bOpened = ProbeChest->Interact(Progression, Player);
			const int32 Delta = PickupsSpawned - SpawnedBefore;
			Check(bOpened && ProbeChest->IsOpened() && Delta == 5, TEXT("chest-opens-and-drops"),
				FString::Printf(TEXT("ok=%d opened=%d cells=%d spawnedDelta=%d"),
					bOpened ? 1 : 0, ProbeChest->IsOpened() ? 1 : 0, ProbeChest->GetCells(), Delta));
			ProbeChest->Destroy();
		}
	}

	// --- 4. 封印箱：没细胞打不开、有细胞才扣钱解锁 ---
	{
		const FVector Spot = SpawnPoint + FVector(150.0f, 0.0f, 0.0f);
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ARVChest* Sealed = World->SpawnActor<ARVChest>(
			ARVChest::StaticClass(), Spot, FRotator::ZeroRotator, Params);
		if (Sealed)
		{
			Sealed->InitChest(12, 8);
			Progression->ResetStorage();

			const bool bNoCells = Sealed->Interact(Progression, Player);
			Check(!bNoCells && Sealed->IsLocked(), TEXT("sealed-needs-cells"),
				FString::Printf(TEXT("opened=%d locked=%d reason='%s'"),
					bNoCells ? 1 : 0, Sealed->IsLocked() ? 1 : 0, *Progression->GetLastFailReason()));

			Progression->AddRunCells(20);
			const int32 RunBefore = Progression->GetRunCells();
			const bool bUnseal = Sealed->Interact(Progression, Player);
			Check(bUnseal && !Sealed->IsLocked() && RunBefore - Progression->GetRunCells() == 8,
				TEXT("sealed-spends-run-cells"),
				FString::Printf(TEXT("ok=%d run %d->%d locked=%d"),
					bUnseal ? 1 : 0, RunBefore, Progression->GetRunCells(), Sealed->IsLocked() ? 1 : 0));
			Sealed->Destroy();
		}
	}

	// --- 5. 商店：三件依次买、扣钱、生效、卖完熄灯 ---
	if (Shops.Num() > 0)
	{
		ARVShop* Shop = Shops[0];
		Progression->ResetStorage();
		Progression->AddRunCells(200);

		const int32 Run0 = Progression->GetRunCells();
		const float MaxHP0 = Player->GetMaxHealth();
		const bool bHeal = Shop->Interact(Progression, Player);
		Check(bHeal && Shop->GetSoldCount() == 1 && Run0 - Progression->GetRunCells() == 15,
			TEXT("shop-buys-heal"),
			FString::Printf(TEXT("ok=%d sold=%d run %d->%d"),
				bHeal ? 1 : 0, Shop->GetSoldCount(), Run0, Progression->GetRunCells()));

		const bool bMaxHP = Shop->Interact(Progression, Player);
		Check(bMaxHP && Player->GetMaxHealth() > MaxHP0 + 14.5f, TEXT("shop-maxhp-applies"),
			FString::Printf(TEXT("ok=%d maxhp %.0f->%.0f"), bMaxHP ? 1 : 0, MaxHP0, Player->GetMaxHealth()));

		Shop->Interact(Progression, Player);
		FLinearColor PromptCol;
		const FString Prompt = Shop->GetPrompt(Progression, PromptCol);
		Check(Shop->GetUnsoldCount() == 0 && Prompt.IsEmpty(), TEXT("shop-sells-out"),
			FString::Printf(TEXT("unsold=%d prompt='%s'"), Shop->GetUnsoldCount(), *Prompt));
	}

	// --- 6. 提示行真的走到 HUD 上（Tick 里填 PromptText）---
	{
		Progression->ResetStorage();

		// 已开的箱子不该再提示"OPEN"：站过去必须空白，否则玩家会一直按 F 而无事发生。
		if (Chests.Num() > 0)
		{
			Chests[0]->Open();
			PM->ResetState(Chests[0]->GetActorLocation() + FVector(110.0f, 0.0f, 100.0f));
			PromptText.Reset();
			Tick(0.0f);   // 探针是同步的，等不到引擎回调，手动跑一次
			Check(PromptText.IsEmpty(), TEXT("prompt-clears-after-open"),
				FString::Printf(TEXT("prompt='%s'"), *PromptText));
		}

		// 第 5 步已经把柜买空了，这里现摆一台没卖过的来验提示。
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ARVShop* Fresh = World->SpawnActor<ARVShop>(
			ARVShop::StaticClass(), SpawnPoint + FVector(220.0f, 0.0f, 0.0f),
			FRotator::ZeroRotator, Params);
		if (Fresh)
		{
			// 必须进 Shops 数组：Tick 遍历的是它，不登记的话 HUD 永远看不到这台新店。
			Shops.Add(Fresh);
			PM->ResetState(Fresh->GetActorLocation() + FVector(-110.0f, 0.0f, 100.0f));
			PromptText.Reset();
			Tick(0.0f);
			Check(!PromptText.IsEmpty(), TEXT("prompt-shows-on-shop"),
				FString::Printf(TEXT("prompt='%s' unsold=%d"), *PromptText, Fresh->GetUnsoldCount()));
		}
	}

	// --- 7. 传送门触发半径 + 通关结算 ---
	if (Portal)
	{
		PM->ResetState(Portal->GetActorLocation());
		const bool bInside = Portal->IsPlayerInside(Player);
		PM->ResetState(Portal->GetActorLocation() + FVector(300.0f, 0.0f, 100.0f));
		const bool bOutside = Portal->IsPlayerInside(Player);
		Check(bInside && !bOutside, TEXT("portal-trigger-radius"),
			FString::Printf(TEXT("inside=%d outside=%d"), bInside ? 1 : 0, bOutside ? 1 : 0));

		Progression->AddRunCells(9);
		const int32 SeedBefore = CurrentSeed;
		const int32 BankBefore = Progression->GetBankCells();
		OnLevelCleared();   // 就是 Tick 里"走进门"调的那一句
		Check(CurrentSeed == SeedBefore + 1 && Progression->GetBankCells() >= BankBefore + 9,
			TEXT("portal-clears-level"),
			FString::Printf(TEXT("seed %d->%d bank %d->%d"),
				SeedBefore, CurrentSeed, BankBefore, Progression->GetBankCells()));
	}

	// ---- 三张特写：宝箱两态 / 商店 / 传送门 ----
	// 塞进一张图会糊成一团（三件尺寸不同、各自还带光晕，480x270 下并排就是一堆杂色），
	// 所以每件单独一个机位：一张只交代一件事，验收时才能逐项核对。
	FActorSpawnParameters ShootParams;
	ShootParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	const float GroundZ = SpawnPoint.Z - 100.0f;
	const FVector ChestBase(SpawnPoint.X + 200.0f, 0.0f, GroundZ);

	// 宝箱两态并排：同尺寸、同底座，差别全在"盖有没有掀开、有没有光"。
	ARVChest* SealedShot = World->SpawnActor<ARVChest>(
		ARVChest::StaticClass(), ChestBase, FRotator::ZeroRotator, ShootParams);
	if (SealedShot)
	{
		SealedShot->InitChest(12, 8);
	}
	ARVChest* OpenedShot = World->SpawnActor<ARVChest>(
		ARVChest::StaticClass(), ChestBase + FVector(260.0f, 0.0f, 0.0f),
		FRotator::ZeroRotator, ShootParams);
	if (OpenedShot)
	{
		OpenedShot->InitChest(5, 0);
		OpenedShot->Open();
	}

	// 商店：买掉一格留作"已售"，一张图里同时有货/缺货。
	ARVShop* ShopShot = World->SpawnActor<ARVShop>(
		ARVShop::StaticClass(), ChestBase + FVector(660.0f, 0.0f, 0.0f),
		FRotator::ZeroRotator, ShootParams);
	if (ShopShot)
	{
		Progression->AddRunCells(50);
		ShopShot->BuyIndex(0, Progression, Player);
	}

	// 三张图各拍一件：用可见性切换把别的物件关掉。
	// 空间上挪开是不行的 —— 起点房只有 1400uu，三件摆开必然有两件挤进同一机位。
	DamageNumbers.Reset();
	Player->SetActorHiddenInGame(true);   // 图鉴里不放一个站着不动的角色
	bCameraFollow = false;

	auto ShowOnly = [](AActor* A, bool bShow)
	{
		if (IsValid(A))
		{
			A->SetActorHiddenInGame(!bShow);
		}
	};
	// 图鉴期间把枢纽台也关掉：起点房第 5/10 格就是两座 altar，会和宝箱/商店摆在同一屏。
	for (ARVAltar* Altar : Altars)
	{
		ShowOnly(Altar, false);
	}
	ShowOnly(ShopShot, false);

	UE_LOG(LogRV, Display, TEXT("[RVB7] shot actors: chest=%d/%d shop=%d"),
		SealedShot ? 1 : 0, OpenedShot ? 1 : 0, ShopShot ? 1 : 0);

	// 机位一律从**物件自己的 Actor 位置**推出来。之前商店用的是 "SpawnPoint.X + 860"，
	// 和 SpawnActor 的落点各算一遍，两边一旦有偏差（本次就偏了），镜头就对着空气。
	// 图鉴机位必须以物件为准，不是以推导出来的预期坐标为准。
	const FVector ShopLoc = IsValid(ShopShot)
		? ShopShot->GetActorLocation()
		: ChestBase + FVector(660.0f, 0.0f, 0.0f);
	const FVector PortalLoc = IsValid(Portal) ? Portal->GetActorLocation() : FVector::ZeroVector;

	UE_LOG(LogRV, Display,
		TEXT("[RVB7] focus src: shelfBase=%s shop=%s portal=%s spawn=%s"),
		*ChestBase.ToString(), *ShopLoc.ToString(), *PortalLoc.ToString(), *SpawnPoint.ToString());

	// 传送门零件位置也打出来：截图里门中间有一根灰色竖条，要确认它是门的部件还是前景装饰。
	if (IsValid(Portal))
	{
		TArray<UPrimitiveComponent*> PortalParts;
		Portal->GetComponents<UPrimitiveComponent>(PortalParts);
		for (UPrimitiveComponent* Part : PortalParts)
		{
			UE_LOG(LogRV, Display, TEXT("[RVB7]   portal part %-12s world=%s scale=%s vis=%d"),
				*Part->GetName(),
				*Part->GetComponentLocation().ToCompactString(),
				*Part->GetRelativeScale3D().ToCompactString(),
				Part->IsVisible() ? 1 : 0);
		}
	}

	CamFocus = ChestBase + FVector(130.0f, 0.0f, 72.0f);
	if (PixelRig)
	{
		PixelRig->SetFocusPoint(CamFocus);
		PixelRig->SnapToFocus();
	}

	// 时序：**切可见性和截图必须分两步**。SetActorHiddenInGame 要靠下一帧的渲染状态更新，
	// 同一帧里隐藏完立刻 RequestShot，抓到的还是旧状态（第一版第二张图里宝箱就是没藏掉）。
	// 所以每段都留 0.7s：切状态 → 等渲染 → 拍。

	// 1) 宝箱两态（封印 / 已开）
	ShowOnly(SealedShot, true);
	ShowOnly(OpenedShot, true);
	FTimerHandle HChest;
	GetWorldTimerManager().SetTimer(HChest, FTimerDelegate::CreateWeakLambda(this, [this]()
	{
		RequestShot(TEXT("B7_Chest"));
	}), 0.5f, false);

	// 2) 商店（三格货架，最左一格已售）
	FTimerHandle HShopSwitch;
	GetWorldTimerManager().SetTimer(HShopSwitch, FTimerDelegate::CreateWeakLambda(this,
		[this, SealedShot, OpenedShot, ShopShot, ShopLoc, ShowOnly]()
		{
			ShowOnly(SealedShot, false);
			ShowOnly(OpenedShot, false);
			ShowOnly(ShopShot, true);
			// 44uu ≈ 台面(71uu)的一半稍上：把整个货架摆在画面正中。
			const FVector Focus = ShopLoc + FVector(0.0f, 0.0f, 44.0f);
			CamFocus = Focus;
			UE_LOG(LogRV, Display, TEXT("[RVB7] shop shot focus=%s"), *Focus.ToCompactString());
			if (PixelRig)
			{
				PixelRig->SetFocusPoint(Focus);
				PixelRig->SnapToFocus();
			}
		}), 0.7f, false);

	FTimerHandle HShop;
	GetWorldTimerManager().SetTimer(HShop, FTimerDelegate::CreateWeakLambda(this, [this]()
	{
		RequestShot(TEXT("B7_Shop"));
	}), 1.3f, false);

	// 3) 终点房的传送门（真实关卡里的那个，带玩家站在门前）
	FTimerHandle HPortalSwitch;
	GetWorldTimerManager().SetTimer(HPortalSwitch, FTimerDelegate::CreateWeakLambda(this,
		[this, ShopShot, ShowOnly]()
		{
			ARVPlayerChar* P = Cast<ARVPlayerChar>(UGameplayStatics::GetPlayerPawn(this, 0));
			if (!Portal || !P || !P->Move)
			{
				return;
			}
			ShowOnly(ShopShot, false);
			P->SetActorHiddenInGame(false);
			const FVector PL = Portal->GetActorLocation();
			// 站在门的**左侧**、面朝右：+190 会把它推进终点房的右侧墙里（上一版图里就只剩
			// 一个卡在墙缝里的青色小点）。而且在门前观感上"人看成门"也比"门看成人"顺。
			P->Move->ResetState(PL + FVector(-160.0f, 0.0f, 100.0f));
			P->Move->SetFacing(1);
			CamFocus = PL + FVector(0.0f, 0.0f, 96.0f);
			UE_LOG(LogRV, Display, TEXT("[RVB7] portal shot focus=%s player=%s"),
				*CamFocus.ToCompactString(), *P->GetActorLocation().ToCompactString());
			if (PixelRig)
			{
				PixelRig->SetFocusPoint(CamFocus);
				PixelRig->SnapToFocus();
			}
		}), 1.5f, false);

	FTimerHandle HPortal;
	GetWorldTimerManager().SetTimer(HPortal, FTimerDelegate::CreateWeakLambda(this, [this]()
	{
		RequestShot(TEXT("B7_Portal"));
	}), 2.1f, false);

	ProbeSummary = FString::Printf(TEXT("B7 probe pass=%d fail=%d"), ProbePass, ProbeFail);
	if (ProbeFail == 0)
	{
		UE_LOG(LogRV, Display, TEXT("RVPROBE_B7_OK pass=%d"), ProbePass);
	}
	else
	{
		UE_LOG(LogRV, Error, TEXT("RVPROBE_B7_FAIL pass=%d fail=%d"), ProbePass, ProbeFail);
	}
}

void ARVGameMode::RunM6Probe()
{
	ProbePass = 0;
	ProbeFail = 0;

	auto Check = [this](bool bOk, const FString& Name, const FString& Detail)
	{
		if (bOk)
		{
			++ProbePass;
			UE_LOG(LogRV, Display, TEXT("[RVM6] PASS %s  %s"), *Name, *Detail);
		}
		else
		{
			++ProbeFail;
			UE_LOG(LogRV, Error, TEXT("[RVM6] FAIL %s  %s"), *Name, *Detail);
		}
	};

	const TArray<FRVRoomChunk>& Library = RVRoomLibrary::Chunks();
	UWorld* World = GetWorld();
	ARVPlayerChar* Player = Cast<ARVPlayerChar>(UGameplayStatics::GetPlayerPawn(this, 0));

	// ---- 1. 房间库自检（含"支线壁龛可以没有门"这条新例外）----
	TArray<FString> Problems;
	RVRoomLibrary::Validate(Problems);
	Check(Problems.Num() == 0, TEXT("room-library-valid"),
		Problems.Num() == 0 ? FString::Printf(TEXT("%d chunks"), Library.Num())
			: FString::Printf(TEXT("%d problems: %s"), Problems.Num(), *Problems[0]));

	// ---- 2. 主链里必须有一间带天花板洞的 fork ----
	int32 ForkRoom = INDEX_NONE;
	FRVShaft Shaft;
	for (int32 i = 0; i < Layout.Rooms.Num(); ++i)
	{
		const FRVRoomChunk& Chunk = Library[Layout.Rooms[i].ChunkIndex];
		if (Chunk.Tag == TEXT("fork") && Chunk.Shafts.Num() > 0)
		{
			ForkRoom = i;
			Shaft = Chunk.Shafts[0];
			break;
		}
	}
	Check(ForkRoom != INDEX_NONE, TEXT("fork-room-present"),
		FString::Printf(TEXT("rooms=%d fork=%d"), Layout.Rooms.Num(), ForkRoom));

	// ---- 3. 支线挂上去了，且原点正好压在宿主天花板那一行 ----
	bool bAligned = false;
	FString AlignDetail = TEXT("no branch");
	if (Layout.BranchLinks.Num() == 1 && Layout.Branches.Num() == 1 && ForkRoom != INDEX_NONE)
	{
		const FRVLevelLayout& L = Layout;
		const FRVRoomPlacement& HostRoom = L.Rooms[L.BranchLinks[0].HostRoom];
		const FRVRoomChunk& Host = Library[HostRoom.ChunkIndex];
		const FRVRoomPlacement& Branch = L.Branches[L.BranchLinks[0].BranchIndex];
		bAligned = L.BranchLinks[0].HostRoom == ForkRoom
			&& Branch.Origin.Y == HostRoom.Origin.Y + Host.Height - 1;
		AlignDetail = FString::Printf(TEXT("host=%d branch=(%d,%d) hostTop=%d"),
			L.BranchLinks[0].HostRoom, Branch.Origin.X, Branch.Origin.Y, HostRoom.Origin.Y + Host.Height - 1);
	}
	Check(Layout.Branches.Num() == 1 && bAligned, TEXT("branch-attached"), AlignDetail);

	// ---- 4. 整个布局过 Validate：门对齐 + 支线覆盖洞口 + 可攀性（按跳跃参数真跑 BFS）----
	FString Error;
	const bool bValid = RVLevelGenerator::Validate(Layout, Error);
	Check(bValid, TEXT("layout-valid"), bValid ? TEXT("ok") : Error);

	// ---- 5. 支线里不许刷怪（它是奖励房，不是战场）----
	int32 EnemiesInBranch = 0;
	FBox BranchBox(ForceInit);
	if (Layout.Branches.Num() == 1)
	{
		const FRVRoomPlacement& Branch = Layout.Branches[0];
		const FRVRoomChunk& Vault = Library[Branch.ChunkIndex];
		BranchBox = FBox(
			FVector(Branch.Origin.X * RV_CELL_SIZE, -200.0f, Branch.Origin.Y * RV_CELL_SIZE),
			FVector((Branch.Origin.X + Vault.Width) * RV_CELL_SIZE, 200.0f,
				(Branch.Origin.Y + Vault.Height) * RV_CELL_SIZE));
		for (const ARVEnemy* Enemy : Enemies)
		{
			if (IsValid(Enemy) && BranchBox.IsInsideOrOn(Enemy->GetActorLocation()))
			{
				++EnemiesInBranch;
			}
		}
	}
	Check(EnemiesInBranch == 0, TEXT("branch-has-no-enemy"),
		FString::Printf(TEXT("%d enemies inside branch"), EnemiesInBranch));

	// ---- 6. 支线里必须有奖励（宝箱或商店）----
	int32 PropsInBranch = 0;
	FString PropKind = TEXT("none");
	if (Layout.Branches.Num() == 1)
	{
		for (const ARVChest* Chest : Chests)
		{
			if (IsValid(Chest) && BranchBox.IsInsideOrOn(Chest->GetActorLocation()))
			{
				++PropsInBranch;
				PropKind = TEXT("chest");
			}
		}
		for (const ARVShop* Shop : Shops)
		{
			if (IsValid(Shop) && BranchBox.IsInsideOrOn(Shop->GetActorLocation()))
			{
				++PropsInBranch;
				PropKind = TEXT("shop");
			}
		}
	}
	Check(PropsInBranch > 0, TEXT("branch-has-reward"),
		FString::Printf(TEXT("%d props (%s)"), PropsInBranch, *PropKind));

	// ---- 7. 单向薄板：数量 + 两段真实物理 ----
	const int32 OneWay = LevelBuilder ? LevelBuilder->GetOneWayCount() : 0;
	Check(OneWay > 0, TEXT("oneway-platforms-built"), FString::Printf(TEXT("%d plates"), OneWay));

	if (Player && Player->Move && Layout.Branches.Num() == 1 && ForkRoom != INDEX_NONE)
	{
		URVMovementComponent* PM = Player->Move;
		const float Dt = 1.0f / 120.0f;
		Player->bSimulatedInput = true;
		PM->SetSimulatedExternal(true);
		bHitStopEnabled = false;

		const FRVRoomPlacement& HostRoom = Layout.Rooms[ForkRoom];
		const FRVRoomPlacement& Branch = Layout.Branches[0];
		const FRVRoomChunk& Vault = Library[Branch.ChunkIndex];
		const float ShelfZ = (Branch.Origin.Y + 1) * RV_CELL_SIZE;   // 壁龛地板顶面

		// 7a. 从壁龛内部往下掉：必须被薄板接住（而不是穿过去掉回主房）
		const float CenterX = (Branch.Origin.X + Vault.Width * 0.5f) * RV_CELL_SIZE;
		PM->ResetState(FVector(CenterX, 0.0f, ShelfZ + 240.0f));
		PM->SimulateSteps(90, Dt, FRVInputState());
		const float LandedZ = Player->GetActorLocation().Z;
		const bool bCaught = PM->IsOnGround() && PM->IsOnOneWay()
			&& FMath::Abs(LandedZ - (ShelfZ + 100.0f)) < 8.0f;
		Check(bCaught, TEXT("oneway-catches-fall"),
			FString::Printf(TEXT("z=%.1f shelf=%.1f onGround=%d oneway=%d"),
				LandedZ, ShelfZ, PM->IsOnGround() ? 1 : 0, PM->IsOnOneWay() ? 1 : 0));

		// 7b. 站在薄板上按 下+跳：必须漏下去（否则进了壁龛就出不来）
		FRVInputState Drop;
		Drop.bDownHeld = true;
		Drop.bJumpPressed = true;
		PM->SetInput(Drop);
		PM->StepFixed(Dt);
		FRVInputState Fall;
		Fall.bDownHeld = true;
		PM->SimulateSteps(48, Dt, Fall);
		const float AfterDropZ = Player->GetActorLocation().Z;
		// 判据是"离开了壁龛地板"，不是"掉到底" —— 正下方就是主房里那级最高台阶（薄板），
		// 漏下去 100uu 就会停在那儿，正好证明"能下来且下面接得住"。
		Check(AfterDropZ <= LandedZ - 50.0f, TEXT("oneway-drop-through"),
			FString::Printf(TEXT("z %.1f -> %.1f (shelf %.1f)"), LandedZ, AfterDropZ, ShelfZ));

		// 7c. 从梯子最高一级起跳，必须真的能进壁龛 —— 这是"支线可玩"的最终判据。
		const FRVRoomChunk& Host = Library[HostRoom.ChunkIndex];
		int32 TopRow = INDEX_NONE;
		float TopX = 0.0f;
		for (int32 Y = Host.Height - 1; Y >= 0 && TopRow == INDEX_NONE; --Y)
		{
			for (int32 X = Shaft.X; X < Shaft.X + Shaft.Width; ++X)
			{
				if (Host.CellAt(X, Y) == static_cast<uint8>(ERVCell::Platform))
				{
					TopRow = Y;
					TopX = (HostRoom.Origin.X + X + 0.5f) * RV_CELL_SIZE;
					break;
				}
			}
		}

		if (TopRow != INDEX_NONE)
		{
			const float TopFootZ = (HostRoom.Origin.Y + TopRow + 1) * RV_CELL_SIZE;
			PM->ResetState(FVector(TopX, 0.0f, TopFootZ + 100.0f));
			PM->SimulateSteps(20, Dt, FRVInputState());   // 先站稳

			FRVInputState Jump;
			Jump.bJumpHeld = true;
			Jump.bJumpPressed = true;
			PM->SetInput(Jump);
			PM->StepFixed(Dt);
			// 边沿只在第一步有效：不清掉的话后面 70 步会每步都重新触发一次跳跃。
			Jump.bJumpPressed = false;
			PM->SimulateSteps(70, Dt, Jump);
			const float ClimbZ = Player->GetActorLocation().Z;
			Check(PM->IsOnOneWay() && FMath::Abs(ClimbZ - (ShelfZ + 100.0f)) < 8.0f,
				TEXT("jump-into-vault"),
				FString::Printf(TEXT("from foot %.0f -> z %.1f (shelf %.0f)"), TopFootZ, ClimbZ, ShelfZ));
		}
		else
		{
			Check(false, TEXT("jump-into-vault"), TEXT("no platform under shaft"));
		}
	}
	else
	{
		Check(false, TEXT("oneway-catches-fall"), TEXT("no player"));
		Check(false, TEXT("oneway-drop-through"), TEXT("no player"));
		Check(false, TEXT("jump-into-vault"), TEXT("no player"));
	}

	// ---- 8. 50 局：每局都必须有支线，且整份布局过校验 ----
	int32 BadLayouts = 0;
	int32 NoBranch = 0;
	FString FirstBad;
	for (int32 i = 0; i < 50; ++i)
	{
		const int32 Seed = 7300 + i;
		const FRVLevelLayout L = RVLevelGenerator::Generate(Seed, 8);
		FString LError;
		if (!RVLevelGenerator::Validate(L, LError))
		{
			++BadLayouts;
			if (FirstBad.IsEmpty())
			{
				FirstBad = FString::Printf(TEXT("seed %d: %s"), Seed, *LError);
			}
		}
		if (L.Branches.Num() == 0)
		{
			++NoBranch;
		}
	}
	Check(BadLayouts == 0, TEXT("50-seeds-valid"),
		BadLayouts == 0 ? TEXT("all ok") : FirstBad);
	Check(NoBranch == 0, TEXT("50-seeds-have-branch"),
		FString::Printf(TEXT("%d/%d without branch"), NoBranch, 50));

	// ---- 9. 图鉴机位：一屏装不下"房间 + 壁龛"（竖直 1080uu vs 1400uu），所以拍两张 ----
	bCameraFollow = false;
	if (ForkRoom != INDEX_NONE)
	{
		const FRVRoomPlacement& HostRoom = Layout.Rooms[ForkRoom];
		const FRVRoomChunk& Host = Library[HostRoom.ChunkIndex];
		CamFocus = FVector(
			(HostRoom.Origin.X + Host.Width * 0.5f) * RV_CELL_SIZE,
			0.0f,
			(HostRoom.Origin.Y + Host.Height * 0.5f) * RV_CELL_SIZE + 60.0f);
		if (PixelRig)
		{
			PixelRig->SetFocusPoint(CamFocus);
		}
		if (Player)
		{
			// 站在梯子中段，面朝右 —— 让"一串交错薄板"成为画面主体。
			Player->Move->ResetState(FVector(
				(HostRoom.Origin.X + 4.5f) * RV_CELL_SIZE, 0.0f,
				(HostRoom.Origin.Y + 5.0f) * RV_CELL_SIZE + 100.0f));
			Player->Move->SetFacing(1);
		}
	}

	// 第一张：支线入口（主房里的薄板梯子 + 头顶洞口）
	FTimerHandle HShotLadder;
	GetWorldTimerManager().SetTimer(HShotLadder, FTimerDelegate::CreateWeakLambda(this, [this]()
	{
		RequestShot(TEXT("M6_Branch"));
	}), 0.7f, false);

	// 第二张：壁龛内部（箱子 + 脚下那行单向薄板 + 洞口）。机位和站位分两步改，
	// 和 B7 一样：同帧改完立刻拍，抓到的还是上一帧的渲染状态。
	if (ForkRoom != INDEX_NONE && Layout.Branches.Num() == 1)
	{
		const FRVRoomPlacement& Branch = Layout.Branches[0];
		const FRVRoomChunk& Vault = Library[Branch.ChunkIndex];

		FTimerHandle HMove;
		GetWorldTimerManager().SetTimer(HMove, FTimerDelegate::CreateWeakLambda(this,
			[this, Branch, Vault]()
		{
			CamFocus = FVector(
				(Branch.Origin.X + Vault.Width * 0.5f) * RV_CELL_SIZE,
				0.0f,
				(Branch.Origin.Y + 3.0f) * RV_CELL_SIZE);
			if (PixelRig)
			{
				PixelRig->SetFocusPoint(CamFocus);
			}
			// 站在箱子左边一格半：太靠中间会和箱子叠在一起（116uu 宽的箱体比想象中占地方）。
			if (ARVPlayerChar* P = Cast<ARVPlayerChar>(UGameplayStatics::GetPlayerPawn(this, 0)))
			{
				P->Move->ResetState(FVector(
					(Branch.Origin.X + Vault.Width * 0.5f) * RV_CELL_SIZE - 150.0f,
					0.0f,
					(Branch.Origin.Y + 2.0f) * RV_CELL_SIZE));
				P->Move->SetFacing(1);
			}
		}), 1.1f, false);

		FTimerHandle HShotVault;
		GetWorldTimerManager().SetTimer(HShotVault, FTimerDelegate::CreateWeakLambda(this, [this]()
		{
			RequestShot(TEXT("M6_Vault"));
		}), 1.6f, false);
	}

	ProbeSummary = FString::Printf(TEXT("RVPROBE_M6_%s pass=%d fail=%d"),
		ProbeFail == 0 ? TEXT("OK") : TEXT("FAIL"), ProbePass, ProbeFail);
	UE_LOG(LogRV, Display, TEXT("[RVM6] %s"), *ProbeSummary);
}

void ARVGameMode::TakeShot()
{
	// 首帧在编译着色器时会卡住好几秒，这时截出来是黑的。
	// 等真正渲染过若干帧再拍。
	if (FrameCount < 8)
	{
		FTimerHandle HRetry;
		GetWorldTimerManager().SetTimer(HRetry, this, &ARVGameMode::TakeShot, 0.1f, false);
		return;
	}

	RequestShot(ShotName);
}

void ARVGameMode::RequestShot(const FString& Name)
{
	FScreenshotRequest::RequestScreenshot(
		FPaths::ProjectSavedDir() / (Name + TEXT(".png")), false, false);
	UE_LOG(LogRV, Display, TEXT("[RV] screenshot %s at frame %d"), *Name, FrameCount);
}

void ARVGameMode::DoQuit()
{
	UE_LOG(LogRV, Display, TEXT("RV_EXIT_BEGIN"));
	UKismetSystemLibrary::QuitGame(this, GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr,
		EQuitPreference::Quit, false);
}

// ---------------------------------------------------------------- B2 武器验收机位

void ARVGameMode::RunArmsShots()
{
	ARVPlayerChar* Player = Cast<ARVPlayerChar>(UGameplayStatics::GetPlayerPawn(this, 0));
	if (!Player || !Player->Weapon || !Player->Move || !Player->ArtRig)
	{
		UE_LOG(LogRV, Error, TEXT("[RV] arms shots: missing player"));
		return;
	}

	URVWeaponComponent* W = Player->Weapon;
	URVArtRigComponent* Rig = Player->ArtRig;
	const FVector Hand(0.0f, 0.0f, -56.0f);
	const FVector Forearm(0.0f, 0.0f, -30.0f);

	// 让武器按真实时间自己走，三个阶段各拉长到 1s：姿态先稳定下来再拍。
	// （第一版是探针手动步进 + 定时器截图，结果定时器在角色 Tick 之后触发，
	//   拍到的是上一帧的姿态，怎么看都像方向反了。）
	Player->bSimulatedInput = true;
	Player->Move->SetSimulatedExternal(true);
	W->SetSimulatedExternal(false);
	W->AdvanceScale = 0.0f;
	bHitStopEnabled = false;

	FRVAttackDef Slow;
	Slow.Damage = 0.0f;
	Slow.Windup = 1.0f;
	Slow.Active = 1.0f;
	Slow.Recovery = 1.0f;
	Slow.ComboCancelStart = 999.0f;
	Slow.HitboxOffset = FVector(5000.0f, 0.0f, 0.0f);   // 打不到东西，这几张只看姿态
	Slow.HitboxSize = FVector(10.0f, 10.0f, 10.0f);
	Slow.Knockback = 0.0f;
	Slow.HitStop = 0.0f;
	TArray<FRVAttackDef> Defs;
	Defs.Add(Slow);
	W->SetAttackDefs(Defs);
	W->ComboResetTime = 999.0f;

	auto At = [this](float Delay, TFunction<void()> Fn)
	{
		FTimerHandle Handle;
		GetWorldTimerManager().SetTimer(
			Handle, FTimerDelegate::CreateWeakLambda(this, [Fn]() { Fn(); }), Delay, false);
	};

	// 每张图都把此刻的姿态打出来，和截图左右对照（世界 +X 在屏幕左侧，见 HUD 投影公式）
	auto Shot = [this, W, Rig, Player](const TCHAR* Name)
	{
		FVector ArmDir = FVector::ZeroVector;
		if (const USceneComponent* Arm = Rig->GetPart(TEXT("armR")))
		{
			ArmDir = Arm->GetComponentTransform().TransformVectorNoScale(FVector(0.0f, 0.0f, -1.0f));
		}
		UE_LOG(LogRV, Display,
			TEXT("[RV] arms shot %s: phase=%d facing=%d armDir=(%.2f,%.2f) fxLive=%d"),
			Name, static_cast<int32>(W->GetPhase()),
			Player->Move ? Player->Move->GetFacing() : 0, ArmDir.X, ArmDir.Z,
			FxPool ? FxPool->GetLiveCount() : -1);
		RequestShot(Name);
	};

	At(0.05f, [W]() { W->QueueAttack(); });
	At(0.90f, [Shot]() { Shot(TEXT("Art_B2_1_windup")); });     // 前摇末：刀举在身后上方
	At(1.90f, [Shot]() { Shot(TEXT("Art_B2_2_active")); });     // 判定窗口末：刀劈到身前
	At(2.70f, [Shot]() { Shot(TEXT("Art_B2_3_recovery")); });   // 后摇中后段：收招
	At(3.10f, [W, Rig, Hand]()
	{
		W->ResetWeapon();
		Rig->AttachSpec(TEXT("armR"), TEXT("weapon_greatsword"), Hand);
	});
	At(3.40f, [Shot]() { Shot(TEXT("Art_B2_4_greatsword")); });
	// 副手（armL, y=+17）在远离相机的一侧，直接挂上去会被身体挡住。
	// 约定：副手物件用 −Y 偏移拉到相机这一侧（armL 枢轴 y=+17 → 物件中心 y≈-30，
	// 压在躯干近侧面 y=-11 和持刀手 y=-23.5 之前）。X 镜像不翻 Y，所以左右朝向都成立。
	const FVector CameraSide(0.0f, -47.0f, 0.0f);
	At(3.70f, [Rig, Hand, CameraSide]()
	{
		Rig->AttachSpec(TEXT("armL"), TEXT("weapon_bow"), Hand + FVector(16.0f, 0.0f, 0.0f) + CameraSide);
	});
	At(4.00f, [Shot]() { Shot(TEXT("Art_B2_5_bow")); });
	At(4.30f, [Rig, Forearm, CameraSide]()
	{
		Rig->AttachSpec(TEXT("armL"), TEXT("weapon_shield"),
			Forearm + FVector(18.0f, 0.0f, 0.0f) + CameraSide);
	});
	At(4.60f, [Shot]() { Shot(TEXT("Art_B2_6_shield")); });

	// 面朝左：验证 X 镜像后持刀手仍在近侧、挥砍方向没反
	At(4.90f, [Player, Rig]()
	{
		Player->Move->SetFacing(-1);
		Rig->SetMirrored(true);
	});
	At(5.20f, [Shot]() { Shot(TEXT("Art_B2_7_shield_left")); });
	// 盾会挡住前挥的手臂，换回大剑再拍挥砍
	At(5.30f, [Rig, Hand]() { Rig->AttachSpec(TEXT("armR"), TEXT("weapon_greatsword"), Hand); });
	At(5.50f, [W]() { W->QueueAttack(); });
	At(6.35f, [Shot]() { Shot(TEXT("Art_B2_8_left_windup")); });
	At(7.35f, [Shot]() { Shot(TEXT("Art_B2_9_left_active")); });
}

// ---------------------------------------------------------------- B4 敌人图鉴机位

void ARVGameMode::RunMenagerieShots()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	bCameraFollow = false;
	bHitStopEnabled = false;

	// 沙盒的平地段是 x -2200..400、顶面 z=0；三只并排站在中间，机位固定。
	// 焦点往 +X 偏 60uu：前摇时棍棒往身后甩、出手时石块朝 +X 飞，两边都要留出画面。
	const float BaseX = -900.0f;
	const float Spacing = 260.0f;
	CamFocus = FVector(BaseX + Spacing + 60.0f, 0.0f, 120.0f);
	if (PixelRig)
	{
		PixelRig->SetFocusPoint(CamFocus);
	}

	// 玩家挪到画面外（台阶之后），免得抢镜
	if (ARVPlayerChar* Player = Cast<ARVPlayerChar>(UGameplayStatics::GetPlayerPawn(this, 0)))
	{
		Player->bSimulatedInput = true;
		if (Player->Move)
		{
			Player->Move->SetSimulatedExternal(true);
			Player->Move->ResetState(FVector(3200.0f, 0.0f, 100.0f));
		}
	}

	// 顺序：冲锋 → 盾 → 投掷。投掷兵放最靠 +X 的位置，石块才飞进空地，
	// 而不是糊在盾兵脸上（同阵营不会挡，但画面上会叠在一起）。
	const ERVEnemyArchetype Order[3] = {
		ERVEnemyArchetype::Charger, ERVEnemyArchetype::Shield, ERVEnemyArchetype::Thrower
	};

	for (int32 i = 0; i < 3; ++i)
	{
		const FVector Location(BaseX + Spacing * static_cast<float>(i), 0.0f, 80.0f);
		const FTransform SpawnTM(FRotator::ZeroRotator, Location);
		ARVEnemy* Enemy = World->SpawnActorDeferred<ARVEnemy>(
			ARVEnemy::StaticClass(), SpawnTM, nullptr, nullptr,
			ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (!Enemy)
		{
			continue;
		}
		Enemy->SetArchetype(Order[i]);
		Enemy->SetHomeLocation(Location);
		Enemy->FinishSpawning(SpawnTM);

		// 冻结 AI：只让武器按真实时间走，姿态才稳定
		Enemy->SetSimulated(true);
		Enemy->SetFrozen(true);
		if (Enemy->GetMove())
		{
			Enemy->GetMove()->SetSimulatedExternal(true);
			Enemy->GetMove()->SetFacing(1);
		}
		if (Enemy->GetWeapon())
		{
			// 前摇拉长到 1s 好拍；判定窗口保持接近真实的 0.15s ——
			// 拉长的话出手那一帧手臂还举在身后，看着像没打出去。
			FRVAttackDef Slow = Enemy->GetArchetypeData().Attack;
			Slow.Windup = 1.0f;
			Slow.Active = 0.15f;
			Slow.Recovery = 1.0f;
			Slow.AdvanceSpeed = 0.0f;
			Slow.bNoMeleeHitbox = true;   // 图鉴只看姿态，不打东西
			TArray<FRVAttackDef> Defs;
			Defs.Add(Slow);
			Enemy->GetWeapon()->SetAttackDefs(Defs);
			Enemy->GetWeapon()->SetSimulatedExternal(false);
		}

		MenagerieEnemies.Add(Enemy);

		UE_LOG(LogRV, Display, TEXT("[RV] menagerie %d: %s spec=%s boxes=%d attached=%d"),
			i, Enemy->GetArchetypeData().DisplayName, Enemy->GetArchetypeData().BodySpec,
			Enemy->ArtRig ? Enemy->ArtRig->GetBoxCount() : -1,
			Enemy->ArtRig ? Enemy->ArtRig->GetAttachedBoxCount() : -1);
	}

	auto At = [this](float Delay, TFunction<void()> Fn)
	{
		FTimerHandle Handle;
		GetWorldTimerManager().SetTimer(
			Handle, FTimerDelegate::CreateWeakLambda(this, [Fn]() { Fn(); }), Delay, false);
	};
	auto Shot = [this](const TCHAR* Name)
	{
		// 姿态用方向向量说话：读 GetRelativeRotation().Pitch 会被 UE 的归一化骗
		for (const ARVEnemy* E : MenagerieEnemies)
		{
			if (!E || !E->ArtRig)
			{
				continue;
			}
			FVector ArmDir = FVector::ZeroVector;
			if (const USceneComponent* Arm = E->ArtRig->GetPart(TEXT("armR")))
			{
				ArmDir = Arm->GetComponentTransform().TransformVectorNoScale(FVector(0.0f, 0.0f, -1.0f));
			}
			UE_LOG(LogRV, Display,
				TEXT("[RV] menagerie shot %s: %s phase=%d t=%.3f armDir=(%.2f,%.2f)"),
				Name, E->GetArchetypeData().DisplayName,
				E->GetWeapon() ? static_cast<int32>(E->GetWeapon()->GetPhase()) : -1,
				E->GetWeapon() ? E->GetWeapon()->GetPhaseTime() : 0.0f,
				ArmDir.X, ArmDir.Z);
		}
		UE_LOG(LogRV, Display, TEXT("[RV] menagerie shot %s at frame %d"), Name, FrameCount);
		RequestShot(Name);
	};

	At(0.30f, [Shot]() { Shot(TEXT("Art_B4_1_lineup")); });      // 待机并排（游戏内真实比例 4uu/px）
	At(0.45f, [this]()
	{
		// 换 2uu/px 的评审机位：4uu/px 下三只已经一眼能分清，细节（挂件/前摇姿态）要放大看
		if (PixelRig)
		{
			PixelRig->UUPerPixel = 2.0f;
			PixelRig->SetupRig();
			PixelRig->SetFocusPoint(CamFocus);
			PixelRig->SnapToFocus();
		}
		for (ARVEnemy* E : MenagerieEnemies)
		{
			if (E && E->GetWeapon())
			{
				E->GetWeapon()->QueueAttack();
			}
		}
	});

	// 前摇/出手两张按 phase 抓，不靠固定延时：新建 RT 那一帧会卡 0.1s 左右，
	// 固定延时拍出来的永远是「刚进判定窗口」的姿态，手臂还举在身后。
	GetWorldTimerManager().SetTimer(MenageriePhaseTimer,
		FTimerDelegate::CreateWeakLambda(this, [this, Shot]()
		{
			bool bAllWindup = MenagerieEnemies.Num() > 0;
			bool bAllActive = MenagerieEnemies.Num() > 0;
			for (const ARVEnemy* E : MenagerieEnemies)
			{
				const URVWeaponComponent* W = E ? E->GetWeapon() : nullptr;
				if (!W)
				{
					bAllWindup = false;
					bAllActive = false;
					continue;
				}
				if (W->GetPhase() != ERVWeaponPhase::Windup || W->GetPhaseTime() < 0.85f)
				{
					bAllWindup = false;
				}
				if (W->GetPhase() != ERVWeaponPhase::Active || W->GetPhaseTime() < 0.11f)
				{
					bAllActive = false;
				}
			}

			if (!bMenagerieWindupShot && bAllWindup)
			{
				bMenagerieWindupShot = true;
				Shot(TEXT("Art_B4_2_windup"));      // 前摇末：抬手 + 身体发亮
			}
			if (!bMenagerieActiveShot && bAllActive)
			{
				bMenagerieActiveShot = true;
				Shot(TEXT("Art_B4_3_active"));      // 判定窗口末：手臂劈到身前，石块刚出手
				GetWorldTimerManager().ClearTimer(MenageriePhaseTimer);
			}
		}), 0.016f, true);

	// 兜底：万一 phase 一直没对上（比如武器被重置），到点也把图拍了
	At(2.60f, [this, Shot]()
	{
		GetWorldTimerManager().ClearTimer(MenageriePhaseTimer);
		if (!bMenagerieWindupShot)
		{
			bMenagerieWindupShot = true;
			Shot(TEXT("Art_B4_2_windup"));
		}
		if (!bMenagerieActiveShot)
		{
			bMenagerieActiveShot = true;
			Shot(TEXT("Art_B4_3_active"));
		}
	});
}

// ---------------------------------------------------------------- B6 特效机位

void ARVGameMode::RunFxShot()
{
	UWorld* World = GetWorld();
	if (!World || !FxPool)
	{
		return;
	}

	bCameraFollow = false;
	bHitStopEnabled = false;

	ARVPlayerChar* Player = Cast<ARVPlayerChar>(UGameplayStatics::GetPlayerPawn(this, 0));
	if (!Player || !Player->Move)
	{
		return;
	}

	// 沙盒平地段顶面 z=0：胶囊中心要抬到半高（100），特效按脚底 z=0 摆
	const FVector Stand(-900.0f, 0.0f, 100.0f);
	const FVector Feet(Stand.X, 0.0f, 0.0f);

	Player->bSimulatedInput = true;
	Player->Move->SetSimulatedExternal(true);
	Player->Move->SetFacing(1);
	Player->Move->ResetState(Stand);

	CamFocus = FVector(Stand.X - 110.0f, 0.0f, 120.0f);
	if (PixelRig)
	{
		PixelRig->SetFocusPoint(CamFocus);
		PixelRig->SnapToFocus();
	}

	FxPool->ClearAll();

	// 落地尘土：先生成再推进 0.10s，让它从脚底张开（不推进会全叠在一个点上）
	RVFx::Dust(World, Feet, 6, 1.1f);
	FxPool->StepFx(0.10f);

	// 翻滚三帧残影：向 -X 拖出 70/140/210uu（间距大于剪影宽度，三帧才分得开）
	for (int32 i = 0; i < 3; ++i)
	{
		RVFx::Ghost(World, Feet - FVector(70.0f * static_cast<float>(i + 1), 0.0f, 0.0f), 1);
	}

	// 冻结：残影寿命只有 0.16s，不冻结根本等不到截图
	bFxPaused = true;

	UE_LOG(LogRV, Display, TEXT("[RV] fx shot: live=%d (3 ghosts x 2 boxes + 6 dust)"),
		FxPool->GetLiveCount());
}
