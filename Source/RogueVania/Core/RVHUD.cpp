#include "Core/RVHUD.h"

#include "Combat/RVCombatTypes.h"
#include "Combat/RVWeaponComponent.h"
#include "Core/RVGameMode.h"
#include "Core/RVMovementComponent.h"
#include "Core/RVPixelRig.h"
#include "Core/RVPlayerChar.h"
#include "Core/RVTune.h"
#include "Core/RVTypes.h"
#include "Engine/Canvas.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Kismet/GameplayStatics.h"
#include "RogueVania.h"

namespace
{
	FString MoveStateName(ERVMoveState S)
	{
		switch (S)
		{
		case ERVMoveState::Idle: return TEXT("Idle");
		case ERVMoveState::Run:  return TEXT("Run");
		case ERVMoveState::Jump: return TEXT("Jump");
		case ERVMoveState::Fall: return TEXT("Fall");
		case ERVMoveState::Roll: return TEXT("Roll");
		case ERVMoveState::Hurt: return TEXT("Hurt");
		case ERVMoveState::Dead: return TEXT("Dead");
		default: return TEXT("?");
		}
	}

	FString FormatValue(float V)
	{
		return V < 10.0f ? FString::Printf(TEXT("%.3f"), V) : FString::Printf(TEXT("%.1f"), V);
	}

	FString PhaseName(ERVWeaponPhase P)
	{
		switch (P)
		{
		case ERVWeaponPhase::Idle: return TEXT("idle");
		case ERVWeaponPhase::Windup: return TEXT("windup");
		case ERVWeaponPhase::Active: return TEXT("ACTIVE");
		case ERVWeaponPhase::Recovery: return TEXT("recover");
		default: return TEXT("?");
		}
	}
}

