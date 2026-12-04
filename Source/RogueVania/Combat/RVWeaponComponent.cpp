#include "Combat/RVWeaponComponent.h"

#include "CollisionShape.h"
#include "Art/RVFxPool.h"
#include "Combat/RVDamageable.h"
#include "Combat/RVDummy.h"
#include "Core/RVPlayerChar.h"
#include "Core/RVMovementComponent.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "RogueVania.h"

namespace
{
	constexpr float RVWeaponFixedStep = 1.0f / 120.0f;
}

URVWeaponComponent::URVWeaponComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PrePhysics;

	// 短剑三连击：快、短、第三下重。
	{
		FRVAttackDef A;
		A.Damage = 10.0f;
		A.Windup = 0.06f;
		A.Active = 0.07f;
		A.Recovery = 0.16f;
		A.ComboCancelStart = 0.04f;
		A.HitboxOffset = FVector(52.0f, 0.0f, 0.0f);
		A.HitboxSize = FVector(72.0f, 60.0f, 90.0f);
		A.Knockback = 55.0f;
		A.AdvanceSpeed = 140.0f;
		A.HitStop = 0.045f;
		Attacks.Add(A);
	}
	{
		FRVAttackDef A;
		A.Damage = 12.0f;
		A.Windup = 0.05f;
		A.Active = 0.07f;
		A.Recovery = 0.16f;
		A.ComboCancelStart = 0.04f;
		A.HitboxOffset = FVector(54.0f, 0.0f, 4.0f);
		A.HitboxSize = FVector(76.0f, 60.0f, 84.0f);
		A.Knockback = 60.0f;
		A.AdvanceSpeed = 150.0f;
		A.HitStop = 0.045f;
		Attacks.Add(A);
	}
	{
		FRVAttackDef A;
		A.Damage = 22.0f;
		A.Windup = 0.11f;
		A.Active = 0.10f;
		A.Recovery = 0.26f;
		A.ComboCancelStart = 0.10f;
		A.HitboxOffset = FVector(62.0f, 0.0f, 0.0f);
		A.HitboxSize = FVector(96.0f, 70.0f, 110.0f);
		A.Knockback = 150.0f;
		A.AdvanceSpeed = 220.0f;
		A.HitStop = 0.09f;
		Attacks.Add(A);
	}
}

const FRVAttackDef& URVWeaponComponent::GetAttackDef(int32 Index) const
{
	static const FRVAttackDef Fallback;
	if (!Attacks.IsValidIndex(Index))
	{
		return Fallback;
	}
	return Attacks[Index];
}

void URVWeaponComponent::QueueAttack()
{
	bAttackQueued = true;
}

void URVWeaponComponent::ResetWeapon()
{
	Phase = ERVWeaponPhase::Idle;
	ComboIndex = 0;
	PhaseTime = 0.0f;
	AttackBufferTimer = 0.0f;
	IdleTime = 0.0f;
	Accumulator = 0.0f;
	HitsThisSwing = 0;
	bAttackQueued = false;
	bHasAttacked = false;
	HitActors.Reset();
}

void URVWeaponComponent::TickComponent(float DeltaTime, ELevelTick TickType,
	FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (bSimulatedExternal)
	{
		return;
	}

	Accumulator = FMath::Min(Accumulator + DeltaTime, 0.25f);
	int32 Steps = 0;
	while (Accumulator >= RVWeaponFixedStep && Steps < 16)
	{
		StepFixed(RVWeaponFixedStep);
		Accumulator -= RVWeaponFixedStep;
		++Steps;
	}

	// 帧率高于 120 时一步没跑，攻击请求不能丢。
	if (Steps == 0 && bAttackQueued)
	{
		AttackBufferTimer = AttackBufferTime;
		bAttackQueued = false;
	}
}

void URVWeaponComponent::StepFixed(float Dt)
{
	if (Attacks.Num() == 0)
	{
		return;
	}

	if (bAttackQueued)
	{
		AttackBufferTimer = AttackBufferTime;
		bAttackQueued = false;
	}
	AttackBufferTimer = FMath::Max(0.0f, AttackBufferTimer - Dt);

	const FRVAttackDef& Def = Attacks[ComboIndex];

	switch (Phase)
	{
	case ERVWeaponPhase::Idle:
	{
		IdleTime += Dt;
		if (IdleTime > ComboResetTime)
		{
			ComboIndex = 0;
			bHasAttacked = false;
		}
		if (AttackBufferTimer > 0.0f)
		{
			AttackBufferTimer = 0.0f;
			// 第一次出手必须是第 0 段，不能是"上一段 +1"。
			const int32 Next = bHasAttacked ? ((ComboIndex + 1) % Attacks.Num()) : 0;
			StartAttack(Next);
		}
		break;
	}
	case ERVWeaponPhase::Windup:
	{
		PhaseTime += Dt;
		if (Def.AdvanceSpeed > 0.0f && GetOwner())
		{
			GetOwner()->AddActorWorldOffset(
				FVector(static_cast<float>(GetOwnerFacing()) * Def.AdvanceSpeed * AdvanceScale * Dt, 0.0f, 0.0f), true);
		}
		if (PhaseTime >= Def.Windup)
		{
			EnterPhase(ERVWeaponPhase::Active);
		}
		break;
	}
	case ERVWeaponPhase::Active:
	{
		PhaseTime += Dt;
		if (Def.AdvanceSpeed > 0.0f && GetOwner())
		{
			GetOwner()->AddActorWorldOffset(
				FVector(static_cast<float>(GetOwnerFacing()) * Def.AdvanceSpeed * AdvanceScale * Dt, 0.0f, 0.0f), true);
		}
		DoHitQuery();
		if (PhaseTime >= Def.Active)
		{
			EnterPhase(ERVWeaponPhase::Recovery);
		}
		break;
	}
	case ERVWeaponPhase::Recovery:
	{
		PhaseTime += Dt;
		// 后摇可以被下一段取消，但要等过 ComboCancelStart，否则就是瞎按连发。
		if (AttackBufferTimer > 0.0f && PhaseTime >= Def.ComboCancelStart)
		{
			AttackBufferTimer = 0.0f;
			StartAttack((ComboIndex + 1) % Attacks.Num());
		}
		else if (PhaseTime >= Def.Recovery)
		{
			EnterPhase(ERVWeaponPhase::Idle);
		}
		break;
	}
	default:
		break;
	}
}

