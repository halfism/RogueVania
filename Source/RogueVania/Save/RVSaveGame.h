#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "RVSaveGame.generated.h"

/**
 * 唯一一份存档（计划 §4.6：细胞余额 / 已解锁 / 通关次数）。
 *
 * **只在「回枢纽结算」与「花钱解锁」两个时机落盘**，跑图途中一律不写 ——
 * 否则中途退出（Alt+F4）等于把本轮捡的细胞白送进存档，死亡惩罚形同虚设。
 */
UCLASS()
class ROGUEVANIA_API URVSaveGame : public USaveGame
{
	GENERATED_BODY()

public:
	/** 正式存档槽。 */
	static const TCHAR* DefaultSlot;
	/** 探针专用槽：-rvm5probe 读写它，绝不碰玩家真实存档。 */
	static const TCHAR* ProbeSlot;

	/** 已存进枢纽的细胞（可花）。 */
	UPROPERTY()
	int32 BankCells = 0;

	/** 累计死亡次数（本轮结束一次 +1）。 */
	UPROPERTY()
	int32 RunsPlayed = 0;

	/** 单轮最多捡到多少细胞（纯展示，给玩家一个"上次更好"的锚点）。 */
	UPROPERTY()
	int32 BestRunCells = 0;

	/** 已解锁项 id，见 RVUnlock 命名空间。 */
	UPROPERTY()
	TArray<FName> Unlocked;

	/** 存档结构版本。字段布局变了就 +1，读档时按版本做兼容。 */
	UPROPERTY()
	int32 Version = 1;

	bool IsUnlocked(FName Id) const { return Unlocked.Contains(Id); }

	/** 重复解锁返回 false（已经有的不重复进数组）。 */
	bool AddUnlock(FName Id)
	{
		if (Id.IsNone() || Unlocked.Contains(Id))
		{
			return false;
		}
		Unlocked.Add(Id);
		return true;
	}
};