void ARVHUD::DrawHUD()
{
	Super::DrawHUD();

	if (!Canvas)
	{
		return;
	}

	ARVGameMode* GameMode = Cast<ARVGameMode>(UGameplayStatics::GetGameMode(this));
	ARVPixelRig* Rig = GameMode ? GameMode->PixelRig.Get() : nullptr;
	if (!Rig || !Rig->RenderTarget || Rig->InternalWidth <= 0)
	{
		return;
	}

	// 整张 480x270 的 RT 铺满视口，BLEND_Opaque 盖掉原生分辨率的 3D 画面。
	DrawTexture(
		Rig->RenderTarget,
		0.0f, 0.0f,
		static_cast<float>(Canvas->SizeX), static_cast<float>(Canvas->SizeY),
		0.0f, 0.0f, 1.0f, 1.0f,
		FLinearColor::White,
		BLEND_Opaque);

	const float ScaleX = static_cast<float>(Canvas->SizeX) / static_cast<float>(Rig->InternalWidth);
	const bool bInteger = FMath::Abs(ScaleX - FMath::RoundToFloat(ScaleX)) < 0.001f;

	static bool bLoggedViewport = false;
	if (!bLoggedViewport)
	{
		bLoggedViewport = true;
		UE_LOG(LogRV, Display, TEXT("[RV] viewport %dx%d, upscale x%.3f (%s)"),
			Canvas->SizeX, Canvas->SizeY, ScaleX, bInteger ? TEXT("integer") : TEXT("NON-INTEGER"));
	}

	const FLinearColor HeadColor(0.55f, 0.85f, 0.95f);
	const FLinearColor DimColor(0.62f, 0.66f, 0.72f);

	DrawText(
		FString::Printf(TEXT("RT %dx%d -> %dx%d  x%.3f %s"),
			Rig->InternalWidth, Rig->InternalHeight, Canvas->SizeX, Canvas->SizeY,
			ScaleX, bInteger ? TEXT("[integer]") : TEXT("[NON-INTEGER]")),
		HeadColor, 20.0f, 12.0f, nullptr, 1.15f, false);

	// ---- 角色状态 ----
	ARVPlayerChar* Player = Cast<ARVPlayerChar>(GetOwningPawn());
	if (Player && Player->Move)
	{
		URVMovementComponent* M = Player->Move;
		const FVector V = M->GetRVVelocity();
		const FString Line = FString::Printf(
			TEXT("%s  vx %.0f  vz %.0f  ground %d  coyote %.2f  buf %.2f  invuln %d"),
			*MoveStateName(M->GetMoveState()), V.X, V.Z,
			M->IsOnGround() ? 1 : 0, M->GetCoyoteTimer(), M->GetJumpBufferTimer(),
			M->IsInvulnerable() ? 1 : 0);
		DrawText(Line, DimColor, 20.0f, 33.0f, nullptr, 1.05f, false);

		if (Player->Weapon)
		{
			URVWeaponComponent* Wp = Player->Weapon;
			const FString WLine = FString::Printf(
				TEXT("weapon %s  combo %d/%d  hits-this-swing %d  hitstop %.2f"),
				*PhaseName(Wp->GetPhase()), Wp->GetComboIndex() + 1, Wp->GetAttackCount(),
				Wp->GetHitsThisSwing(), GameMode ? GameMode->HitStopRemaining : 0.0f);
			DrawText(WLine, DimColor, 20.0f, 50.0f, nullptr, 1.05f, false);
		}

		// 血条
		const float MaxHp = FMath::Max(1.0f, Player->GetMaxHealth());
		const float HpFrac = FMath::Clamp(Player->GetHealth() / MaxHp, 0.0f, 1.0f);
		DrawRect(FLinearColor(0.10f, 0.10f, 0.13f, 0.85f), 20.0f, 72.0f, 220.0f, 14.0f);
		DrawRect(FLinearColor(0.88f, 0.24f, 0.20f, 1.0f), 20.0f, 72.0f, 220.0f * HpFrac, 14.0f);
		const FString HpLine = FString::Printf(TEXT("HP %.0f / %.0f   enemies %d   invuln %d"),
			Player->GetHealth(), MaxHp, GameMode ? GameMode->GetEnemyCount() : 0,
			Player->IsInvulnerable() ? 1 : 0);
		DrawText(HpLine, DimColor, 250.0f, 70.0f, nullptr, 1.05f, false);
	}

	// ---- 伤害飘字 ----
	// 注意：不能用 AHUD::Project —— 那是玩家相机，而画面来自 SceneCapture 正交相机。
	// 这里直接用像素管线的参数反算：屏幕中心 = 相机位置，1 screen px = 1 uu（1920 视口下）。
	if (GameMode && Rig->InternalWidth > 0)
	{
		const float PxPerUU = static_cast<float>(Canvas->SizeX)
			/ (static_cast<float>(Rig->InternalWidth) * Rig->UUPerPixel);
		const float Grid = static_cast<float>(Canvas->SizeX) / static_cast<float>(Rig->InternalWidth);
		const FVector CamLoc = Rig->GetActorLocation();
		const float HalfW = static_cast<float>(Canvas->SizeX) * 0.5f;
		const float HalfH = static_cast<float>(Canvas->SizeY) * 0.5f;

		for (const FRVDamageNumber& Number : GameMode->DamageNumbers)
		{
			const FVector World = Number.World + FVector(0.0f, 0.0f, Number.Age * 110.0f);
			// +X 在屏幕左边（相机 yaw 90 看 +Y）
			const float SX = HalfW - (World.X - CamLoc.X) * PxPerUU;
			const float SY = HalfH - (World.Z - CamLoc.Z) * PxPerUU;
			if (SX < -120.0f || SX > static_cast<float>(Canvas->SizeX) + 120.0f)
			{
				continue;
			}

			const float Alpha = FMath::Clamp(1.0f - Number.Age / 0.75f, 0.0f, 1.0f);
			const FLinearColor Color = Number.bCrit
				? FLinearColor(1.0f, 0.82f, 0.18f, Alpha)
				: FLinearColor(1.0f, 1.0f, 1.0f, Alpha);
			const float Scale = Number.bCrit ? 1.8f : 1.3f;
			const float SnapX = FMath::RoundToFloat(SX / Grid) * Grid - 10.0f * Grid;
			const float SnapY = FMath::RoundToFloat(SY / Grid) * Grid - 26.0f * Grid;
			DrawText(FString::Printf(TEXT("%.0f"), Number.Value), Color, SnapX, SnapY, nullptr, Scale, false);
		}
	}

	if (GameMode && !GameMode->ProbeSummary.IsEmpty())
	{
		const FLinearColor Color = (GameMode->ProbeFail == 0)
			? FLinearColor(0.25f, 1.0f, 0.35f)
			: FLinearColor(1.0f, 0.25f, 0.2f);
		DrawText(GameMode->ProbeSummary, Color, 20.0f, 96.0f, nullptr, 1.15f, false);
	}

	// ---- F1 调参面板 ----
	if (!RVTune::bPanelVisible)
	{
		DrawText(TEXT("F1 panel   A/D move   Space jump   Shift roll"),
			DimColor, 20.0f, static_cast<float>(Canvas->SizeY) - 26.0f, nullptr, 1.0f, false);
		return;
	}

	const TArray<FRVTunableEntry>& Table = RVTune::Entries();
	const float LineH = 17.0f;
	float Y = 146.0f;

	DrawText(TEXT("--- rv.* live tuning  (Up/Down select, Left/Right adjust) ---"),
		HeadColor, 20.0f, Y - 20.0f, nullptr, 1.0f, false);

	for (int32 i = 0; i < Table.Num(); ++i)
	{
		const FRVTunableEntry& E = Table[i];
		const bool bSel = (i == RVTune::SelectedIndex);
		if (bSel)
		{
			DrawRect(FLinearColor(0.10f, 0.42f, 0.55f, 0.55f),
				14.0f, Y - 13.0f, 360.0f, 17.0f);
		}
		const FLinearColor Color = bSel ? FLinearColor(1.0f, 1.0f, 1.0f) : DimColor;
		DrawText(E.Name, Color, 22.0f, Y, nullptr, 1.0f, false);
		DrawText(FormatValue(E.Get ? E.Get() : 0.0f), Color, 230.0f, Y, nullptr, 1.0f, false);
		Y += LineH;
	}
}
