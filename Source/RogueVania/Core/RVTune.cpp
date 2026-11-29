#include "Core/RVTune.h"

#include "HAL/IConsoleManager.h"

// 全部参数都挂成 rv.* 控制台变量：游戏里按 ~ 就能改，改完立刻生效，
// 不用重启、不用重编译。M1 的目标就是把这 15 个数调到"手感对"。
static TAutoConsoleVariable<float> CVarSpeed(
	TEXT("rv.Speed"), 750.0f, TEXT("Ground run speed (uu/s). 750 = 7.5 m/s"), ECVF_Default);
static TAutoConsoleVariable<float> CVarAccel(
	TEXT("rv.Accel"), 6000.0f, TEXT("Horizontal acceleration (uu/s^2)"), ECVF_Default);
static TAutoConsoleVariable<float> CVarDecel(
	TEXT("rv.Decel"), 8000.0f, TEXT("Horizontal deceleration (uu/s^2)"), ECVF_Default);
static TAutoConsoleVariable<float> CVarGravity(
	TEXT("rv.Gravity"), 3000.0f, TEXT("Downward gravity (uu/s^2)"), ECVF_Default);
static TAutoConsoleVariable<float> CVarMaxFall(
	TEXT("rv.MaxFall"), 1800.0f, TEXT("Terminal fall speed (uu/s)"), ECVF_Default);
static TAutoConsoleVariable<float> CVarJumpVel(
	TEXT("rv.JumpVel"), 1030.0f, TEXT("Jump take-off speed (uu/s)"), ECVF_Default);
static TAutoConsoleVariable<float> CVarJumpCut(
	TEXT("rv.JumpCut"), 0.45f, TEXT("Vertical speed multiplier when jump is released early"), ECVF_Default);
static TAutoConsoleVariable<float> CVarAirControl(
	TEXT("rv.AirControl"), 0.85f, TEXT("Air acceleration scale"), ECVF_Default);
static TAutoConsoleVariable<float> CVarCoyote(
	TEXT("rv.Coyote"), 0.08f, TEXT("Coyote time after leaving a ledge (s)"), ECVF_Default);
static TAutoConsoleVariable<float> CVarJumpBuffer(
	TEXT("rv.JumpBuffer"), 0.12f, TEXT("Jump input buffer window (s)"), ECVF_Default);
static TAutoConsoleVariable<float> CVarRollTime(
	TEXT("rv.RollTime"), 0.35f, TEXT("Roll duration (s)"), ECVF_Default);
static TAutoConsoleVariable<float> CVarRollDist(
	TEXT("rv.RollDist"), 350.0f, TEXT("Roll travel distance (uu)"), ECVF_Default);
static TAutoConsoleVariable<float> CVarRollInvStart(
	TEXT("rv.RollInvStart"), 0.05f, TEXT("i-frame start inside roll (s)"), ECVF_Default);
static TAutoConsoleVariable<float> CVarRollInvEnd(
	TEXT("rv.RollInvEnd"), 0.28f, TEXT("i-frame end inside roll (s)"), ECVF_Default);
static TAutoConsoleVariable<float> CVarCamLookahead(
	TEXT("rv.CamLookahead"), 120.0f, TEXT("Camera lead in facing direction (uu)"), ECVF_Default);

namespace RVTune
{
	bool bPanelVisible = true;
	int32 SelectedIndex = 0;

	float Speed() { return CVarSpeed.GetValueOnGameThread(); }
	float Accel() { return CVarAccel.GetValueOnGameThread(); }
	float Decel() { return CVarDecel.GetValueOnGameThread(); }
	float Gravity() { return CVarGravity.GetValueOnGameThread(); }
	float MaxFallSpeed() { return CVarMaxFall.GetValueOnGameThread(); }
	float JumpVel() { return CVarJumpVel.GetValueOnGameThread(); }
	float JumpCut() { return CVarJumpCut.GetValueOnGameThread(); }
	float AirControl() { return CVarAirControl.GetValueOnGameThread(); }
	float Coyote() { return CVarCoyote.GetValueOnGameThread(); }
	float JumpBuffer() { return CVarJumpBuffer.GetValueOnGameThread(); }
	float RollTime() { return CVarRollTime.GetValueOnGameThread(); }
	float RollDist() { return CVarRollDist.GetValueOnGameThread(); }
	float RollInvStart() { return CVarRollInvStart.GetValueOnGameThread(); }
	float RollInvEnd() { return CVarRollInvEnd.GetValueOnGameThread(); }
	float CamLookahead() { return CVarCamLookahead.GetValueOnGameThread(); }

	const TArray<FRVTunableEntry>& Entries()
	{
		static const TArray<FRVTunableEntry> Table = {
			{ TEXT("rv.Speed"), 10.0f, &Speed, [](float V) { CVarSpeed->Set(V); } },
			{ TEXT("rv.Accel"), 250.0f, &Accel, [](float V) { CVarAccel->Set(V); } },
			{ TEXT("rv.Decel"), 250.0f, &Decel, [](float V) { CVarDecel->Set(V); } },
			{ TEXT("rv.Gravity"), 100.0f, &Gravity, [](float V) { CVarGravity->Set(V); } },
			{ TEXT("rv.MaxFall"), 50.0f, &MaxFallSpeed, [](float V) { CVarMaxFall->Set(V); } },
			{ TEXT("rv.JumpVel"), 20.0f, &JumpVel, [](float V) { CVarJumpVel->Set(V); } },
			{ TEXT("rv.JumpCut"), 0.05f, &JumpCut, [](float V) { CVarJumpCut->Set(V); } },
			{ TEXT("rv.AirControl"), 0.05f, &AirControl, [](float V) { CVarAirControl->Set(V); } },
			{ TEXT("rv.Coyote"), 0.01f, &Coyote, [](float V) { CVarCoyote->Set(V); } },
			{ TEXT("rv.JumpBuffer"), 0.01f, &JumpBuffer, [](float V) { CVarJumpBuffer->Set(V); } },
			{ TEXT("rv.RollTime"), 0.01f, &RollTime, [](float V) { CVarRollTime->Set(V); } },
			{ TEXT("rv.RollDist"), 10.0f, &RollDist, [](float V) { CVarRollDist->Set(V); } },
			{ TEXT("rv.RollInvStart"), 0.01f, &RollInvStart, [](float V) { CVarRollInvStart->Set(V); } },
			{ TEXT("rv.RollInvEnd"), 0.01f, &RollInvEnd, [](float V) { CVarRollInvEnd->Set(V); } },
			{ TEXT("rv.CamLookahead"), 10.0f, &CamLookahead, [](float V) { CVarCamLookahead->Set(V); } },
		};
		return Table;
	}

	void SelectDelta(int32 Delta)
	{
		const int32 N = Entries().Num();
		if (N <= 0)
		{
			return;
		}
		SelectedIndex = ((SelectedIndex + Delta) % N + N) % N;
	}

	void AdjustSelected(int32 Dir)
	{
		const TArray<FRVTunableEntry>& Table = Entries();
		if (!Table.IsValidIndex(SelectedIndex))
		{
			return;
		}
		const FRVTunableEntry& E = Table[SelectedIndex];
		const float Cur = E.Get ? E.Get() : 0.0f;
		const float Next = FMath::Max(0.0f, Cur + static_cast<float>(Dir) * E.Step);
		if (E.Set)
		{
			E.Set(Next);
		}
	}
}
