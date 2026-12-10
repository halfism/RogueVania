#include "Core/RVPlayerChar.h"

#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Art/RVArtRigComponent.h"
#include "Art/RVArtMaterial.h"
#include "Art/RVBlobShadow.h"
#include "Art/RVFxPool.h"
#include "Combat/RVWeaponComponent.h"
#include "Core/RVGameMode.h"
#include "Core/RVMovementComponent.h"
#include "Core/RVTune.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "RogueVania.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	constexpr float RVBodyRadius = 28.0f;
	constexpr float RVBodyHalfHeight = 100.0f;
}

ARVPlayerChar::ARVPlayerChar()
{
	PrimaryActorTick.bCanEverTick = true;
	// 输入在 Tick 里轮询，必须晚于 PlayerController 更新按键状态。
	PrimaryActorTick.TickGroup = TG_PrePhysics;

	Capsule = CreateDefaultSubobject<UCapsuleComponent>(TEXT("Capsule"));
	Capsule->InitCapsuleSize(RVBodyRadius, RVBodyHalfHeight);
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

	// 脚下的 blob shadow：每帧往下打射线贴地，不跟角色转
	BlobShadow = CreateDefaultSubobject<URVBlobShadowComponent>(TEXT("BlobShadow"));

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
	// 引擎 Cube 边长 100uu：宽 56、高 200，跟胶囊对齐。
	Body->SetRelativeScale3D(FVector(0.56f, 0.56f, 2.0f));

	Visor = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Visor"));
	Visor->SetupAttachment(VisualRoot);
	Visor->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Visor->SetCastShadow(false);
	Visor->SetMobility(EComponentMobility::Movable);
	if (CubeFinder.Succeeded())
	{
		Visor->SetStaticMesh(CubeFinder.Object);
	}
	// 朝 +X 的小方块，用来一眼看出角色朝哪边。必须探出体外，
	// 否则会被 56uu 宽的躯干整个吞掉（跟模型那轮的坑一样）。
	Visor->SetRelativeScale3D(FVector(0.30f, 0.30f, 0.18f));
	Visor->SetRelativeLocation(FVector(30.0f, 0.0f, 56.0f));

	Move = CreateDefaultSubobject<URVMovementComponent>(TEXT("Move"));
	Weapon = CreateDefaultSubobject<URVWeaponComponent>(TEXT("Weapon"));
	ArtRig = CreateDefaultSubobject<URVArtRigComponent>(TEXT("ArtRig"));
}

void ARVPlayerChar::BeginPlay()
{
	Super::BeginPlay();

	if (Move)
	{
		Move->SetUpdatedComponent(Capsule);
	}

	// 回退外观（-rvnoart）：身体带明暗，面罩是自发光件必须平涂。
	if (UMaterialInstanceDynamic* Created = RVArtMaterial::MakeShaded(this, FLinearColor(1.0f, 0.42f, 0.12f)))
	{
		BodyMID = Created;
		Body->SetMaterial(0, BodyMID);
	}
	if (UMaterialInstanceDynamic* VisorMID = RVArtMaterial::MakeFlat(this, FLinearColor(0.15f, 0.95f, 1.0f)))
	{
		Visor->SetMaterial(0, VisorMID);
	}

	Health = MaxHealth;
	if (RespawnPoint.IsNearlyZero())
	{
		RespawnPoint = GetActorLocation();
	}

	// 美术：部件化方块骨架接管外观，旧的整块 Cube 隐藏掉。
	// -rvnoart 是回退开关：骨架建失败或想看旧观感时，整块 Cube 保持可见。
	const bool bNoArt = FParse::Param(FCommandLine::Get(), TEXT("rvnoart"));
	if (ArtRig && !bNoArt)
	{
		if (ArtRig->Build(TEXT("player"), VisualRoot, -RVBodyHalfHeight))
		{
			bArtRigActive = true;
			Body->SetVisibility(false);
			Visor->SetVisibility(false);

			// 武器挂在持刀手上。刀身沿手臂方向（-Z），所以前摇是往后举、出手是往前劈。
			FString WeaponSpec = TEXT("weapon_shortsword");
			FParse::Value(FCommandLine::Get(), TEXT("rvweapon="), WeaponSpec);
			ArtRig->AttachSpec(TEXT("armR"), WeaponSpec, FVector(0.0f, 0.0f, -56.0f));
		}
	}
}

