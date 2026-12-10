#include "Level/RVShop.h"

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

/** 一件商品：id（提示文字）/ 价格 / 主题色。 */
struct FRVShopItem
{
	const TCHAR* Name;
	int32 Cost;
	FLinearColor Color;
};

namespace
{
	// 从便宜到贵，功能互不重复：救急 / 变强 / 变快。
	const FRVShopItem ShopItems[] =
	{
		{ TEXT("FULL HEAL"), 15, FLinearColor(0.680f, 0.060f, 0.055f) },   // 红：治疗
		{ TEXT("MAX HP +15"), 25, FLinearColor(1.000f, 0.560f, 0.130f) },  // 金：上限
		{ TEXT("SPEED +15%"), 20, FLinearColor(0.080f, 0.640f, 0.550f) },  // 青：移速
	};
	constexpr int32 ShopItemCount = 3;

	const FLinearColor ShopStone(0.055f, 0.058f, 0.070f);    // sRGB ≈ (66,68,75)
	const FLinearColor ShopTray(0.098f, 0.104f, 0.120f);     // sRGB ≈ (90,94,104)
	const FLinearColor ShopSold(0.030f, 0.032f, 0.038f);     // 已售：压到几乎只剩轮廓
	const FLinearColor ShopHalo(1.000f, 0.520f, 0.120f);

	// 三个货位的横向中心，**单位是 uu**。MakePart 的 Scale 是"×100uu 立方体"的倍率，
	// 但 Offset 是裸 uu —— 这里曾经误写成 {-0.42, 0, 0.42}（= 不到半 uu），
	// 三个商品一直叠在同一个点上，无论怎么放大商品块都只看得见一个。
	const float ShopSlotX[3] = { -60.0f, 0.0f, 60.0f };
}

ARVShop::ARVShop()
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

	// 台子比解锁台宽（三格要摆得开），高度一致 —— 一排交互物件在同一视觉高度上。
	// 尺寸全部取 4uu 的整数倍（=1 内部像素），否则 480x270 下货位边缘会落在半像素上发糊。
	// 168uu = 42px 宽：三个货位间距 60uu(15px)、商品 36uu(9px)，中间还剩 6px 空隙。
	// 底座做到 68uu 高、顶上和 Top 咬合：之前 34uu 高，台面与底座之间空着 27uu(7px)，
	// 截图里就是一个"悬空的柜台"浮在墩子上。
	Base = MakePart(TEXT("Base"), FVector(1.68f, 0.36f, 0.68f), FVector(0.0f, 0.0f, 34.0f));
	Top = MakePart(TEXT("Top"), FVector(1.76f, 0.38f, 0.10f), FVector(0.0f, 0.0f, 66.0f));

	for (int32 i = 0; i < 3; ++i)
	{
		// 托盘是"货位"的底，商品是立在托盘上的小块：两者颜色分开，卖掉后托盘仍在（空货架）
		Tray[i] = MakePart(*FString::Printf(TEXT("Tray%d"), i), FVector(0.48f, 0.24f, 0.08f),
			FVector(ShopSlotX[i], -6.0f, 78.0f));
		// 商品块 36x52uu（= 9x13 内部像素）：低于 24uu(6px) 的独立色块在 480x270 下会被光晕吞掉，
		// 之前 34x48uu 摆三格看着还行，实际只剩一团暖色 —— 加宽台面后每块才真正分开。
		Goods[i] = MakePart(*FString::Printf(TEXT("Goods%d"), i), FVector(0.36f, 0.10f, 0.52f),
			FVector(ShopSlotX[i], -8.0f, 106.0f));
	}

	// 一盏商贩的灯：亮着 = 还有货。全卖光就灭。
	// 只做"台面上方一层薄光"：1.44x0.92 配 0.55 强度时，加色光晕比商品本身还亮，
	// 三块商品被烤成一团褐色雾，颜色全丢了。
	Halo = MakePart(TEXT("Halo"), FVector(1.24f, 0.02f, 0.70f), FVector(0.0f, 8.0f, 96.0f));
}

void ARVShop::BeginPlay()
{
	Super::BeginPlay();

	if (UMaterialInstanceDynamic* StoneMID = RVArtMaterial::MakeShaded(this, ShopStone))
	{
		Base->SetMaterial(0, StoneMID);
		Top->SetMaterial(0, StoneMID);
	}
	if (UMaterialInstanceDynamic* TrayMID = RVArtMaterial::MakeShaded(this, ShopTray))
	{
		for (int32 i = 0; i < 3; ++i)
		{
			Tray[i]->SetMaterial(0, TrayMID);
		}
	}

	// 商品是发光件：平涂，不加高光带（否则三块彩色方块会被顶边漂白，撞成一个调子）。
	for (int32 i = 0; i < ShopItemCount; ++i)
	{
		GoodsMID[i] = RVArtMaterial::MakeFlat(this, ShopItems[i].Color);
		if (GoodsMID[i])
		{
			Goods[i]->SetMaterial(0, GoodsMID[i]);
		}
	}

	HaloMID = RVArtMaterial::MakeGlow(this, ShopHalo, 0.34f);
	if (HaloMID)
	{
		Halo->SetMaterial(0, HaloMID);
	}

	RefreshVisual();
}

