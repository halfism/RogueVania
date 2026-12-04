#include "Combat/RVEnemy.h"

#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Art/RVArtRigComponent.h"
#include "Art/RVBlobShadow.h"
#include "Combat/RVWeaponComponent.h"
#include "Core/RVMovementComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "RogueVania.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	constexpr float RVEnemyFixedStep = 1.0f / 120.0f;
	constexpr float RVEnemyHurtTime = 0.18f;
}

ARVEnemy::ARVEnemy()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PrePhysics;

	Capsule = CreateDefaultSubobject<UCapsuleComponent>(TEXT("Capsule"));
	Capsule->InitCapsuleSize(26.0f, 80.0f);
	Capsule->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Capsule->SetCollisionObjectType(ECC_Pawn);
	Capsule->SetCollisionResponseToAllChannels(ECR_Block);
	Capsule->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	Capsule->SetSimulatePhysics(false);
	Capsule->SetMobility(EComponentMobility::Movable);
	RootComponent = Capsule;

	VisualRoot = CreateDefaultSubobject<USceneComponent>(TEXT("VisualRoot"));
	VisualRoot->SetupAttachment(Capsule);
	VisualRoot->SetMobility(EComponentMobility::Movable);

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));

	Body = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Body"));
	Body->SetupAttachment(VisualRoot);
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Body->SetCastShadow(false);
	Body->SetMobility(EComponentMobility::Movable);
	if (CubeFinder.Succeeded())
	{
		Body->SetStaticMesh(CubeFinder.Object);
	}
	// 52 宽 x 160 高，和胶囊对齐
	Body->SetRelativeScale3D(FVector(0.52f, 0.52f, 1.60f));

	Eye = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Eye"));
	Eye->SetupAttachment(VisualRoot);
	Eye->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Eye->SetCastShadow(false);
	Eye->SetMobility(EComponentMobility::Movable);
	if (CubeFinder.Succeeded())
	{
		Eye->SetStaticMesh(CubeFinder.Object);
	}
	// 探出体外的眼睛，既标朝向又能看出抬手
	Eye->SetRelativeScale3D(FVector(0.22f, 0.26f, 0.16f));
	Eye->SetRelativeLocation(FVector(28.0f, 0.0f, 34.0f));

	Move = CreateDefaultSubobject<URVMovementComponent>(TEXT("Move"));
	Move->CapsuleRadius = 26.0f;
	Move->CapsuleHalfHeight = 80.0f;

	Weapon = CreateDefaultSubobject<URVWeaponComponent>(TEXT("Weapon"));
	ArtRig = CreateDefaultSubobject<URVArtRigComponent>(TEXT("ArtRig"));
	BlobShadow = CreateDefaultSubobject<URVBlobShadowComponent>(TEXT("BlobShadow"));
}

void ARVEnemy::BeginPlay()
{
	Super::BeginPlay();

	Health = MaxHealth;
	if (Move)
	{
		Move->SetUpdatedComponent(Capsule);
	}
	if (HomeLocation.IsNearlyZero())
	{
		HomeLocation = GetActorLocation();
	}

	if (Weapon)
	{
		// 抬手久、判定窗口长、收招慢：给玩家足够时间看懂并躲开。
		TArray<FRVAttackDef> Defs;
		FRVAttackDef A;
		A.Damage = 8.0f;
		A.Windup = 0.36f;
		A.Active = 0.12f;
		A.Recovery = 0.48f;
		A.ComboCancelStart = 999.0f;   // 敌人不连段
		A.HitboxOffset = FVector(58.0f, 0.0f, 0.0f);
		A.HitboxSize = FVector(96.0f, 60.0f, 100.0f);
		A.Knockback = 240.0f;
		A.AdvanceSpeed = 0.0f;
		A.HitStop = 0.07f;
		Defs.Add(A);
		Weapon->SetAttackDefs(Defs);
		Weapon->ComboResetTime = 999.0f;
	}

	UMaterialInterface* BaseMat = LoadObject<UMaterialInterface>(
		nullptr, TEXT("/Game/Materials/M_RVFlat.M_RVFlat"));
	if (BaseMat)
	{
		BodyMID = UMaterialInstanceDynamic::Create(BaseMat, this);
		if (BodyMID)
		{
			BodyMID->SetVectorParameterValue(TEXT("Tint"), BaseColor);
			Body->SetMaterial(0, BodyMID);
		}
		UMaterialInstanceDynamic* EyeMID = UMaterialInstanceDynamic::Create(BaseMat, this);
		if (EyeMID)
		{
			EyeMID->SetVectorParameterValue(TEXT("Tint"), FLinearColor(1.0f, 0.95f, 0.35f));
			Eye->SetMaterial(0, EyeMID);
		}
	}

	// 美术：部件化方块骨架接管外观。-rvnoart 是回退开关。
	const bool bNoArt = FParse::Param(FCommandLine::Get(), TEXT("rvnoart"));
	if (ArtRig && !bNoArt && ArtRig->Build(TEXT("enemy"), VisualRoot, -80.0f))
	{
		bArtRigActive = true;
		Body->SetVisibility(false);
		Eye->SetVisibility(false);
	}
}