void ARVPlayerChar::ResetHealth()
{
	Health = MaxHealth;
	InvulnTimer = 0.0f;
	FlashTimer = 0.0f;
	if (BodyMID)
	{
		BodyMID->SetVectorParameterValue(TEXT("Tint"), FLinearColor(1.0f, 0.42f, 0.12f));
	}
	if (ArtRig)
	{
		ArtRig->SetFlash(0.0f);
	}
}

bool ARVPlayerChar::IsInvulnerable() const
{
	if (InvulnTimer > 0.0f)
	{
		return true;
	}
	return Move && Move->IsInvulnerable();
}

void ARVPlayerChar::ReceiveHit(const FRVHitInfo& Info)
{
	if (!IsAlive() || IsInvulnerable())
	{
		return;
	}

	Health = FMath::Max(0.0f, Health - Info.Damage);
	InvulnTimer = HurtInvulnTime;
	FlashTimer = 0.12f;
	if (BodyMID)
	{
		BodyMID->SetVectorParameterValue(TEXT("Tint"), FLinearColor::White);
	}
	if (ArtRig)
	{
		ArtRig->SetFlash(1.0f);
		ArtRig->TriggerHurt();
	}
	if (Move)
	{
		Move->ApplyKnockback(static_cast<float>(Info.Dir) * Info.Knockback * 1.6f);
	}

	if (ARVGameMode* GM = Cast<ARVGameMode>(GetWorld() ? GetWorld()->GetAuthGameMode() : nullptr))
	{
		GM->TriggerHitStop(0.07f, 0.08f);
		GM->AddDamageNumber(GetActorLocation() + FVector(0.0f, 0.0f, 80.0f), Info.Damage, false);
	}

	if (Health <= 0.0f)
	{
		Die();
	}
}

void ARVPlayerChar::Die()
{
	if (bDead)
	{
		return;
	}

	bDead = true;
	Health = 0.0f;

	// 停移动：组件 Tick 关掉，StepFixed 就不再跑（速度也归零，免得尸体还在滑）。
	if (Move)
	{
		Move->SetInput(FRVInputState());
		Move->SetComponentTickEnabled(false);
		Move->ResetState(GetActorLocation());
	}
	if (Weapon)
	{
		Weapon->ResetWeapon();
	}
	if (ArtRig)
	{
		ArtRig->SetDead(true);
		ArtRig->SetFlash(0.0f);
	}
	if (BodyMID)
	{
		// 尸体用暗一档的红，别再用受伤闪白的白 —— 白尸会像"没死"
		BodyMID->SetVectorParameterValue(TEXT("Tint"), FLinearColor(0.22f, 0.05f, 0.05f));
	}

	// 尘土：倒地那一下要有重量感（走特效池，不额外开 actor）
	if (UWorld* World = GetWorld())
	{
		RVFx::Dust(World, GetActorLocation() - FVector(0.0f, 0.0f, GetHalfHeight()), 6, 1.2f);
	}

	UE_LOG(LogRV, Warning, TEXT("[RV] player died at (%.0f, %.0f)"),
		GetActorLocation().X, GetActorLocation().Z);

	if (UWorld* World = GetWorld())
	{
		if (ARVGameMode* GM = Cast<ARVGameMode>(World->GetAuthGameMode()))
		{
			GM->OnPlayerDied();
		}
	}
}

void ARVPlayerChar::ReviveAt(const FVector& Location)
{
	bDead = false;
	Health = MaxHealth;
	InvulnTimer = 0.0f;
	FlashTimer = 0.0f;
	RespawnPoint = Location;

	if (Move)
	{
		Move->SetComponentTickEnabled(true);
		Move->SetInput(FRVInputState());
		Move->ResetState(Location);
	}
	if (ArtRig)
	{
		ArtRig->SetDead(false);
		ArtRig->SetFlash(0.0f);
	}
	if (BodyMID)
	{
		BodyMID->SetVectorParameterValue(TEXT("Tint"), FLinearColor(1.0f, 0.42f, 0.12f));
	}

	UE_LOG(LogRV, Display, TEXT("[RV] player revived at (%.0f, %.0f) hp=%.0f"),
		Location.X, Location.Z, Health);
}

void ARVPlayerChar::AddMaxHealth(float Delta)
{
	if (Delta == 0.0f)
	{
		return;
	}
	MaxHealth = FMath::Max(1.0f, MaxHealth + Delta);
	Health = MaxHealth;
}

float ARVPlayerChar::GetHalfHeight() const
{
	return Capsule ? Capsule->GetScaledCapsuleHalfHeight() : RVBodyHalfHeight;
}

