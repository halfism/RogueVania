#include "Combat/RVEnemyArchetype.h"

namespace
{
	FRVEnemyArchetype MakeCharger()
	{
		FRVEnemyArchetype A;
		A.DisplayName = TEXT("charger");
		A.BodySpec = TEXT("enemy_charger");
		A.AttachSpec = TEXT("weapon_club");
		A.AttachPart = TEXT("armR");
		// 握点比手臂末端高 6uu：棍棒顺着胳膊延伸，垂手待机时棍头才不至于插进地板
		A.AttachOffset = FVector(0.0f, 0.0f, -52.0f);
		A.MaxHealth = 30.0f;
		A.DetectRange = 820.0f;
		A.LoseRange = 1500.0f;
		A.AttackRange = 165.0f;
		A.PatrolHalfWidth = 320.0f;
		A.SpeedScale = 1.0f;

		// 抬手久、判定窗口长、收招慢：给玩家足够时间看懂并躲开。
		A.Attack.Damage = 8.0f;
		A.Attack.Windup = 0.36f;
		A.Attack.Active = 0.12f;
		A.Attack.Recovery = 0.48f;
		A.Attack.ComboCancelStart = 999.0f;   // 敌人不连段
		A.Attack.HitboxOffset = FVector(58.0f, 0.0f, 0.0f);
		A.Attack.HitboxSize = FVector(96.0f, 60.0f, 100.0f);
		A.Attack.Knockback = 240.0f;
		A.Attack.AdvanceSpeed = 0.0f;
		A.Attack.HitStop = 0.07f;
		A.CellDrop = 1;
		return A;
	}

	FRVEnemyArchetype MakeThrower()
	{
		FRVEnemyArchetype A;
		A.DisplayName = TEXT("thrower");
		A.BodySpec = TEXT("enemy_thrower");
		// 手里一直攥着一块石头：出手那一刻再生成一颗飞出去
		A.AttachSpec = TEXT("proj_rock");
		A.AttachPart = TEXT("armR");
		A.AttachOffset = FVector(0.0f, 0.0f, -62.0f);
		A.MaxHealth = 20.0f;
		A.DetectRange = 900.0f;
		A.LoseRange = 1600.0f;
		A.AttackRange = 620.0f;   // 远远地站定扔，不往脸上贴
		A.PatrolHalfWidth = 260.0f;
		A.SpeedScale = 0.8f;

		A.Attack.Damage = 0.0f;
		A.Attack.Windup = 0.50f;   // 举石过顶，前摇比近战更长
		A.Attack.Active = 0.10f;
		A.Attack.Recovery = 0.90f; // 扔完要重新掏石头
		A.Attack.ComboCancelStart = 999.0f;
		A.Attack.HitboxOffset = FVector(58.0f, 0.0f, 0.0f);
		A.Attack.HitboxSize = FVector(96.0f, 60.0f, 100.0f);
		A.Attack.Knockback = 0.0f;
		A.Attack.AdvanceSpeed = 0.0f;
		A.Attack.HitStop = 0.0f;
		A.Attack.bNoMeleeHitbox = true;

		A.bRanged = true;
		A.ProjectileSpeed = 900.0f;
		A.ProjectileDamage = 9.0f;
		A.ProjectileSpec = TEXT("proj_rock");
		A.CellDrop = 2;
		return A;
	}

	FRVEnemyArchetype MakeShield()
	{
		FRVEnemyArchetype A;
		A.DisplayName = TEXT("shield");
		A.BodySpec = TEXT("enemy_shield");
		A.AttachSpec = TEXT("weapon_tower_shield");
		A.AttachPart = TEXT("armL");
		// armL 在远离相机的一侧（y=+26），用 −Y 偏移把盾拉到相机这一侧，
		// 否则整面盾会被身体挡住。X 镜像不翻 Y，所以左右朝向都成立。
		A.AttachOffset = FVector(16.0f, -72.0f, -30.0f);
		A.MaxHealth = 55.0f;
		A.DetectRange = 700.0f;
		A.LoseRange = 1400.0f;
		A.AttackRange = 150.0f;
		A.PatrolHalfWidth = 220.0f;
		A.SpeedScale = 0.6f;

		A.Attack.Damage = 12.0f;
		A.Attack.Windup = 0.50f;
		A.Attack.Active = 0.14f;
		A.Attack.Recovery = 0.60f;
		A.Attack.ComboCancelStart = 999.0f;
		A.Attack.HitboxOffset = FVector(62.0f, 0.0f, 0.0f);
		A.Attack.HitboxSize = FVector(100.0f, 60.0f, 100.0f);
		A.Attack.Knockback = 300.0f;
		A.Attack.AdvanceSpeed = 0.0f;
		A.Attack.HitStop = 0.09f;
		A.CellDrop = 3;
		return A;
	}

	const TArray<FRVEnemyArchetype>& GetTable()
	{
		static const TArray<FRVEnemyArchetype> Table = {
			MakeCharger(), MakeThrower(), MakeShield()
		};
		return Table;
	}
}

namespace RVEnemyArchetypes
{
	const FRVEnemyArchetype& Get(ERVEnemyArchetype Archetype)
	{
		const TArray<FRVEnemyArchetype>& Table = GetTable();
		const int32 Index = static_cast<int32>(Archetype);
		return Table.IsValidIndex(Index) ? Table[Index] : Table[0];
	}

	const TArray<FRVEnemyArchetype>& All()
	{
		return GetTable();
	}

	ERVEnemyArchetype Parse(const FString& Text)
	{
		const FString Key = Text.ToLower();
		if (Key == TEXT("thrower") || Key == TEXT("1"))
		{
			return ERVEnemyArchetype::Thrower;
		}
		if (Key == TEXT("shield") || Key == TEXT("2"))
		{
			return ERVEnemyArchetype::Shield;
		}
		return ERVEnemyArchetype::Charger;
	}
}
