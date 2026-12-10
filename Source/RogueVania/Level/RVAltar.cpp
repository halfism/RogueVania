#include "Level/RVAltar.h"

#include "Art/RVArtMaterial.h"
#include "Core/RVGameMode.h"
#include "Core/RVMovementComponent.h"
#include "Core/RVPlayerChar.h"
#include "Save/RVProgression.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "RogueVania.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	// 暗的时候要"看得出是石头不是黑洞"，亮的时候要"一眼知道买到了"。
	// 未解锁的晶石压得太暗会和背景糊成一片（第一版 sRGB 52/62/70 就是这样），
	// 所以给它一点冷蓝，保住剪影。
	const FLinearColor AltarStoneColor(0.055f, 0.058f, 0.070f);   // sRGB ≈ (66, 68, 75)
	const FLinearColor CrystalLocked(0.070f, 0.095f, 0.130f);     // sRGB ≈ (74, 86, 102)
	const FLinearColor CrystalOwned(1.000f, 0.640f, 0.180f);      // sRGB ≈ (255, 211, 118)
	const FLinearColor AltarHaloColor(1.000f, 0.560f, 0.130f);
}

ARVAltar::ARVAltar()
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

	// 尺度参考：玩家高 200uu。台子做 96uu 宽、总高 120uu，站在旁边刚好到腰
	// （做成齐胸高会跟玩家剪影抢注意力，做成齐脚踝又看不出是个可以交互的东西）。
	Base = MakePart(TEXT("Base"), FVector(0.96f, 0.34f, 0.20f), FVector(0.0f, 0.0f, 10.0f));
	Pillar = MakePart(TEXT("Pillar"), FVector(0.34f, 0.24f, 0.42f), FVector(0.0f, 0.0f, 41.0f));
	Crystal = MakePart(TEXT("Crystal"), FVector(0.34f, 0.20f, 0.40f), FVector(0.0f, -6.0f, 100.0f));
	// 光晕别做大：90uu 的一团会整颗晶石糊成一个黄球，"已解锁"就只剩一团光看不出是宝石
	Halo = MakePart(TEXT("Halo"), FVector(0.62f, 0.02f, 0.62f), FVector(0.0f, 4.0f, 100.0f));
}

void ARVAltar::BeginPlay()
{
	Super::BeginPlay();

	if (UMaterialInstanceDynamic* MID = RVArtMaterial::MakeShaded(this, AltarStoneColor))
	{
		Base->SetMaterial(0, MID);
		Pillar->SetMaterial(0, MID);
	}
	// 晶石是发光件 —— 必须走平涂，带高光带会变成一块发白的砖（B5 的教训）。
	CrystalMID = RVArtMaterial::MakeFlat(this, CrystalLocked);
	if (CrystalMID)
	{
		Crystal->SetMaterial(0, CrystalMID);
	}
	if (UMaterialInstanceDynamic* MID = RVArtMaterial::MakeGlow(this, AltarHaloColor, 0.55f))
	{
		Halo->SetMaterial(0, MID);
	}

	RefreshVisual();
}

void ARVAltar::InitUnlock(FName InUnlockId)
{
	UnlockId = InUnlockId;
	RefreshVisual();
}

int32 ARVAltar::GetCost() const
{
	return RVUnlock::GetCost(UnlockId);
}

FString ARVAltar::GetLabel() const
{
	return RVUnlock::GetLabel(UnlockId);
}

bool ARVAltar::IsUnlocked() const
{
	// 没绑 id 的台子永远算"未解锁"（拿不到存档就当没买）
	if (UnlockId.IsNone())
	{
		return false;
	}
	if (UWorld* World = GetWorld())
	{
		if (ARVGameMode* GM = Cast<ARVGameMode>(World->GetAuthGameMode()))
		{
			if (const URVProgression* Prog = GM->GetProgression())
			{
				return Prog->IsUnlocked(UnlockId);
			}
		}
	}
	return false;
}

void ARVAltar::RefreshVisual()
{
	const bool bOwned = IsUnlocked();

	if (CrystalMID)
	{
		CrystalMID->SetVectorParameterValue(TEXT("Tint"), bOwned ? CrystalOwned : CrystalLocked);
	}
	if (Halo)
	{
		Halo->SetVisibility(bOwned);
	}
}

bool ARVAltar::IsPlayerInRange(const ARVPlayerChar* Player) const
{
	if (!Player)
	{
		return false;
	}
	return FVector::Dist2D(GetActorLocation(), Player->GetActorLocation()) <= InteractRadius;
}

bool ARVAltar::Interact(URVProgression* Progression, ARVPlayerChar* Player)
{
	if (!Progression || UnlockId.IsNone())
	{
		return false;
	}

	const bool bBought = Progression->TryUnlock(UnlockId);
	if (!bBought)
	{
		return false;
	}

	RefreshVisual();

	// 效果立刻生效 —— "买了就有感觉"是元循环唯一的正反馈，不能等到下一局。
	if (UnlockId == RVUnlock::DoubleJump() && Player && Player->Move)
	{
		Player->Move->SetAirJumpEnabled(true);
	}
	else if (UnlockId == RVUnlock::MaxHealth() && Player)
	{
		Player->AddMaxHealth(25.0f);
	}

	if (UWorld* World = GetWorld())
	{
		if (ARVGameMode* GM = Cast<ARVGameMode>(World->GetAuthGameMode()))
		{
			GM->AddDamageNumber(GetActorLocation() + FVector(0.0f, 0.0f, 140.0f), 1.0f, false, true);
		}
	}

	UE_LOG(LogRV, Display, TEXT("[RV] altar purchased %s"), *UnlockId.ToString());
	return true;
}

void ARVAltar::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	AnimTime += DeltaSeconds;

	// 晶石浮动：已解锁时幅度更大更快，一眼能区分"这格已经买过了"。
	// 位置吸附到 4uu 网格，浮动的每一帧都落在像素上。
	const float Amp = IsUnlocked() ? 7.0f : 3.0f;
	const float Rate = IsUnlocked() ? 3.4f : 1.6f;
	const float OffsetZ = Amp * FMath::Sin(AnimTime * Rate);
	const float Snapped = FMath::RoundToFloat((100.0f + OffsetZ) / 4.0f) * 4.0f;
	Crystal->SetRelativeLocation(FVector(0.0f, -6.0f, Snapped));
	Halo->SetRelativeLocation(FVector(0.0f, 4.0f, Snapped));
}
