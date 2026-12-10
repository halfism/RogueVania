#include "Level/RVChest.h"

#include "Art/RVArtMaterial.h"
#include "Core/RVGameMode.h"
#include "Core/RVPlayerChar.h"
#include "Save/RVProgression.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "RogueVania.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	// 木头得压着背景又不至于糊成黑的：sRGB (78,56,42) 在暗调地牢里还能读出"这是个木箱"。
	const FLinearColor ChestWood(0.075f, 0.041f, 0.023f);
	const FLinearColor ChestIron(0.187f, 0.200f, 0.259f);    // sRGB ≈ (120,124,140)
	const FLinearColor ChestCore(1.000f, 0.620f, 0.160f);    // 箱内金光
	const FLinearColor ChestHalo(1.000f, 0.560f, 0.130f);
	const FLinearColor SealColor(0.450f, 0.060f, 0.070f);    // 暗红封印
}

ARVChest::ARVChest()
{
	PrimaryActorTick.bCanEverTick = true;

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	UStaticMesh* Cube = CubeFinder.Succeeded() ? CubeFinder.Object : nullptr;

	auto MakePart = [&](const TCHAR* Name, const FVector& Scale, const FVector& Offset)
	{
		UStaticMeshComponent* Comp = CreateDefaultSubobject<UStaticMeshComponent>(Name);
		Comp->SetupAttachment(Root);
		Comp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Comp->SetCollisionProfileName(TEXT("NoCollision"));
		Comp->SetCastShadow(false);
		Comp->SetCanEverAffectNavigation(false);
		Comp->SetMobility(EComponentMobility::Movable);
		Comp->SetRelativeScale3D(Scale);
		Comp->SetRelativeLocation(Offset);
		if (Cube)
		{
			Comp->SetStaticMesh(Cube);
		}
		return Comp;
	};

	// 尺度：玩家 200uu，箱子 116×70uu。做齐腰高（矮于玩家一大截）——
	// 宝箱是"可以踢一脚的物件"，不是纪念碑；做大了会跟解锁台抢同一档视觉重量。
	Body = MakePart(TEXT("Body"), FVector(1.16f, 0.34f, 0.42f), FVector(0.0f, 0.0f, 21.0f));
	Lid = MakePart(TEXT("Lid"), FVector(1.22f, 0.36f, 0.18f), FVector(0.0f, 0.0f, 51.0f));
	// 一条横腰带压在箱体中上部：铁件的存在感靠"横向贯通"，不靠数量。
	Band = MakePart(TEXT("Band"), FVector(1.20f, 0.38f, 0.12f), FVector(0.0f, 0.0f, 30.0f));
	// 内芯贴在箱体前脸（−Y 是相机这一侧），关门时被盖子挡住
	// 内芯贴在箱体前脸（−Y 是相机这一侧），关门时被盖子挡住。
	// 只做 52uu 宽：跟箱口一样宽（84uu）时，从里面摊出来的 5 颗细胞正好压在金板上，
	// 颗粒和金板糊成一条金色横杠，"开出几颗"完全看不出来。
	Core = MakePart(TEXT("Core"), FVector(0.52f, 0.04f, 0.16f), FVector(0.0f, -15.0f, 43.0f));
	Halo = MakePart(TEXT("Halo"), FVector(0.92f, 0.02f, 0.92f), FVector(0.0f, 6.0f, 54.0f));
	SealH = MakePart(TEXT("SealH"), FVector(1.18f, 0.32f, 0.08f), FVector(0.0f, -14.0f, 36.0f));
	SealV = MakePart(TEXT("SealV"), FVector(0.12f, 0.32f, 0.62f), FVector(0.0f, -14.0f, 36.0f));
}

void ARVChest::BeginPlay()
{
	Super::BeginPlay();

	BodyMID = RVArtMaterial::MakeShaded(this, ChestWood);
	if (BodyMID)
	{
		Body->SetMaterial(0, BodyMID);
		Lid->SetMaterial(0, BodyMID);
	}
	if (UMaterialInstanceDynamic* IronMID = RVArtMaterial::MakeShaded(this, ChestIron))
	{
		Band->SetMaterial(0, IronMID);
	}

	// 发光件一律平涂：走 shaded 会被顶边高光带冲成一块发白的砖（B5 的教训）。
	CoreMID = RVArtMaterial::MakeFlat(this, ChestCore);
	if (CoreMID)
	{
		Core->SetMaterial(0, CoreMID);
	}
	HaloMID = RVArtMaterial::MakeGlow(this, ChestHalo, 0.75f);
	if (HaloMID)
	{
		Halo->SetMaterial(0, HaloMID);
	}
	if (UMaterialInstanceDynamic* SealMID = RVArtMaterial::MakeFlat(this, SealColor))
	{
		SealH->SetMaterial(0, SealMID);
		SealV->SetMaterial(0, SealMID);
	}

	RefreshVisual();
}

void ARVChest::InitChest(int32 InCells, int32 InLockCost)
{
	Cells = FMath::Max(1, InCells);
	LockCost = FMath::Max(0, InLockCost);
	bUnlocked = (LockCost == 0);
	RefreshVisual();
}