void URVWeaponComponent::StartAttack(int32 Index)
{
	if (!Attacks.IsValidIndex(Index))
	{
		return;
	}
	ComboIndex = Index;
	HitsThisSwing = 0;
	bHasAttacked = true;
	HitActors.Reset();
	IdleTime = 0.0f;
	EnterPhase(ERVWeaponPhase::Windup);
}

void URVWeaponComponent::EnterPhase(ERVWeaponPhase NewPhase)
{
	Phase = NewPhase;
	PhaseTime = 0.0f;
}

void URVWeaponComponent::SetAttackDefs(const TArray<FRVAttackDef>& InDefs)
{
	Attacks = InDefs;
	ResetWeapon();
}

int32 URVWeaponComponent::GetOwnerFacing() const
{
	if (const ARVPlayerChar* Player = Cast<ARVPlayerChar>(GetOwner()))
	{
		if (Player->Move)
		{
			return Player->Move->GetFacing();
		}
	}
	// 敌人也复用这个组件：任何带移动组件的 Pawn 都能给出朝向
	if (const APawn* PawnOwner = Cast<APawn>(GetOwner()))
	{
		if (const URVMovementComponent* OwnerMove = PawnOwner->FindComponentByClass<URVMovementComponent>())
		{
			return OwnerMove->GetFacing();
		}
	}
	return 1;
}

int32 URVWeaponComponent::GetOwnerTeam() const
{
	if (const IRVDamageable* Damageable = Cast<IRVDamageable>(GetOwner()))
	{
		return Damageable->GetTeam();
	}
	return 1;
}

void URVWeaponComponent::DoHitQuery()
{
	UWorld* World = GetWorld();
	AActor* Owner = GetOwner();
	if (!World || !Owner || !Attacks.IsValidIndex(ComboIndex))
	{
		return;
	}

	const FRVAttackDef& Def = Attacks[ComboIndex];
	if (Def.bNoMeleeHitbox)
	{
		// 远程出手：这一段没有近战判定框
		return;
	}
	const int32 Facing = GetOwnerFacing();
	const int32 OwnerTeam = GetOwnerTeam();
	const FVector Center = Owner->GetActorLocation()
		+ FVector(static_cast<float>(Facing) * Def.HitboxOffset.X, Def.HitboxOffset.Y, Def.HitboxOffset.Z);
	const FCollisionShape Shape = FCollisionShape::MakeBox(Def.HitboxSize * 0.5f);

	FCollisionQueryParams Params(SCENE_QUERY_STAT(RVWeaponSwing), false, Owner);
	TArray<FOverlapResult> Overlaps;
	if (!World->OverlapMultiByChannel(Overlaps, Center, FQuat::Identity, ECC_Pawn, Shape, Params))
	{
		return;
	}

	for (const FOverlapResult& Overlap : Overlaps)
	{
		AActor* Other = Overlap.GetActor();
		if (!Other || Other == Owner)
		{
			continue;
		}
		if (HitActors.Contains(TWeakObjectPtr<AActor>(Other)))
		{
			continue;
		}

		IRVDamageable* Target = Cast<IRVDamageable>(Other);
		if (!Target || !Target->IsAlive())
		{
			continue;
		}
		// 不打自己人
		if (Target->GetTeam() == OwnerTeam)
		{
			continue;
		}

		// 先登记再结算：同一次挥击里同一目标只吃一下。
		HitActors.Add(Other);
		++HitsThisSwing;

		FRVHitInfo Info;
		Info.Damage = Def.Damage;
		Info.Knockback = Def.Knockback;
		Info.Dir = Facing;
		Info.SourceLocation = Owner->GetActorLocation();
		Info.HitStop = Def.HitStop;
		Info.bCrit = (ComboIndex == Attacks.Num() - 1);
		Target->ReceiveHit(Info);

		// 打击火花：打在目标身上偏朝向一侧，方向跟着挥击方向走
		RVFx::Sparks(World,
			Other->GetActorLocation() + FVector(static_cast<float>(-Facing) * 20.0f, 0.0f, 20.0f),
			static_cast<float>(Facing), 4);
	}
}