const FRVShopItem* ARVShop::GetItem(int32 Index) const
{
	if (Index < 0 || Index >= ShopItemCount)
	{
		return nullptr;
	}
	return &ShopItems[Index];
}

int32 ARVShop::GetUnsoldCount() const
{
	int32 Count = 0;
	for (int32 i = 0; i < ShopItemCount; ++i)
	{
		if (!bSold[i])
		{
			++Count;
		}
	}
	return Count;
}

int32 ARVShop::GetSoldCount() const
{
	return ShopItemCount - GetUnsoldCount();
}

void ARVShop::RefreshVisual()
{
	const int32 Unsold = GetUnsoldCount();
	for (int32 i = 0; i < ShopItemCount; ++i)
	{
		if (GoodsMID[i])
		{
			GoodsMID[i]->SetVectorParameterValue(TEXT("Tint"), bSold[i] ? ShopSold : ShopItems[i].Color);
		}
		// 卖掉的货位：商品块压成一片躺回托盘上（不压回去的话，缩小的块会悬在半空，
		// 看着像"浮着一块砖"而不是"这个货位空了"）。托盘本身留着，一眼数得出还剩几格。
		Goods[i]->SetRelativeScale3D(bSold[i] ? FVector(0.36f, 0.10f, 0.04f) : FVector(0.36f, 0.10f, 0.52f));
		Goods[i]->SetRelativeLocation(FVector(ShopSlotX[i], -8.0f, bSold[i] ? 84.0f : 106.0f));
	}
	if (Halo)
	{
		// 全卖光就熄灯。
		Halo->SetVisibility(Unsold > 0);
	}
}

bool ARVShop::IsPlayerInRange(const ARVPlayerChar* Player) const
{
	if (!Player)
	{
		return false;
	}
	return FVector::Dist2D(GetActorLocation(), Player->GetActorLocation()) <= InteractRadius;
}

FString ARVShop::GetPrompt(const URVProgression* Progression, FLinearColor& OutColor) const
{
	// 左起第一个没卖掉的
	int32 Index = -1;
	for (int32 i = 0; i < ShopItemCount; ++i)
	{
		if (!bSold[i])
		{
			Index = i;
			break;
		}
	}
	if (Index < 0)
	{
		return FString();   // 空货架，不提示
	}

	const FRVShopItem* Item = GetItem(Index);
	const int32 Have = Progression ? Progression->GetRunCells() : 0;
	OutColor = (Have >= Item->Cost) ? FLinearColor(1.0f, 0.86f, 0.50f) : FLinearColor(0.62f, 0.30f, 0.30f);
	return FString::Printf(TEXT("%s  %d"), Item->Name, Item->Cost);
}

bool ARVShop::Interact(URVProgression* Progression, ARVPlayerChar* Player)
{
	for (int32 i = 0; i < ShopItemCount; ++i)
	{
		if (!bSold[i])
		{
			return BuyIndex(i, Progression, Player);
		}
	}
	return false;
}

bool ARVShop::BuyIndex(int32 Index, URVProgression* Progression, ARVPlayerChar* Player)
{
	const FRVShopItem* Item = GetItem(Index);
	if (!Item || !Progression || bSold[Index] || !Player)
	{
		return false;
	}
	if (!Progression->SpendRunCells(Item->Cost))
	{
		return false;
	}

	bSold[Index] = true;
	RefreshVisual();

	// 三件都是"立刻有感"的效果，不做需要再点一次的道具栏。
	switch (Index)
	{
	case 0:
		Player->ResetHealth();
		break;
	case 1:
		Player->AddMaxHealth(15.0f);
		break;
	case 2:
		if (Player->Move)
		{
			Player->Move->SpeedScale *= 1.15f;
		}
		break;
	default:
		break;
	}

	if (UWorld* World = GetWorld())
	{
		if (ARVGameMode* GM = Cast<ARVGameMode>(World->GetAuthGameMode()))
		{
			GM->AddDamageNumber(GetActorLocation() + FVector(0.0f, 0.0f, 128.0f),
				static_cast<float>(Item->Cost), false, false);
		}
	}

	UE_LOG(LogRV, Display, TEXT("[RV] shop bought %s cost=%d run=%d"),
		Item->Name, Item->Cost, Progression->GetRunCells());
	return true;
}

void ARVShop::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	AnimTime += DeltaSeconds;

	// 商贩的灯轻微呼吸：不是"提示可交互"，只是让这摊东西看着是活的。
	if (HaloMID && Halo->IsVisible())
	{
		HaloMID->SetScalarParameterValue(TEXT("Gain"), 0.50f + 0.10f * FMath::Sin(AnimTime * 2.2f));
	}
}