void ARVChest::RefreshVisual()
{
	const bool bLocked = IsLocked();

	// 关门时内芯藏起来：不藏的话，一颗金色方块会从盖缝里漏出来，看起来箱子是坏的。
	Core->SetVisibility(bOpened);
	Halo->SetVisibility(bOpened);
	SealH->SetVisibility(bLocked);
	SealV->SetVisibility(bLocked);

	if (BodyMID)
	{
		// 锁着的箱子压一档亮度 + 偏冷，扫一眼就知道"这个要花钱"。
		BodyMID->SetVectorParameterValue(TEXT("Tint"),
			bLocked ? FLinearColor(0.045f, 0.030f, 0.030f) : ChestWood);
	}
}

bool ARVChest::IsPlayerInRange(const ARVPlayerChar* Player) const
{
	if (!Player)
	{
		return false;
	}
	return FVector::Dist2D(GetActorLocation(), Player->GetActorLocation()) <= InteractRadius;
}

FString ARVChest::GetPrompt(const URVProgression* Progression, FLinearColor& OutColor) const
{
	if (bOpened)
	{
		return FString();
	}
	if (IsLocked())
	{
		const int32 Have = Progression ? Progression->GetRunCells() : 0;
		OutColor = (Have >= LockCost) ? FLinearColor(1.0f, 0.72f, 0.28f) : FLinearColor(0.62f, 0.30f, 0.30f);
		return FString::Printf(TEXT("UNSEAL  %d"), LockCost);
	}
	OutColor = FLinearColor(1.0f, 0.86f, 0.50f);
	return TEXT("OPEN");
}

bool ARVChest::Interact(URVProgression* Progression, ARVPlayerChar* Player)
{
	if (!Progression || bOpened)
	{
		return false;
	}

	if (IsLocked())
	{
		// 花的是本轮细胞：买完就得活着把它带出去，这个箱子的收益才成立。
		if (!Progression->SpendRunCells(LockCost))
		{
			return false;
		}
		bUnlocked = true;
		RefreshVisual();

		if (UWorld* World = GetWorld())
		{
			if (ARVGameMode* GM = Cast<ARVGameMode>(World->GetAuthGameMode()))
			{
				GM->AddDamageNumber(GetActorLocation() + FVector(0.0f, 0.0f, 96.0f),
					static_cast<float>(LockCost), false, false);
			}
		}
		UE_LOG(LogRV, Display, TEXT("[RV] chest unsealed cost=%d"), LockCost);
		return true;
	}

	Open();
	return true;
}

void ARVChest::Open()
{
	if (bOpened)
	{
		return;
	}
	bOpened = true;
	RefreshVisual();

	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	ARVGameMode* GM = Cast<ARVGameMode>(World->GetAuthGameMode());
	if (!GM)
	{
		return;
	}

	// 从箱口往上撒：横向摊开，多颗才不会叠成一个。重力由 ARVPickup 自己处理。
	// 起点抬到 70uu（高过盖子掀开后的 79uu 上沿附近）：从 62uu 出膛时，
	// 颗粒的第一帧就压在箱沿上，读不出"从箱子里弹出来"。
	const FVector Mouth = GetActorLocation() + FVector(0.0f, 0.0f, 70.0f);
	for (int32 i = 0; i < Cells; ++i)
	{
		const float Off = (static_cast<float>(i) - (static_cast<float>(Cells) - 1.0f) * 0.5f) * 34.0f;
		GM->SpawnPickup(Mouth + FVector(Off, 0.0f, 0.0f), 1);
	}
	GM->AddDamageNumber(GetActorLocation() + FVector(0.0f, 0.0f, 118.0f),
		static_cast<float>(Cells), false, true);

	UE_LOG(LogRV, Display, TEXT("[RV] chest opened cells=%d locked=%d"), Cells, LockCost > 0 ? 1 : 0);
}

void ARVChest::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	AnimTime += DeltaSeconds;

	// 开盖 0.25s：盖子抬高 26uu 并后移 10uu，内芯露出 —— 这就是"开箱"的全部表演。
	// 位置吸附 2uu 网格，抬盖的每一帧都落在像素上（4uu 太粗，会看出跳格）。
	if (bOpened && OpenAlpha < 1.0f)
	{
		OpenAlpha = FMath::Min(1.0f, OpenAlpha + DeltaSeconds * 4.0f);
	}
	const float LidZ = FMath::RoundToFloat((51.0f + 28.0f * OpenAlpha) / 2.0f) * 2.0f;
	const float LidY = FMath::RoundToFloat((12.0f * OpenAlpha) / 2.0f) * 2.0f;
	Lid->SetRelativeLocation(FVector(0.0f, LidY, LidZ));

	// 光晕呼吸：开着的箱子要一直"在发光"，玩家从远处也能看见"这里有好东西"。
	if (bOpened && HaloMID)
	{
		const float Pulse = 0.72f + 0.18f * FMath::Sin(AnimTime * 3.0f);
		HaloMID->SetScalarParameterValue(TEXT("Gain"), Pulse);
	}
}