void ARVEnemy::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	UpdateVisuals(DeltaSeconds);

	if (bSimulated || State == ERVEnemyState::Dead)
	{
		return;
	}

	Accumulator = FMath::Min(Accumulator + DeltaSeconds, 0.25f);
	int32 Steps = 0;
	while (Accumulator >= RVEnemyFixedStep && Steps < 16)
	{
		StepFixed(RVEnemyFixedStep);
		Accumulator -= RVEnemyFixedStep;
		++Steps;
	}
}

void ARVEnemy::StepFixed(float Dt)
{
	if (State == ERVEnemyState::Dead || !Move || !Weapon)
	{
		return;
	}

	StateTime += Dt;
	if (HurtTimer > 0.0f)
	{
		HurtTimer = FMath::Max(0.0f, HurtTimer - Dt);
	}

	const FVector MyLoc = GetActorLocation();
	const APawn* PlayerPawn = UGameplayStatics::GetPlayerPawn(this, 0);

	float PlayerDistX = TNumericLimits<float>::Max();
	float PlayerDistZ = 0.0f;
	if (PlayerPawn)
	{
		const FVector PlayerLoc = PlayerPawn->GetActorLocation();
		PlayerDistX = FMath::Abs(PlayerLoc.X - MyLoc.X);
		PlayerDistZ = FMath::Abs(PlayerLoc.Z - MyLoc.Z);
	}

	const bool bAttacking = (Weapon->GetPhase() != ERVWeaponPhase::Idle);
	const bool bCanSee = PlayerPawn && PlayerDistX < DetectRange && PlayerDistZ < 220.0f;
	const bool bLost = !PlayerPawn || PlayerDistX > LoseRange || PlayerDistZ > 420.0f;

	// ---- 状态切换 ----
	if (HurtTimer > 0.0f)
	{
		// 硬直期间不做决定，也不动
	}
	else if (bCanSee)
	{
		if (State == ERVEnemyState::Patrol)
		{
			State = ERVEnemyState::Chase;
			StateTime = 0.0f;
		}
	}
	else if (bLost && State == ERVEnemyState::Chase)
	{
		State = ERVEnemyState::Patrol;
		StateTime = 0.0f;
	}

	// ---- 行为 ----
	FRVInputState Input;

	if (HurtTimer > 0.0f)
	{
		Input.MoveX = 0.0f;
	}
	else if (State == ERVEnemyState::Chase && PlayerPawn)
	{
		if (PlayerDistX < AttackRange && PlayerDistZ < 140.0f)
		{
			Input.MoveX = 0.0f;
			if (!bAttacking)
			{
				Weapon->QueueAttack();
			}
		}
		else
		{
			const float Dir = (PlayerPawn->GetActorLocation().X > MyLoc.X) ? 1.0f : -1.0f;
			Input.MoveX = Dir;
		}
	}
	else
	{
		// 巡逻：走到巡逻半径边缘就掉头
		if ((MyLoc.X - HomeLocation.X) * PatrolDir > PatrolHalfWidth)
		{
			PatrolDir = -PatrolDir;
		}
		// 撞墙（贴住不动）也掉头
		if (StateTime > 0.25f && FMath::Abs(Move->GetRVVelocity().X) < 12.0f)
		{
			PatrolDir = -PatrolDir;
			StateTime = 0.0f;
		}
		Input.MoveX = static_cast<float>(PatrolDir) * 0.6f;
	}

	if (Input.MoveX > 0.1f)
	{
		Move->SetFacing(1);
	}
	else if (Input.MoveX < -0.1f)
	{
		Move->SetFacing(-1);
	}

	if (VisualRoot)
	{
		if (bArtRigActive && ArtRig)
		{
			// 骨架自己沿 X 镜像，VisualRoot 保持 0°（转 180° 会把近侧手转到身后）
			ArtRig->SetMirrored(Move->GetFacing() < 0);
			if (!FMath::IsNearlyZero(VisualRoot->GetRelativeRotation().Yaw, 0.1f))
			{
				VisualRoot->SetRelativeRotation(FRotator::ZeroRotator);
			}
		}
		else
		{
			const float Yaw = (Move->GetFacing() >= 0) ? 0.0f : 180.0f;
			VisualRoot->SetRelativeRotation(FRotator(0.0f, Yaw, 0.0f));
		}
	}

	Move->SetInput(Input);
	Move->StepFixed(Dt);
	Weapon->StepFixed(Dt);
}

