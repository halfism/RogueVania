#pragma once

#include "CoreMinimal.h"

/** 一条可在游戏内实时调整的参数。 */
struct FRVTunableEntry
{
	FString Name;   // 控制台名，配 F1 面板使用
	float Step = 1.0f;
	float (*Get)() = nullptr;
	void (*Set)(float) = nullptr;
};

namespace RVTune
{
	/** 全部可调参数（顺序即面板显示顺序）。 */
	const TArray<FRVTunableEntry>& Entries();

	float Speed();
	float Accel();
	float Decel();
	float Gravity();
	float MaxFallSpeed();
	float JumpVel();
	float JumpCut();
	float AirControl();
	float Coyote();
	float JumpBuffer();
	float RollTime();
	float RollDist();
	float RollInvStart();
	float RollInvEnd();
	float CamLookahead();

	// ---- F1 调参面板状态（纯开发期工具，全局单例即可）----
	extern bool bPanelVisible;
	extern int32 SelectedIndex;
	void SelectDelta(int32 Delta);
	void AdjustSelected(int32 Dir);
}
