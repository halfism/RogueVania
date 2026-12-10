#include "Core/RVMovementComponent.h"

#include "CollisionShape.h"
#include "Core/RVTune.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "RogueVania.h"

namespace
{
	constexpr float RVFixedStep = 1.0f / 120.0f;
	constexpr float RVRollCooldown = 0.10f;
	constexpr float RVRollAccel = 1.0e6f;
}

URVMovementComponent::URVMovementComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PrePhysics;
}

void URVMovementComponent::BeginPlay()
{
	Super::BeginPlay();

	if (!UpdatedComponent && GetOwner())
	{
		SetUpdatedComponent(GetOwner()->GetRootComponent());
	}
	Velocity = FVector::ZeroVector;
	UpdateGround();
}

void URVMovementComponent::TickComponent(float DeltaTime, ELevelTick TickType,
	FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (bSimulatedExternal)
	{
		return;
	}

	// 帧率再高也要按固定步长推进，否则手感随帧率变。
	Accumulator = FMath::Min(Accumulator + DeltaTime, 0.25f);

	int32 Steps = 0;
	while (Accumulator >= RVFixedStep && Steps < 16)
	{
		StepFixed(RVFixedStep);
		Accumulator -= RVFixedStep;
		++Steps;
	}

	// 这一帧一步都没跑（帧率 >120）时，输入边沿不能丢，先转存成计时器。
	if (Steps == 0)
	{
		LatchEdges();
	}
}

void URVMovementComponent::LatchEdges()
{
	if (Input.bJumpPressed)
	{
		JumpBufferTimer = RVTune::JumpBuffer();
		Input.bJumpPressed = false;
	}
	if (Input.bRollPressed)
	{
		bRollQueued = true;
		Input.bRollPressed = false;
	}
}

void URVMovementComponent::SimulateSteps(int32 Count, float Dt, const FRVInputState& In)
{
	for (int32 i = 0; i < Count; ++i)
	{
		Input = In;
		if (i > 0)
		{
			Input.ClearEdges();
		}
		StepFixed(Dt);
	}
}

void URVMovementComponent::ResetState(const FVector& WorldLocation)
{
	if (UpdatedComponent)
	{
		UpdatedComponent->SetWorldLocation(WorldLocation);
	}
	Velocity = FVector::ZeroVector;
	CoyoteTimer = 0.0f;
	JumpBufferTimer = 0.0f;
	RollTimer = 0.0f;
	RollCooldown = 0.0f;
	bRolling = false;
	bRollQueued = false;
	bJumpCutApplied = false;
	AirJumpsUsed = 0;
	DropThroughTimer = 0.0f;
	Accumulator = 0.0f;
	Input = FRVInputState();
	UpdateGround();
}

void URVMovementComponent::StartRoll()
{
	bRolling = true;
	RollTimer = FMath::Max(0.05f, RVTune::RollTime());
	RollDir = Facing;
	Velocity.Z = FMath::Min(Velocity.Z, 0.0f);
	bJumpCutApplied = false;
}

