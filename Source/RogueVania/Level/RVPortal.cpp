#include "Level/RVPortal.h"

#include "Art/RVArtMaterial.h"
#include "Core/RVPlayerChar.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "RogueVania.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	const FLinearColor PortalFrame(0.140f, 0.145f, 0.180f);    // sRGB ≈ (105,108,120) 石框
	const FLinearColor SwirlOuterColor(0.180f, 0.045f, 0.720f); // 紫
	const FLinearColor SwirlMidColor(0.030f, 0.420f, 0.820f);   // 青
	const FLinearColor SwirlInnerColor(1.000f, 0.980f, 0.960f); // 近白
	const FLinearColor PortalHaloColor(0.420f, 0.220f, 1.000f);
}

ARVPortal::ARVPortal()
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

	// 门洞 152×184uu（玩家 200uu 高、28uu 半径）：够宽够高，玩家从中间穿过不会擦到框。
	// 注意 Offset 的单位是**裸 uu**（不是 Scale 那种"×100"倍率）：这里曾写成 ±0.84，
	// 两根门柱实际落到了 ±0.84uu —— 叠在门正中，截图里就是一根灰色竖梁横在门面上。
	FrameL = MakePart(TEXT("FrameL"), FVector(0.16f, 0.30f, 2.00f), FVector(-84.0f, 0.0f, 100.0f));
	FrameR = MakePart(TEXT("FrameR"), FVector(0.16f, 0.30f, 2.00f), FVector(84.0f, 0.0f, 100.0f));
	FrameTop = MakePart(TEXT("FrameTop"), FVector(1.84f, 0.30f, 0.16f), FVector(0.0f, 0.0f, 208.0f));
	FrameBase = MakePart(TEXT("FrameBase"), FVector(1.84f, 0.34f, 0.12f), FVector(0.0f, 0.0f, 12.0f));

	// 三层漩涡贴在门框后半（+Y），这样玩家走过去时是"穿进光里"而不是"光在前面挡住他"。
	// 注意层次：平涂材质是不透明的，Y 越小越靠近相机 —— 外层必须最远，
	// 否则最外那层紫会把里面的青/白整块盖掉（第一版截图就只剩一块紫板）。
	SwirlOuter = MakePart(TEXT("SwirlOuter"), FVector(1.36f, 0.02f, 1.80f), FVector(0.0f, 12.0f, 100.0f));
	SwirlMid = MakePart(TEXT("SwirlMid"), FVector(1.10f, 0.02f, 1.52f), FVector(0.0f, 10.0f, 100.0f));
	// 芯做成一窄条竖直光缝（26uu = 6px），不做整块白板：15px 宽的白矩形在门洞里
	// 就是一块"发亮的屏幕"，整扇门立刻变成显示器/电梯（第一版验收图就是这个观感）。
	SwirlInner = MakePart(TEXT("SwirlInner"), FVector(0.26f, 0.02f, 1.24f), FVector(0.0f, 8.0f, 100.0f));
	Halo = MakePart(TEXT("Halo"), FVector(1.90f, 0.02f, 1.60f), FVector(0.0f, 14.0f, 100.0f));
}

void ARVPortal::BeginPlay()
{
	Super::BeginPlay();

	if (UMaterialInstanceDynamic* FrameMID = RVArtMaterial::MakeShaded(this, PortalFrame))
	{
		FrameL->SetMaterial(0, FrameMID);
		FrameR->SetMaterial(0, FrameMID);
		FrameTop->SetMaterial(0, FrameMID);
		FrameBase->SetMaterial(0, FrameMID);
	}

	SwirlMIDs[0] = RVArtMaterial::MakeFlat(this, SwirlOuterColor);
	SwirlMIDs[1] = RVArtMaterial::MakeFlat(this, SwirlMidColor);
	SwirlMIDs[2] = RVArtMaterial::MakeFlat(this, SwirlInnerColor);
	SwirlOuter->SetMaterial(0, SwirlMIDs[0]);
	SwirlMid->SetMaterial(0, SwirlMIDs[1]);
	SwirlInner->SetMaterial(0, SwirlMIDs[2]);

	// 光晕单独一层：加色的紫雾，让门在暗背景里有一圈扩散的光，
	// 不加的话三层矩形边缘太硬，像贴了一张彩色贴纸。
	if (UMaterialInstanceDynamic* HaloMID = RVArtMaterial::MakeGlow(this, PortalHaloColor, 0.65f))
	{
		Halo->SetMaterial(0, HaloMID);
	}
}

bool ARVPortal::IsPlayerInside(const ARVPlayerChar* Player) const
{
	if (!Player || !bActive)
	{
		return false;
	}
	return FVector::Dist2D(GetActorLocation(), Player->GetActorLocation()) <= TriggerRadius;
}

void ARVPortal::SetActive(bool bInActive)
{
	bActive = bInActive;
	for (int32 i = 0; i < 3; ++i)
	{
		if (SwirlMIDs[i])
		{
			SwirlMIDs[i]->SetVectorParameterValue(TEXT("Tint"),
				i == 0 ? SwirlOuterColor : (i == 1 ? SwirlMidColor : SwirlInnerColor));
		}
	}
}

void ARVPortal::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	AnimTime += DeltaSeconds;

	// 奇偶层反向缩放 = 漩涡。幅度只有 6%，但两层相向而动就能读出"在转"；
	// 做成整块旋转在正交侧视里看不出（只看得到 −Y 面）。
	const float Pulse = FMath::Sin(AnimTime * 1.6f);
	const float Sizes[3][2] = {
		{ 1.36f, 1.80f },
		{ 1.10f, 1.52f },
		{ 0.26f, 1.24f },
	};
	for (int32 i = 0; i < 3; ++i)
	{
		const float Sign = (i % 2 == 0) ? 1.0f : -1.0f;
		const float S = 1.0f + 0.06f * Pulse * Sign;
		// 吸附 2uu：缩放系数乘在 100uu 基准上，不吸附会看到边缘抖动
		const float X = FMath::RoundToFloat(Sizes[i][0] * S / 0.02f) * 0.02f;
		const float Z = FMath::RoundToFloat(Sizes[i][1] * S / 0.02f) * 0.02f;
		USceneComponent* Comp = (i == 0) ? static_cast<USceneComponent*>(SwirlOuter)
			: (i == 1 ? static_cast<USceneComponent*>(SwirlMid)
					  : static_cast<USceneComponent*>(SwirlInner));
		Comp->SetRelativeScale3D(FVector(X, 0.02f, Z));
	}
}