void ARVPlayerChar::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	StepTimers(DeltaSeconds);
	AnimateArt(DeltaSeconds);

	// 死了就不再跑表现层与输入：尸体不该冒尘土，也不该还能按 A/D 拖着自己走
	if (bDead)
	{
		return;
	}

	TickFx(DeltaSeconds);

	if (bSimulatedInput)
	{
		return;
	}

	APlayerController* PC = Cast<APlayerController>(GetController());
	if (!PC)
	{
		return;
	}

	PollInput(DeltaSeconds);
	TickTunePanel(DeltaSeconds, PC);
	ApplyFacing();
}

void ARVPlayerChar::SetInvulnerable(float Seconds)
{
	InvulnTimer = FMath::Max(InvulnTimer, Seconds);
}

void ARVPlayerChar::StepTimers(float DeltaSeconds)
{
	if (InvulnTimer > 0.0f)
	{
		InvulnTimer = FMath::Max(0.0f, InvulnTimer - DeltaSeconds);
	}
	if (FlashTimer > 0.0f)
	{
		FlashTimer = FMath::Max(0.0f, FlashTimer - DeltaSeconds);
		if (FlashTimer <= 0.0f)
		{
			if (BodyMID)
			{
				BodyMID->SetVectorParameterValue(TEXT("Tint"), FLinearColor(1.0f, 0.42f, 0.12f));
			}
			if (ArtRig)
			{
				ArtRig->SetFlash(0.0f);
			}
		}
	}
}

void ARVPlayerChar::AnimateArt(float DeltaSeconds)
{
	if (!ArtRig || !Move)
	{
		return;
	}

	AnimTime += DeltaSeconds;

	// 后仰 / 倒地这类由时间推的动画，先走一步
	ArtRig->StepArt(DeltaSeconds);

	const float Speed01 = FMath::Clamp(FMath::Abs(Move->GetRVVelocity().X) / 750.0f, 0.0f, 1.0f);
	const bool bRolling = Move->IsRolling();
	const float RollAlpha = bRolling
		? FMath::Clamp(Move->GetRollElapsed() / FMath::Max(0.01f, RVTune::RollTime()), 0.0f, 1.0f)
		: 0.0f;

	ArtRig->AnimateLocomotion(AnimTime, Speed01, !Move->IsOnGround(), Move->GetRVVelocity().Z,
		bRolling, RollAlpha);

	// 挥击覆盖持刀手的摆动
	if (Weapon && Weapon->GetPhase() != ERVWeaponPhase::Idle)
	{
		const FRVAttackDef& Def = Weapon->GetAttackDef(Weapon->GetComboIndex());
		ArtRig->AnimateSwing(Weapon->GetPhase(), Weapon->GetPhaseTime(),
			Def.Windup, Def.Active, Def.Recovery);
	}
}

void ARVPlayerChar::PollInput(float DeltaSeconds)
{
	APlayerController* PC = Cast<APlayerController>(GetController());
	if (!PC || !Move)
	{
		return;
	}

	FRVInputState In;
	const bool bLeft = PC->IsInputKeyDown(EKeys::A);
	const bool bRight = PC->IsInputKeyDown(EKeys::D);
	In.MoveX = (bRight ? 1.0f : 0.0f) - (bLeft ? 1.0f : 0.0f);

	const bool bJump = PC->IsInputKeyDown(EKeys::SpaceBar);
	In.bJumpHeld = bJump;
	In.bJumpPressed = bJump && !bPrevJump;
	bPrevJump = bJump;

	const bool bRoll = PC->IsInputKeyDown(EKeys::LeftShift);
	In.bRollPressed = bRoll && !bPrevRoll;
	bPrevRoll = bRoll;

	// 按住下（S / ↓）：站在单向薄板上时配合跳键可以漏下去。
	In.bDownHeld = PC->IsInputKeyDown(EKeys::S) || PC->IsInputKeyDown(EKeys::Down);

	// 攻击：J 或鼠标左键。走缓冲，不用管边沿落在哪个固定步里。
	const bool bAttack = PC->IsInputKeyDown(EKeys::J) || PC->IsInputKeyDown(EKeys::LeftMouseButton);
	if (bAttack && !bPrevAttack && Weapon)
	{
		Weapon->QueueAttack();
	}
	bPrevAttack = bAttack;

	// 交互：F。M5 只有解锁台用它；以后宝箱/商店/门锁复用同一条入口。
	const bool bInteract = PC->IsInputKeyDown(EKeys::F);
	if (bInteract && !bPrevInteract)
	{
		if (ARVGameMode* GM = Cast<ARVGameMode>(GetWorld() ? GetWorld()->GetAuthGameMode() : nullptr))
		{
			GM->TryInteract();
		}
	}
	bPrevInteract = bInteract;

	Move->SetInput(In);
}

