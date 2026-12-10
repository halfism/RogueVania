#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "RVProgression.generated.h"

class URVSaveGame;

/**
 * 解锁项。
 *
 * 为什么 id 用 FName 而不是枚举：存档里的字符串能跨版本活下来（枚举重排会让老存档解错项），
 * 而且 B7 的商店/宝箱要解锁的东西会越来越多，字符串表加一条就行。
 */
namespace RVUnlock
{
	/** 二段跳（对应计划里的"蜘蛛符文"支线的最小验证）。 */
	FName DoubleJump();
	/** 最大生命 +25。 */
	FName MaxHealth();

	/** 价格（细胞）。未知 id 返回 MAX_int32。 */
	int32 GetCost(FName Id);

	/** HUD 单行提示：用点阵字形能画出来的 ASCII 大写。 */
	FString GetLabel(FName Id);

	/** 全部可解锁项，顺序即解锁台从左到右的顺序。 */
	const TArray<FName>& All();
}

/**
 * 一局的临时进度 + 一份永久存档。
 *
 * 两层细胞：
 *   RunCells  —— 本轮捡的。死亡归零，**这是 roguelite 的全部压力来源**。
 *   BankCells —— 已存进枢纽的，只能花不能捡。
 * 落盘时机：Deposit()（存活走到终点/回枢纽）与 TryUnlock()；死亡只记 RunsPlayed 不写细胞。
 */
UCLASS()
class ROGUEVANIA_API URVProgression : public UObject
{
	GENERATED_BODY()

public:
	/** SlotName 为空则用正式槽。探针必须传 ProbeSlot。 */
	void Init(const FString& InSlotName);

	bool Load();
	bool Save();

	/** 探针用：清空存档并立刻写盘。 */
	void ResetStorage();

	int32 GetRunCells() const { return RunCells; }
	int32 GetBankCells() const;
	int32 GetRunsPlayed() const;
	int32 GetBestRunCells() const;
	int32 GetTotalEarned() const { return TotalEarned; }

	/** 捡到细胞。 */
	void AddRunCells(int32 Amount);

	/**
	 * 局内消费（B7：宝箱开锁、商店购物）。
	 * 从 RunCells 扣 —— 花的是"这一轮还没带回去的"，所以买完就得更小心别死。
	 * 不够返回 false 且不动任何状态，原因写进 LastFailReason。
	 */
	bool SpendRunCells(int32 Amount);

	/** 死亡：本轮细胞清空，RunsPlayed +1，BestRunCells 更新，写盘。 */
	void OnDeath();

	/** 回枢纽结算：本轮细胞存进 bank，写盘。返回存入的数量。 */
	int32 Deposit();

	bool IsUnlocked(FName Id) const;

	/**
	 * 花 bank 细胞解锁。
	 * 失败条件：未知 id / 已解锁 / 细胞不足 —— 三种都不改任何状态（探针要能区分）。
	 */
	bool TryUnlock(FName Id);

	/** 上一次尝试失败的原因，HUD 提示用。 */
	const FString& GetLastFailReason() const { return LastFailReason; }

	URVSaveGame* GetSave() const { return SaveData; }
	const FString& GetSlotName() const { return SlotName; }

private:
	UPROPERTY(Transient)
	TObjectPtr<URVSaveGame> SaveData;

	FString SlotName;
	int32 RunCells = 0;

	/** 本轮累计捡到多少（不算消费），用于 BestRunCells。 */
	int32 TotalEarned = 0;

	FString LastFailReason;
};