void URVMovementComponent::StepFixed(float Dt)
{
	if (!UpdatedComponent)
	{
		return;
	}

	LatchEdges();

	const float Speed = RVTune::Speed();
	const float Gravity = RVTune::Gravity();
	const float RollTime = FMath::Max(0.05f, RVTune::RollTime());

	// ---------- 计时器 ----------
	if (bOnGround)
	{
		CoyoteTimer = RVTune::Coyote();
		bJumpCutApplied = false;
		AirJumpsUsed = 0;
	}
	else
	{
		CoyoteTimer = FMath::Max(0.0f, CoyoteTimer - Dt);
	}
	JumpBufferTimer = FMath::Max(0.0f, JumpBufferTimer - Dt);
	RollCooldown = FMath::Max(0.0f, RollCooldown - Dt);
	DropThroughTimer = FMath::Max(0.0f, DropThroughTimer - Dt);

	// ---------- 翻滚 ----------
	if (bRollQueued)
	{
		bRollQueued = false;
		if (bOnGround && !bRolling && RollCooldown <= 0.0f)
		{
			StartRoll();
		}
	}
	if (bRolling)
	{
		RollTimer -= Dt;
		if (RollTimer <= 0.0f)
		{
			bRolling = false;
			RollTimer = 0.0f;
			RollCooldown = RVRollCooldown;
		}
	}

	// ---------- 水平 ----------
	float TargetVX = 0.0f;
	float AccelRate = 0.0f;
	if (bRolling)
	{
		TargetVX = static_cast<float>(RollDir) * (RVTune::RollDist() / RollTime);
		AccelRate = RVRollAccel;
	}
	else
	{
		TargetVX = FMath::Clamp(Input.MoveX, -1.0f, 1.0f) * Speed * SpeedScale;
		if (FMath::Abs(TargetVX) > FMath::Abs(Velocity.X))
		{
			AccelRate = RVTune::Accel();
		}
		else
		{
			AccelRate = RVTune::Decel();
		}
		if (!bOnGround)
		{
			AccelRate *= RVTune::AirControl();
		}
	}
	Velocity.X = FMath::FInterpConstantTo(Velocity.X, TargetVX, Dt, AccelRate);

	if (!bRolling && FMath::Abs(Input.MoveX) > 0.1f)
	{
		Facing = Input.MoveX > 0.0f ? 1 : -1;
	}

	// ---------- 跳跃 ----------
	// 地面跳（含 coyote）与空中跳共用这一段收敛逻辑，只是"哪一步允许"不同。
	// 地面跳这一支必须与 M1 逐位一致（回归断言依赖它：翻滚中也能起跳并取消翻滚），
	// 所以 !bRolling 只加在空跳那一支上。
	if (JumpBufferTimer > 0.0f)
	{
		// 站在单向薄板上按 下+跳 = 从缝里漏下去，而不是起跳。
		// 放在普通跳跃之前判，且只在"真的站在薄板上"时生效 —— 站在实心地面上按 下+跳 还是普通跳。
		if (TryDropThrough())
		{
			JumpBufferTimer = 0.0f;
		}
		else
		{
			const bool bGroundJump = (bOnGround || CoyoteTimer > 0.0f);
			const bool bAirJump = !bGroundJump && !bRolling
				&& bAirJumpEnabled && AirJumpsUsed < MaxAirJumps;

			if (bGroundJump || bAirJump)
			{
				if (bAirJump)
				{
					++AirJumpsUsed;
				}
				Velocity.Z = RVTune::JumpVel();
				bOnGround = false;
				bOnOneWay = false;
				bJumpCutApplied = false;
				JumpBufferTimer = 0.0f;
				CoyoteTimer = 0.0f;
				bRolling = false;
			}
		}
	}

	// 可变跳跃高度：松键时砍掉一部分上升速度，只砍一次。
	if (!Input.bJumpHeld && Velocity.Z > 0.0f && !bJumpCutApplied)
	{
		Velocity.Z *= RVTune::JumpCut();
		bJumpCutApplied = true;
	}

	// ---------- 重力 ----------
	Velocity.Z -= Gravity * Dt;
	Velocity.Z = FMath::Max(Velocity.Z, -RVTune::MaxFallSpeed());

	// ---------- 位移 ----------
	const FQuat Rot = UpdatedComponent->GetComponentQuat();
	FHitResult Hit;

	if (!FMath::IsNearlyZero(Velocity.X))
	{
		SafeMoveUpdatedComponent(FVector(Velocity.X * Dt, 0.0f, 0.0f), Rot, true, Hit);
		if (Hit.bBlockingHit)
		{
			Velocity.X = 0.0f;
		}
	}

	if (!FMath::IsNearlyZero(Velocity.Z))
	{
		SafeMoveUpdatedComponent(FVector(0.0f, 0.0f, Velocity.Z * Dt), Rot, true, Hit);
		if (Hit.bBlockingHit)
		{
			if (Velocity.Z < 0.0f)
			{
				bOnGround = true;
			}
			Velocity.Z = 0.0f;
		}
	}

	UpdateGround();

	// 横版：Y 永远锁死在 0。
	FVector Loc = UpdatedComponent->GetComponentLocation();
	if (!FMath::IsNearlyZero(Loc.Y))
	{
		UpdatedComponent->SetWorldLocation(FVector(Loc.X, 0.0f, Loc.Z));
	}
}

