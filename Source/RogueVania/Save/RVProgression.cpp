#include "Save/RVProgression.h"

#include "Save/RVSaveGame.h"
#include "Kismet/GameplayStatics.h"
#include "RogueVania.h"

namespace
{
	/** 解锁项参数表：id / 价格 / HUD 标签。 */
	struct FUnlockDef
	{
		const TCHAR* Id;
		int32 Cost;
		const TCHAR* Label;
	};

	// 价格定得比较低（首版只验证闭环，不调经济曲线）：
	// 一轮打下来大约能捡 20~40 细胞，所以第一件在 1~2 轮内就能买到，玩家能立刻看到"变强"。
	const FUnlockDef UnlockTable[] =
	{
		{ TEXT("unlock_double_jump"), 40, TEXT("DOUBLE JUMP") },
		{ TEXT("unlock_max_health"),  25, TEXT("MAX HP +25") },
	};

	const FUnlockDef* FindDef(FName Id)
	{
		for (const FUnlockDef& Def : UnlockTable)
		{
			if (Id == FName(Def.Id))
			{
				return &Def;
			}
		}
		return nullptr;
	}
}

namespace RVUnlock
{
	FName DoubleJump() { return FName(TEXT("unlock_double_jump")); }
	FName MaxHealth() { return FName(TEXT("unlock_max_health")); }

	int32 GetCost(FName Id)
	{
		const FUnlockDef* Def = FindDef(Id);
		return Def ? Def->Cost : MAX_int32;
	}

	FString GetLabel(FName Id)
	{
		const FUnlockDef* Def = FindDef(Id);
		return Def ? FString(Def->Label) : FString(TEXT("?"));
	}

	const TArray<FName>& All()
	{
		static const TArray<FName> Table = []()
		{
			TArray<FName> Out;
			for (const FUnlockDef& Def : UnlockTable)
			{
				Out.Add(FName(Def.Id));
			}
			return Out;
		}();
		return Table;
	}
}

void URVProgression::Init(const FString& InSlotName)
{
	SlotName = InSlotName.IsEmpty() ? FString(URVSaveGame::DefaultSlot) : InSlotName;
	RunCells = 0;
	TotalEarned = 0;
	LastFailReason.Reset();
	Load();
}

bool URVProgression::Load()
{
	if (SlotName.IsEmpty())
	{
		SlotName = URVSaveGame::DefaultSlot;
	}

	// 没有存档 = 新玩家，不是错误。给一份全零的默认档，别让上层到处判空。
	URVSaveGame* Loaded = Cast<URVSaveGame>(UGameplayStatics::LoadGameFromSlot(SlotName, 0));
	if (!Loaded)
	{
		Loaded = Cast<URVSaveGame>(UGameplayStatics::CreateSaveGameObject(URVSaveGame::StaticClass()));
		UE_LOG(LogRV, Display, TEXT("[RV] no save in slot '%s', starting fresh"), *SlotName);
	}

	SaveData = Loaded;
	return SaveData != nullptr;
}

bool URVProgression::Save()
{
	if (!SaveData)
	{
		return false;
	}
	const bool bOk = UGameplayStatics::SaveGameToSlot(SaveData, SlotName, 0);
	UE_LOG(LogRV, Verbose, TEXT("[RV] save slot '%s' ok=%d bank=%d unlocked=%d"),
		*SlotName, bOk ? 1 : 0, SaveData->BankCells, SaveData->Unlocked.Num());
	return bOk;
}

void URVProgression::ResetStorage()
{
	SaveData = Cast<URVSaveGame>(UGameplayStatics::CreateSaveGameObject(URVSaveGame::StaticClass()));
	RunCells = 0;
	TotalEarned = 0;
	LastFailReason.Reset();
	Save();
}

int32 URVProgression::GetBankCells() const
{
	return SaveData ? SaveData->BankCells : 0;
}

int32 URVProgression::GetRunsPlayed() const
{
	return SaveData ? SaveData->RunsPlayed : 0;
}

int32 URVProgression::GetBestRunCells() const
{
	return SaveData ? SaveData->BestRunCells : 0;
}

void URVProgression::AddRunCells(int32 Amount)
{
	if (Amount <= 0)
	{
		return;
	}
	RunCells += Amount;
	TotalEarned += Amount;
}

bool URVProgression::SpendRunCells(int32 Amount)
{
	if (Amount <= 0)
	{
		return true;
	}
	if (RunCells < Amount)
	{
		LastFailReason = TEXT("NEED CELLS");
		return false;
	}
	RunCells -= Amount;
	return true;
}

void URVProgression::OnDeath()
{
	// 这一行是 roguelite 的全部惩罚：本轮捡的全没了，但已经存进枢纽的不动。
	const int32 Lost = RunCells;
	RunCells = 0;
	if (SaveData)
	{
		++SaveData->RunsPlayed;
		SaveData->BestRunCells = FMath::Max(SaveData->BestRunCells, TotalEarned);
		// 死亡等于"回到枢纽"，所以这里落盘（只改统计，不改细胞）。
		Save();
	}
	UE_LOG(LogRV, Display, TEXT("[RV] died, lost %d cells, runs=%d"), Lost, GetRunsPlayed());
}

int32 URVProgression::Deposit()
{
	const int32 Amount = RunCells;
	if (Amount <= 0)
	{
		return 0;
	}
	RunCells = 0;
	if (SaveData)
	{
		SaveData->BankCells += Amount;
		SaveData->BestRunCells = FMath::Max(SaveData->BestRunCells, TotalEarned);
	}
	Save();
	UE_LOG(LogRV, Display, TEXT("[RV] deposited %d cells, bank=%d"), Amount, GetBankCells());
	return Amount;
}

bool URVProgression::IsUnlocked(FName Id) const
{
	return SaveData && SaveData->IsUnlocked(Id);
}

bool URVProgression::TryUnlock(FName Id)
{
	if (!SaveData)
	{
		LastFailReason = TEXT("NO SAVE");
		return false;
	}
	const FUnlockDef* Def = FindDef(Id);
	if (!Def)
	{
		LastFailReason = TEXT("UNKNOWN");
		return false;
	}
	if (SaveData->IsUnlocked(Id))
	{
		LastFailReason = TEXT("OWNED");
		return false;
	}
	if (SaveData->BankCells < Def->Cost)
	{
		LastFailReason = FString::Printf(TEXT("NEED %d"), Def->Cost - SaveData->BankCells);
		return false;
	}

	SaveData->BankCells -= Def->Cost;
	SaveData->AddUnlock(Id);
	Save();
	LastFailReason.Reset();
	UE_LOG(LogRV, Display, TEXT("[RV] unlocked %s for %d, bank left %d"),
		*Id.ToString(), Def->Cost, SaveData->BankCells);
	return true;
}