bool ARVEnemy::IsTelegraphing() const
{
	return Weapon && Weapon->GetPhase() == ERVWeaponPhase::Windup;
}

void ARVEnemy::UpdateVisuals(float DeltaSeconds)
{
	AnimTime += DeltaSeconds;

	if (ArtRig)
	{
		ArtRig->StepArt(DeltaSeconds);

		if (Move)
		{
			const float Speed01 = FMath::Clamp(FMath::Abs(Move->GetRVVelocity().X) / 750.0f, 0.0f, 1.0f);
			ArtRig->AnimateLocomotion(AnimTime, Speed01, !Move->IsOnGround(), Move->GetRVVelocity().Z,
				false, 0.0f);
		}
		if (Weapon && Weapon->GetPhase() != ERVWeaponPhase::Idle)
		{
			const FRVAttackDef& Def = Weapon->GetAttackDef(0);
			ArtRig->AnimateSwing(Weapon->GetPhase(), Weapon->GetPhaseTime(),
				Def.Windup, Def.Active, Def.Recovery);
		}

		if (State == ERVEnemyState::Dead)
		{
			ArtRig->SetDead(true);
		}
		else if (HurtTimer > 0.0f)
		{
			ArtRig->SetFlash(1.0f);
		}
		else if (Weapon && Weapon->GetPhase() == ERVWeaponPhase::Windup)
		{
			// 前摇可读：越接近出手越亮
			const FRVAttackDef& Def = Weapon->GetAttackDef(0);
			const float T = FMath::Clamp(Weapon->GetPhaseTime() / FMath::Max(0.01f, Def.Windup), 0.0f, 1.0f);
			ArtRig->SetFlash(T, FLinearColor(1.0f, 0.85f, 0.25f));
		}
		else
		{
			ArtRig->SetFlash(0.0f);
		}
	}

	if (!BodyMID)
	{
		return;
	}

	// 旧的整块 Cube 已经隐藏，这段只是保持兼容
	if (State == ERVEnemyState::Dead)
	{
		BodyMID->SetVectorParameterValue(TEXT("Tint"), FLinearColor(0.12f, 0.09f, 0.10f));
	}
}

void ARVEnemy::ReceiveHit(const FRVHitInfo& Info)
{
	if (State == ERVEnemyState::Dead)
	{
		return;
	}

	Health = FMath::Max(0.0f, Health - Info.Damage);
	HurtTimer = RVEnemyHurtTime;
	if (ArtRig)
	{
		ArtRig->TriggerHurt();
	}

	// 被打断：抬手/挥击直接取消，这是"打得好有反馈"的关键
	if (Weapon)
	{
		Weapon->ResetWeapon();
	}

	if (Health <= 0.0f)
	{
		State = ERVEnemyState::Dead;
		if (Capsule)
		{
			Capsule->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		}
		if (Move)
		{
			Move->SetSimulatedExternal(true);
		}
		SetLifeSpan(3.0f);
		UE_LOG(LogRV, Verbose, TEXT("[RV] enemy died"));
	}
	else
	{
		// 受击有个小位移，靠移动组件的速度上限约束，不会飞出去
		if (Move)
		{
			Move->ApplyKnockback(static_cast<float>(Info.Dir) * Info.Knockback);
		}
	}
}