bool URVMovementComponent::TryDropThrough()
{
	if (!bOnOneWay || !bOnGround || !Input.bDownHeld || DropThroughTimer > 0.0f)
	{
		return false;
	}

	// 0.18s 足够让胶囊离开板面（初始 -120uu/s，一步 1/120s 就是 1uu）。
	// 期间向下射线完全关掉，所以不会在半路又被同一块板吸住。
	DropThroughTimer = 0.18f;
	bOnGround = false;
	bOnOneWay = false;
	Velocity.Z = -120.0f;
	return true;
}

void URVMovementComponent::UpdateGround()
{
	bOnGround = false;
	bOnOneWay = false;

	if (!UpdatedComponent)
	{
		return;
	}
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	const FVector Loc = UpdatedComponent->GetComponentLocation();
	const FCollisionShape Shape = FCollisionShape::MakeCapsule(CapsuleRadius, CapsuleHalfHeight);
	const FVector Start = Loc + FVector(0.0f, 0.0f, 1.0f);
	const FVector End = Loc - FVector(0.0f, 0.0f, GroundProbe);

	FCollisionQueryParams Params(SCENE_QUERY_STAT(RVGroundProbe), false, GetOwner());
	FHitResult Hit;
	if (World->SweepSingleByChannel(Hit, Start, End, FQuat::Identity, ECC_Pawn, Shape, Params))
	{
		if (Hit.ImpactNormal.Z > 0.5f)
		{
			bOnGround = true;
		}
	}

	// 单向薄板：它不在 Pawn 通道里（见 ARVLevelBuilder::AddBox），所以上面那条扫掠永远碰不到它。
	// 这里补一条从脚底往下 24uu 的 Visibility 射线：命中带 RVOneWay 标签的 actor 就吸附站住。
	// 24uu > 一步最大下落（900uu/s ÷ 120 = 7.5uu），所以不会穿模掉下去。
	if (!bOnGround && DropThroughTimer <= 0.0f && Velocity.Z <= 0.0f)
	{
		const FVector Foot = Loc - FVector(0.0f, 0.0f, CapsuleHalfHeight - 2.0f);
		FHitResult OneHit;
		if (World->LineTraceSingleByChannel(OneHit, Foot, Foot - FVector(0.0f, 0.0f, 24.0f),
			ECC_Visibility, Params))
		{
			const AActor* HitActor = OneHit.GetActor();
			if (HitActor && HitActor->ActorHasTag(TEXT("RVOneWay")))
			{
				const float TargetZ = OneHit.ImpactPoint.Z + CapsuleHalfHeight;
				if (FMath::Abs(Loc.Z - TargetZ) <= 24.0f)
				{
					UpdatedComponent->SetWorldLocation(FVector(Loc.X, 0.0f, TargetZ));
					bOnGround = true;
					bOnOneWay = true;
					Velocity.Z = 0.0f;
				}
			}
		}
	}
}

bool URVMovementComponent::IsInvulnerable() const
{
	if (!bRolling)
	{
		return false;
	}
	const float Elapsed = GetRollElapsed();
	return Elapsed >= RVTune::RollInvStart() && Elapsed <= RVTune::RollInvEnd();
}

float URVMovementComponent::GetRollElapsed() const
{
	return bRolling ? FMath::Max(0.0f, RVTune::RollTime() - RollTimer) : 0.0f;
}

ERVMoveState URVMovementComponent::GetMoveState() const
{
	if (bRolling)
	{
		return ERVMoveState::Roll;
	}
	if (!bOnGround)
	{
		return Velocity.Z > 0.0f ? ERVMoveState::Jump : ERVMoveState::Fall;
	}
	return FMath::Abs(Velocity.X) > 10.0f ? ERVMoveState::Run : ERVMoveState::Idle;
}
