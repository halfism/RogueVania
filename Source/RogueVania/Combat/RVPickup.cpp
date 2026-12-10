#include "Combat/RVPickup.h"

#include "Art/RVArtMaterial.h"
#include "Combat/RVEnemy.h"
#include "Core/RVGameMode.h"
#include "Core/RVPlayerChar.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "RogueVania.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	/** 细胞配色（sRGB 目标 → 线性由 RVArtMaterial 的 Tint 直接写线性，这里按 sRGB 换算好）。 */
	// 细胞是**金色**而不是青绿：青绿在场景里已经属于投掷兵和管线装饰，
	// 一颗掉在地上的青绿晶体跟敌人混成一色（B7 的实战截图里就分不清"那是怪还是细胞"）。
	// 金色同时和 HUD 的 "+N" 收益飘字一致 —— 看到金色 = 你赚到了。
	const FLinearColor CellCoreColor(1.00f, 0.72f, 0.16f);   // sRGB ≈ (255, 224, 110)
	const FLinearColor CellShellColor(0.22f, 0.11f, 0.02f);  // 暗金外壳，保住剪影
	const FLinearColor CellHaloColor(1.00f, 0.56f, 0.10f);

	/** 像素吸附：1 内部像素 = 4uu，圆到网格上边缘才是硬的。 */
	float Snap4(float V)
	{
		return FMath::RoundToFloat(V / 4.0f) * 4.0f;
	}

	FVector Snap4(const FVector& V)
	{
		return FVector(Snap4(V.X), Snap4(V.Y), Snap4(V.Z));
	}
}

ARVPickup::ARVPickup()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PrePhysics;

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

	// 竖立的晶体：外框读作剪影，内核是"亮"，都在 -Y 侧朝相机探出一点，
	// 否则会被彼此的厚度埋掉（B4 的挂件踩过一次）。
	Shell = MakePart(TEXT("Shell"), FVector(0.22f, 0.06f, 0.26f), FVector(0.0f, 0.0f, 0.0f));
	Core = MakePart(TEXT("Core"), FVector(0.12f, 0.08f, 0.16f), FVector(0.0f, -6.0f, 0.0f));
	// 光晕 40uu（= 10px）：之前 60uu 时，一串细胞按 30uu 间距掉落，光晕互相重叠，
	// 五颗并成一整条金色横带（宝箱"开箱撒细胞"那张图里就完全数不出颗粒数）。
	Halo = MakePart(TEXT("Halo"), FVector(0.40f, 0.02f, 0.40f), FVector(0.0f, 2.0f, 0.0f));
}

void ARVPickup::BeginPlay()
{
	Super::BeginPlay();

	HomeLocation = GetActorLocation();

	if (UMaterialInstanceDynamic* MID = RVArtMaterial::MakeFlat(this, CellCoreColor))
	{
		Core->SetMaterial(0, MID);
	}
	if (UMaterialInstanceDynamic* MID = RVArtMaterial::MakeFlat(this, CellShellColor))
	{
		Shell->SetMaterial(0, MID);
	}
	// 光晕固定走加色材质；取不到就把光晕关掉，拾取逻辑不受影响。
	if (UMaterialInstanceDynamic* MID = RVArtMaterial::MakeGlow(this, CellHaloColor, 0.7f))
	{
		Halo->SetMaterial(0, MID);
	}
	else
	{
		Halo->SetVisibility(false);
	}
}

void ARVPickup::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	StepFixed(DeltaSeconds);
}

float ARVPickup::GetDistanceToTarget() const
{
	if (!Target)
	{
		return TNumericLimits<float>::Max();
	}
	return FVector::Dist(GetActorLocation(), Target->GetActorLocation());
}

void ARVPickup::StepFixed(float Dt)
{
	if (bCollected || Dt <= 0.0f)
	{
		return;
	}

	Age += Dt;

	// 寿命到了就消失（不计数、不给提示 —— 玩家自己没捡，不值得再打扰一次）。
	if (Age >= LifeTime)
	{
		bCollected = true;
		SetActorHiddenInGame(true);
		SetActorTickEnabled(false);
		return;
	}

	const FVector Cur = GetActorLocation();
	const bool bHasTarget = Target && Target->IsAlive();
	const float Dist = bHasTarget ? FVector::Dist(Cur, Target->GetActorLocation()) : TNumericLimits<float>::Max();

	if (bHasTarget && Dist <= MagnetRadius)
	{
		bMagnet = true;
	}

	if (bMagnet && bHasTarget)
	{
		// 距离越近越慢：直接按 1100uu/s 撞过去会在一帧里穿过玩家胶囊，判定反而漏掉。
		const float Speed = FMath::Lerp(280.0f, 1100.0f, FMath::Clamp(Dist / MagnetRadius, 0.0f, 1.0f));
		const float Step = FMath::Min(Speed * Dt, Dist);
		const FVector Dir = (Target->GetActorLocation() - Cur).GetSafeNormal();
		const FVector NewLoc = Snap4(Cur + Dir * Step);
		SetActorLocation(NewLoc);

		if (FVector::Dist(NewLoc, Target->GetActorLocation()) <= CollectRadius)
		{
			Collect();
			return;
		}
	}
	else
	{
		// 弹出：4h·t·(1−t) 在 t=0.5 时正好等于 h，收尾速度为 0，不需要额外判落地。
		const float FloatZ = (Age < FlyTime)
			? HopHeight * 4.0f * (Age / FlyTime) * (1.0f - Age / FlyTime)
			: 8.0f * FMath::Sin((Age - FlyTime) * 4.2f);

		FVector NewLoc = HomeLocation;
		NewLoc.Z += FloatZ;
		SetActorLocation(Snap4(NewLoc));
	}

	UpdateVisual(Dt);
}

void ARVPickup::UpdateVisual(float Dt)
{
	(void)Dt;
	// 光晕呼吸：只有颜色在变，几何不动，所以不会破坏像素网格。
	if (UMaterialInstanceDynamic* MID = Cast<UMaterialInstanceDynamic>(Halo->GetMaterial(0)))
	{
		const float Gain = 0.55f + 0.25f * FMath::Sin(Age * 5.0f);
		MID->SetScalarParameterValue(TEXT("Gain"), Gain);
	}
}

void ARVPickup::Collect()
{
	if (bCollected)
	{
		return;
	}
	bCollected = true;
	SetActorHiddenInGame(true);
	SetActorTickEnabled(false);

	if (UWorld* World = GetWorld())
	{
		if (ARVGameMode* GM = Cast<ARVGameMode>(World->GetAuthGameMode()))
		{
			GM->OnPickupCollected(this, Cells);
		}
	}
}