void ARVPlayerChar::TickFx(float DeltaSeconds)
{
	(void)DeltaSeconds;   // 尘土/残影按状态跳变触发，不需要累计时间

	if (!Move)
	{
		return;
	}

	UWorld* World = GetWorld();
	const FVector Feet = GetActorLocation() - FVector(0.0f, 0.0f, GetHalfHeight());
	const bool bGround = Move->IsOnGround();
	const float VZ = Move->GetRVVelocity().Z;

	// 起跳：离地那一帧向上速度还很大
	if (bFxWasOnGround && !bGround && VZ > 200.0f)
	{
		RVFx::Dust(World, Feet, 3, 0.6f);
	}
	// 落地：只在下落速度够快时溅（慢慢蹭下台阶不该冒烟）
	else if (!bFxWasOnGround && bGround && FxPrevVZ < -260.0f)
	{
		RVFx::Dust(World, Feet, 5, 1.0f);
	}

	bFxWasOnGround = bGround;
	FxPrevVZ = VZ;

	// 翻滚残影：0 / 0.10 / 0.20s 各留一帧，正好三帧（翻滚全程 0.35s）
	if (Move->IsRolling())
	{
		const int32 Want = FMath::Clamp(
			1 + FMath::FloorToInt(Move->GetRollElapsed() / 0.10f), 1, 3);
		while (RollGhostCount < Want)
		{
			RVFx::Ghost(World, Feet, Move->GetFacing());
			++RollGhostCount;
		}
	}
	else
	{
		RollGhostCount = 0;
	}
}

void ARVPlayerChar::TickTunePanel(float DeltaSeconds, APlayerController* PC)
{
	if (!PC)
	{
		return;
	}

	if (PC->WasInputKeyJustPressed(EKeys::F1))
	{
		RVTune::bPanelVisible = !RVTune::bPanelVisible;
	}

	if (!RVTune::bPanelVisible)
	{
		PanelLastDir = 0;
		return;
	}

	if (PC->WasInputKeyJustPressed(EKeys::Up))
	{
		RVTune::SelectDelta(-1);
	}
	if (PC->WasInputKeyJustPressed(EKeys::Down))
	{
		RVTune::SelectDelta(1);
	}

	int32 Dir = 0;
	if (PC->IsInputKeyDown(EKeys::Left))
	{
		Dir -= 1;
	}
	if (PC->IsInputKeyDown(EKeys::Right))
	{
		Dir += 1;
	}

	if (Dir == 0)
	{
		PanelLastDir = 0;
		PanelDelay = 0.0f;
		PanelRepeat = 0.0f;
		return;
	}

	if (Dir != PanelLastDir)
	{
		// 首次按下先走一步，之后延迟 0.3s 再进入连发。
		RVTune::AdjustSelected(Dir);
		PanelLastDir = Dir;
		PanelDelay = 0.30f;
		PanelRepeat = 0.0f;
		return;
	}

	PanelDelay -= DeltaSeconds;
	if (PanelDelay > 0.0f)
	{
		return;
	}
	PanelRepeat -= DeltaSeconds;
	if (PanelRepeat <= 0.0f)
	{
		RVTune::AdjustSelected(Dir);
		PanelRepeat = 0.04f;
	}
}

void ARVPlayerChar::ApplyFacing()
{
	if (!Move || !VisualRoot)
	{
		return;
	}
	const int32 Facing = Move->GetFacing();

	if (bArtRigActive && ArtRig)
	{
		// 骨架自己沿 X 镜像（深度不变，持刀手永远在近侧）；VisualRoot 必须保持 0°
		ArtRig->SetMirrored(Facing < 0);
		if (!FMath::IsNearlyZero(VisualRoot->GetRelativeRotation().Yaw, 0.1f))
		{
			VisualRoot->SetRelativeRotation(FRotator::ZeroRotator);
		}
		return;
	}

	// -rvnoart 回退路径：旧的整块 Cube 还是转 180°
	const float Yaw = (Facing >= 0) ? 0.0f : 180.0f;
	if (!FMath::IsNearlyEqual(VisualRoot->GetRelativeRotation().Yaw, Yaw, 0.1f))
	{
		VisualRoot->SetRelativeRotation(FRotator(0.0f, Yaw, 0.0f));
	}
}
