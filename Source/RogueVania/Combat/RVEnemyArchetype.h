#pragma once

#include "Combat/RVCombatTypes.h"
#include "CoreMinimal.h"

/**
 * 敌人兵种。B4 把「长什么样」和「怎么打」收进同一张表：
 * 骨架 spec、挂件 spec、感知/移动参数、一段攻击数据、是否远程。
 * ARVEnemy 本身不再写死任何数值，BeginPlay 只按表填。
 */
enum class ERVEnemyArchetype : uint8
{
	Charger = 0,   // 近战冲锋兵：红、驼背、棍棒
	Thrower = 1,   // 远程投掷兵：青、瘦高、背包、扔石块
	Shield = 2,    // 盾兵：钢蓝、宽体、塔盾
	Count = 3
};

struct FRVEnemyArchetype
{
	const TCHAR* DisplayName = TEXT("?");

	/** 身体骨架 spec（Content/Art/<Name>.json）。 */
	const TCHAR* BodySpec = nullptr;

	/** 挂件 spec（武器/盾/手里攥着的石块）。nullptr = 不挂。 */
	const TCHAR* AttachSpec = nullptr;
	/** 挂在哪个部件上（近侧手 armR / 远侧手 armL）。 */
	FName AttachPart = TEXT("armR");
	/** 挂点相对该部件枢轴的偏移。副手物件要用 −Y 拉到相机这一侧。 */
	FVector AttachOffset = FVector::ZeroVector;

	float MaxHealth = 30.0f;
	float DetectRange = 820.0f;
	float LoseRange = 1500.0f;
	/** 进了这个距离就站定出手（近战=挥砍距离，远程=投掷距离）。 */
	float AttackRange = 165.0f;
	float PatrolHalfWidth = 320.0f;
	/** 水平最高速倍率。 */
	float SpeedScale = 1.0f;

	FRVAttackDef Attack;

	/** 远程：Active 起点生成投射物，近战判定框关掉。 */
	bool bRanged = false;
	float ProjectileSpeed = 900.0f;
	float ProjectileDamage = 8.0f;
	const TCHAR* ProjectileSpec = nullptr;

	/**
	 * 死亡掉几个细胞（M5）。
	 * 越难打掉得越多：盾兵正面免伤、要绕后，所以 3；冲锋兵贴脸就能砍死，1。
	 */
	int32 CellDrop = 1;
};

namespace RVEnemyArchetypes
{
	/** 越界按 Charger 返回，保证永远拿得到一份合法数据。 */
	const FRVEnemyArchetype& Get(ERVEnemyArchetype Archetype);

	/** 全部兵种，按 enum 顺序。 */
	const TArray<FRVEnemyArchetype>& All();

	/** 把命令行/调试用的字符串（charger/thrower/shield 或 0/1/2）解析成兵种。 */
	ERVEnemyArchetype Parse(const FString& Text);
}
