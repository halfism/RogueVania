#pragma once

#include "CoreMinimal.h"

enum class ERVWeaponPhase : uint8
{
	Idle,
	Windup,   // 前摇：不判定，可被翻滚取消
	Active,   // 判定窗口
	Recovery  // 后摇：可被下一段攻击取消
};

/** 一段攻击的全部数据。三段连击就是三个 FRVAttackDef。 */
struct FRVAttackDef
{
	float Damage = 10.0f;
	float Windup = 0.06f;
	float Active = 0.06f;
	float Recovery = 0.18f;

	/** 进入后摇多久之后允许接下一段（太早接会变成瞎按）。 */
	float ComboCancelStart = 0.04f;

	/** 判定框中心相对角色（+X 为面朝方向）。 */
	FVector HitboxOffset = FVector(55.0f, 0.0f, 0.0f);
	FVector HitboxSize = FVector(70.0f, 60.0f, 90.0f);

	float Knockback = 60.0f;

	/** 判定期间的向前位移速度（uu/s），给一点前冲感。 */
	float AdvanceSpeed = 0.0f;

	/** 命中顿帧时长（真实秒）。 */
	float HitStop = 0.05f;

	/**
	 * 只出手不判定：远程敌人用。Active 窗口里不做 Overlap 判定，
	 * 伤害完全交给投射物（由 ARVEnemy 在进入 Active 的那一刻生成）。
	 */
	bool bNoMeleeHitbox = false;
};

struct FRVHitInfo
{
	float Damage = 10.0f;
	float Knockback = 60.0f;
	int32 Dir = 1;
	FVector SourceLocation = FVector::ZeroVector;
	float HitStop = 0.05f;
	bool bCrit = false;
};

/** 飘字。M2 用它做受击反馈，M5 起也承担"捡到细胞 +N"和"解锁成功"的提示。 */
struct FRVDamageNumber
{
	FVector World = FVector::ZeroVector;
	float Value = 0.0f;
	float Age = 0.0f;
	bool bCrit = false;

	/**
	 * 拾取/解锁类飘字：金色，且固定 0.5s 就消失。
	 * 不新开一个结构，是因为 HUD 的飘字池已经按"位置 + 数值 + 年龄"统一管理，
	 * 加一个 bool 比再维护一套并行的池便宜得多。
	 */
	bool bPickup = false;
};
