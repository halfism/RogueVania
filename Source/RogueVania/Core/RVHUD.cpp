#include "Core/RVHUD.h"

#include "Combat/RVCombatTypes.h"
#include "Combat/RVEnemy.h"
#include "Combat/RVWeaponComponent.h"
#include "Core/RVGameMode.h"
#include "Core/RVGlyphs.h"
#include "Core/RVMovementComponent.h"
#include "Core/RVPixelRig.h"
#include "Core/RVPlayerChar.h"
#include "Core/RVTune.h"
#include "Core/RVTypes.h"
#include "Level/RVAltar.h"
#include "Save/RVProgression.h"
#include "Engine/Canvas.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "RogueVania.h"

namespace
{
	/** sRGB 0-255 -> 线性。HUD 不走 tonemapper，屏幕上就是 sRGB(线性)，色值可直接对表。 */
	FLinearColor Srgb(uint8 R, uint8 G, uint8 B, float A = 1.0f)
	{
		auto Conv = [](uint8 V)
		{
			const float C = static_cast<float>(V) / 255.0f;
			return (C <= 0.04045f) ? C / 12.92f : FMath::Pow((C + 0.055f) / 1.055f, 2.4f);
		};
		return FLinearColor(Conv(R), Conv(G), Conv(B), A);
	}

	// ---- 调色板（sRGB 目标色）----
	const FLinearColor ColorFrame      = Srgb(10, 11, 16);
	const FLinearColor ColorBarBack    = Srgb(24, 24, 34);
	const FLinearColor ColorBarHp      = Srgb(206, 52, 46);
	const FLinearColor ColorBarLag     = Srgb(232, 168, 64);
	const FLinearColor ColorText       = Srgb(226, 232, 240);
	const FLinearColor ColorTextDim    = Srgb(120, 124, 136);
	const FLinearColor ColorEnemyBack  = Srgb(40, 22, 24);
	const FLinearColor ColorEnemyHp    = Srgb(198, 58, 50);
	const FLinearColor ColorSlotActive = Srgb(232, 168, 64);
	const FLinearColor ColorSlotLocked = Srgb(58, 62, 76);
	const FLinearColor ColorDigitDim   = Srgb(78, 84, 98);
	// M5：细胞
	const FLinearColor ColorCell       = Srgb(108, 255, 197);
	const FLinearColor ColorCellDim    = Srgb(46, 120, 92);
	const FLinearColor ColorBank       = Srgb(226, 186, 108);
	const FLinearColor ColorBankDim    = Srgb(112, 92, 54);
	const FLinearColor ColorDeath      = Srgb(198, 44, 40);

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

ARVHUD::ARVHUD()
{
	bCleanHud = FParse::Param(FCommandLine::Get(), TEXT("rvcleanhud"));
	bDebugHud = FParse::Param(FCommandLine::Get(), TEXT("rvdebug"));
}

void ARVHUD::DrawVignette(float ScaleX, float ScaleY)
{
	// 每级带宽 = 8 个内部像素（4uu/px 下是 32uu），共 5 级。
	// 宽度取内部像素的整数倍，才不会把像素网格切碎。
	const int32 Steps = 5;
	const int32 BandPx = 8;

	for (int32 i = 0; i < Steps; ++i)
	{
		// 越靠外越暗：最外一级 0.30，最内一级 0.06
		const float Alpha = 0.30f - 0.06f * static_cast<float>(i);
		const FLinearColor Color(0.0f, 0.0f, 0.0f, Alpha);
		const float Inset = static_cast<float>(i * BandPx);
		const float W = static_cast<float>(BandPx);

		// 上 / 下：整宽横带
		DrawRect(Color, 0.0f, Inset * ScaleY, Canvas->SizeX, W * ScaleY);
		DrawRect(Color, 0.0f, Canvas->SizeY - (Inset + W) * ScaleY, Canvas->SizeX, W * ScaleY);
		// 左 / 右：只补上下两条横带没盖到的中间段，避免四角叠两次变黑块
		const float MidY = (Inset + W) * ScaleY;
		const float MidH = Canvas->SizeY - 2.0f * MidY;
		if (MidH > 0.0f)
		{
			DrawRect(Color, Inset * ScaleX, MidY, W * ScaleX, MidH);
			DrawRect(Color, Canvas->SizeX - (Inset + W) * ScaleX, MidY, W * ScaleX, MidH);
		}
	}
}

bool ARVHUD::WorldToInternal(const ARVPixelRig* Rig, const FVector& World, FVector2D& Out) const
{
	if (!Rig || Rig->UUPerPixel <= 0.0f)
	{
		return false;
	}

	// 注意：不能用 AHUD::Project —— 那是玩家相机，画面来自 SceneCapture 正交相机。
	// 直接按像素管线的参数反算：屏幕中心 = 相机位置，1 内部像素 = UUPerPixel 个 uu。
	// +X 在屏幕左边（相机 yaw 90 看 +Y），所以是减法。
	const FVector Cam = Rig->GetActorLocation();
	const float IX = static_cast<float>(Rig->InternalWidth) * 0.5f
		- (World.X - Cam.X) / Rig->UUPerPixel;
	const float IY = static_cast<float>(Rig->InternalHeight) * 0.5f
		- (World.Z - Cam.Z) / Rig->UUPerPixel;

	Out = FVector2D(FMath::RoundToFloat(IX), FMath::RoundToFloat(IY));
	// 严格按可视范围裁：留余量的话，画面外敌人挨打会有一个孤立数字飘在屏幕边上
	return Out.X >= 0.0f && Out.X <= Rig->InternalWidth
		&& Out.Y >= 0.0f && Out.Y <= Rig->InternalHeight;
}

void ARVHUD::DrawPlayerBar(const ARVPlayerChar* Player, float Pixel)
{
	if (!Player)
	{
		return;
	}

	// 内部像素坐标 -> 屏幕。所有矩形都走这个口，保证边缘落在网格上。
	auto Rect = [this, Pixel](const FLinearColor& C, float X, float Y, float W, float H)
	{
		DrawRect(C, X * Pixel, Y * Pixel, W * Pixel, H * Pixel);
	};

	const float MaxHp = FMath::Max(1.0f, Player->GetMaxHealth());
	const float Hp = FMath::Clamp(Player->GetHealth(), 0.0f, MaxHp);
	const float Frac = Hp / MaxHp;

	// 延迟条：受击后以固定速度追上真实血量，掉血读得清"刚掉了多少"
	const float Dt = GetWorld() ? GetWorld()->GetDeltaSeconds() : (1.0f / 60.0f);
	HpLagFrac = (HpLagFrac > Frac) ? FMath::Max(Frac, HpLagFrac - Dt * 0.9f) : Frac;

	const float X0 = 10.0f;
	const float Y0 = 10.0f;
	const float BarW = 66.0f;
	const float BarH = 8.0f;

	Rect(ColorFrame, X0 - 1.0f, Y0 - 1.0f, BarW + 2.0f, BarH + 2.0f);
	Rect(ColorBarBack, X0, Y0, BarW, BarH);
	Rect(ColorBarLag, X0, Y0, FMath::RoundToFloat(BarW * HpLagFrac), BarH);
	Rect(ColorBarHp, X0, Y0, FMath::RoundToFloat(BarW * Frac), BarH);

	// 四等分刻度：压 1px 暗线，估比例不用数像素
	for (int32 i = 1; i < 4; ++i)
	{
		Rect(ColorBarBack, X0 + FMath::RoundToFloat(BarW * static_cast<float>(i) / 4.0f), Y0, 1.0f, BarH);
	}

	const FString Text = FString::Printf(TEXT("%d/%d"),
		FMath::RoundToInt(Hp), FMath::RoundToInt(MaxHp));
	RVGlyphs::Draw(this, Text, X0 + BarW + 6.0f, Y0 + 1.0f, Pixel, 1.0f, ColorText);
}

void ARVHUD::DrawWeaponSlots(const ARVPlayerChar* Player, float Pixel, float InternalH)
{
	// 现在只有一把武器，第二格留着当占位（能看出"以后会有副武器"）
	const float SlotSize = 20.0f;
	const float Gap = 4.0f;
	const float Y0 = InternalH - 10.0f - SlotSize;

	for (int32 i = 0; i < 2; ++i)
	{
		const float X = 10.0f + static_cast<float>(i) * (SlotSize + Gap);
		const bool bActive = (i == 0) && (Player && Player->Weapon);

		auto Rect = [this, Pixel](const FLinearColor& C, float RX, float RY, float RW, float RH)
		{
			DrawRect(C, RX * Pixel, RY * Pixel, RW * Pixel, RH * Pixel);
		};

		Rect(ColorFrame, X - 1.0f, Y0 - 1.0f, SlotSize + 2.0f, SlotSize + 2.0f);
		Rect(bActive ? Srgb(30, 26, 20) : Srgb(18, 19, 26), X, Y0, SlotSize, SlotSize);
		Rect(bActive ? ColorSlotActive : ColorSlotLocked, X, Y0, SlotSize, 1.0f);

		const FString Label = FString::FromInt(i + 1);
		const float TW = static_cast<float>(RVGlyphs::Measure(Label)) * 2.0f;   // 2 倍字形
		RVGlyphs::Draw(this, Label,
			X + FMath::RoundToFloat((SlotSize - TW) * 0.5f),
			Y0 + 3.0f,
			Pixel,
			2.0f,
			bActive ? ColorText : ColorDigitDim);
	}
}

void ARVHUD::DrawEnemyBars(const ARVGameMode* GameMode, const ARVPixelRig* Rig, float Pixel)
{
	if (!GameMode)
	{
		return;
	}

	auto Rect = [this, Pixel](const FLinearColor& C, float X, float Y, float W, float H)
	{
		DrawRect(C, X * Pixel, Y * Pixel, W * Pixel, H * Pixel);
	};

	for (const TObjectPtr<ARVEnemy>& Enemy : GameMode->GetEnemies())
	{
		if (!IsValid(Enemy))
		{
			continue;
		}

		const float MaxHp = FMath::Max(1.0f, Enemy->GetMaxHealth());
		const float Hp = FMath::Clamp(Enemy->GetHealth(), 0.0f, MaxHp);
		if (Hp >= MaxHp - 0.01f)
		{
			continue;   // 满血不画：七八只敌人一起满屏血条就没法看了
		}

		FVector2D P;
		if (!WorldToInternal(Rig, Enemy->GetActorLocation() + FVector(0.0f, 0.0f, 105.0f), P))
		{
			continue;
		}

		const float W = 30.0f;
		const float H = 3.0f;
		const float X = P.X - W * 0.5f;
		Rect(ColorFrame, X - 1.0f, P.Y - 1.0f, W + 2.0f, H + 2.0f);
		Rect(ColorEnemyBack, X, P.Y, W, H);
		Rect(ColorEnemyHp, X, P.Y, FMath::RoundToFloat(W * (Hp / MaxHp)), H);
	}
}

void ARVHUD::DrawDamageNumbers(const ARVGameMode* GameMode, const ARVPixelRig* Rig, float Pixel)
{
	if (!GameMode)
	{
		return;
	}

	for (const FRVDamageNumber& Number : GameMode->DamageNumbers)
	{
		// 0.42s 后掉档次，0.62s 后消失 —— 两档颜色而不是 alpha 淡出：
		// 半透明会混出中间灰阶，像素统计的"无抗锯齿灰边"判据立刻失效。
		if (Number.Age > 0.62f)
		{
			continue;
		}
		const bool bDim = Number.Age > 0.42f;

		FVector2D P;
		const FVector World = Number.World + FVector(0.0f, 0.0f, Number.Age * 110.0f);
		if (!WorldToInternal(Rig, World, P))
		{
			continue;
		}

		const float GlyphPx = Number.bCrit ? 2.0f : 1.0f;
		const FString Text = Number.bPickup
			? FString::Printf(TEXT("+%d"), FMath::RoundToInt(Number.Value))
			: FString::Printf(TEXT("%d"), FMath::RoundToInt(Number.Value));
		const float TW = static_cast<float>(RVGlyphs::Measure(Text)) * GlyphPx;
		const float TH = static_cast<float>(RVGlyphs::GlyphH) * GlyphPx;

		FLinearColor Color;
		if (Number.bPickup)
		{
			// 拾取用金色，跟"打到人"的白色/暴击黄区分开：捡到东西必须是好消息的颜色。
			Color = bDim ? Srgb(112, 84, 34) : Srgb(255, 206, 120);
		}
		else if (Number.bCrit)
		{
			Color = bDim ? Srgb(120, 96, 40) : Srgb(255, 206, 72);
		}
		else
		{
			Color = bDim ? ColorTextDim : Srgb(255, 255, 255);
		}

		RVGlyphs::Draw(this, Text,
			FMath::RoundToFloat(P.X - TW * 0.5f),
			FMath::RoundToFloat(P.Y - TH - 4.0f),
			Pixel,
			GlyphPx,
			Color);
	}
}

void ARVHUD::DrawCellsCounter(const ARVGameMode* GameMode, float Pixel, float InternalW)
{
	const URVProgression* Prog = GameMode ? GameMode->GetProgression() : nullptr;
	if (!Prog)
	{
		return;
	}

	auto Rect = [this, Pixel](const FLinearColor& C, float X, float Y, float W, float H)
	{
		DrawRect(C, X * Pixel, Y * Pixel, W * Pixel, H * Pixel);
	};

	// 右对齐到内部像素宽的边缘：每行总宽随位数变化，所以先量再摆。
	const float RightX = InternalW - 10.0f;

	auto DrawRow = [&](const FString& Label, int32 Value, float Y,
		const FLinearColor& IconColor, const FLinearColor& NumColor, const FLinearColor& LabelColor)
	{
		const FString Num = FString::FromInt(FMath::Max(0, Value));
		const float IconW = 6.0f;
		const float Gap = 3.0f;
		const float LabelW = static_cast<float>(RVGlyphs::Measure(Label));
		const float NumW = static_cast<float>(RVGlyphs::Measure(Num));
		float X = RightX - (IconW + Gap + LabelW + Gap + NumW);

		// 图标：一块 6x6 的实心色块（细胞=青绿 / 存款=金），比画图形更抗糊
		Rect(IconColor, X, Y + 1.0f, IconW, 6.0f);
		X += IconW + Gap;
		RVGlyphs::Draw(this, Label, X, Y, Pixel, 1.0f, LabelColor);
		X += LabelW + Gap;
		RVGlyphs::Draw(this, Num, X, Y, Pixel, 1.0f, NumColor);
	};

	// RUN 在上、BANK 在下：本轮数字变化频繁，放近视线中心那一侧
	DrawRow(TEXT("RUN"), Prog->GetRunCells(), 10.0f, ColorCell, ColorCell, ColorCellDim);
	DrawRow(TEXT("BANK"), Prog->GetBankCells(), 20.0f, ColorBank, ColorBank, ColorBankDim);
}

void ARVHUD::DrawDeathBanner(const ARVGameMode* GameMode, float Pixel, float InternalW, float InternalH)
{
	if (!GameMode || !GameMode->IsDeathPending())
	{
		return;
	}

	const float TitleScale = 2.0f;
	const FString Title = TEXT("YOU DIED");
	const float TW = static_cast<float>(RVGlyphs::Measure(Title)) * TitleScale;
	const float TH = static_cast<float>(RVGlyphs::GlyphH) * TitleScale;
	const float CenterY = InternalH * 0.40f;

	RVGlyphs::Draw(this, Title,
		FMath::RoundToFloat((InternalW - TW) * 0.5f),
		FMath::RoundToFloat(CenterY - TH * 0.5f),
		Pixel, TitleScale, ColorDeath);

	const int32 Lost = GameMode->GetDeathLostCells();
	if (Lost > 0)
	{
		const FString Sub = FString::Printf(TEXT("-%d CELLS"), Lost);
		const float SW = static_cast<float>(RVGlyphs::Measure(Sub));
		RVGlyphs::Draw(this, Sub,
			FMath::RoundToFloat((InternalW - SW) * 0.5f),
			FMath::RoundToFloat(CenterY + TH * 0.5f + 10.0f),
			Pixel, 1.0f, ColorCellDim);
	}
}

void ARVHUD::DrawInteractPrompt(const ARVGameMode* GameMode, float Pixel, float InternalW, float InternalH)
{
	if (!GameMode || GameMode->IsDeathPending())
	{
		return;
	}

	const ARVAltar* Altar = GameMode->GetPromptAltar();
	if (!Altar)
	{
		return;
	}

	auto Rect = [this, Pixel](const FLinearColor& C, float X, float Y, float W, float H)
	{
		DrawRect(C, X * Pixel, Y * Pixel, W * Pixel, H * Pixel);
	};

	const URVProgression* Prog = GameMode->GetProgression();
	const int32 Bank = Prog ? Prog->GetBankCells() : 0;
	const bool bOwned = Altar->IsUnlocked();
	const int32 Cost = Altar->GetCost();

	FString Text;
	FLinearColor TextColor = ColorText;
	if (bOwned)
	{
		Text = FString::Printf(TEXT("%s  OWNED"), *Altar->GetLabel());
		TextColor = ColorSlotActive;
	}
	else
	{
		Text = FString::Printf(TEXT("%s  %d"), *Altar->GetLabel(), Cost);
		// 买不起就压暗：不用再画一行 "NEED"，480x270 下多一行字就把画面塞满了
		TextColor = (Bank >= Cost) ? ColorText : ColorTextDim;
	}

	const float KeySize = 14.0f;
	const float Gap = 5.0f;
	const float TextW = static_cast<float>(RVGlyphs::Measure(Text));
	const float TotalW = KeySize + Gap + TextW;
	const float X = FMath::RoundToFloat((InternalW - TotalW) * 0.5f);
	const float Y = FMath::RoundToFloat(InternalH - 30.0f);

	// 键帽：外框 + 内底 + 居中的 F
	Rect(ColorFrame, X - 1.0f, Y - 1.0f, KeySize + 2.0f, KeySize + 2.0f);
	Rect(Srgb(28, 30, 40), X, Y, KeySize, KeySize);
	RVGlyphs::Draw(this, TEXT("F"),
		FMath::RoundToFloat(X + (KeySize - 5.0f) * 0.5f),
		FMath::RoundToFloat(Y + (KeySize - 7.0f) * 0.5f),
		Pixel, 1.0f, ColorText);

	RVGlyphs::Draw(this, Text, X + KeySize + Gap, Y + 3.0f, Pixel, 1.0f, TextColor);
}

void ARVHUD::DrawDebugOverlay(float ScaleX, bool bInteger)
{
	static bool bLoggedViewport = false;
	if (!bLoggedViewport)
	{
		bLoggedViewport = true;
		UE_LOG(LogRV, Display, TEXT("[RV] viewport %dx%d, upscale x%.3f (%s)"),
			Canvas->SizeX, Canvas->SizeY, ScaleX, bInteger ? TEXT("integer") : TEXT("NON-INTEGER"));
	}

	const FLinearColor HeadColor(0.55f, 0.85f, 0.95f);
	const FLinearColor DimColor(0.62f, 0.66f, 0.72f);

	ARVGameMode* GameMode = Cast<ARVGameMode>(UGameplayStatics::GetGameMode(this));
	ARVPixelRig* Rig = GameMode ? GameMode->PixelRig.Get() : nullptr;

	// 从血条下沿（屏幕 72px）往下起排：调试文字压住血条会看不清血量
	const float TopY = 84.0f;

	DrawText(
		FString::Printf(TEXT("RT %dx%d -> %dx%d  x%.3f %s"),
			Rig ? Rig->InternalWidth : 0, Rig ? Rig->InternalHeight : 0,
			Canvas->SizeX, Canvas->SizeY, ScaleX, bInteger ? TEXT("[integer]") : TEXT("[NON-INTEGER]")),
		HeadColor, 20.0f, TopY, nullptr, 1.05f, false);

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
		DrawText(Line, DimColor, 20.0f, TopY + 21.0f, nullptr, 1.05f, false);

		if (Player->Weapon)
		{
			URVWeaponComponent* Wp = Player->Weapon;
			const FString WLine = FString::Printf(
				TEXT("weapon %s  combo %d/%d  hits-this-swing %d  hitstop %.2f"),
				*PhaseName(Wp->GetPhase()), Wp->GetComboIndex() + 1, Wp->GetAttackCount(),
				Wp->GetHitsThisSwing(), GameMode ? GameMode->HitStopRemaining : 0.0f);
			DrawText(WLine, DimColor, 20.0f, TopY + 38.0f, nullptr, 1.05f, false);
		}

		const FString HpLine = FString::Printf(TEXT("HP %.0f / %.0f   enemies %d   invuln %d"),
			Player->GetHealth(), Player->GetMaxHealth(), GameMode ? GameMode->GetEnemyCount() : 0,
			Player->IsInvulnerable() ? 1 : 0);
		DrawText(HpLine, DimColor, 20.0f, TopY + 56.0f, nullptr, 1.05f, false);
	}

	if (GameMode && !GameMode->ProbeSummary.IsEmpty())
	{
		const FLinearColor Color = (GameMode->ProbeFail == 0)
			? FLinearColor(0.25f, 1.0f, 0.35f)
			: FLinearColor(1.0f, 0.25f, 0.2f);
		DrawText(GameMode->ProbeSummary, Color, 20.0f, TopY + 74.0f, nullptr, 1.15f, false);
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
	float Y = TopY + 126.0f;   // 探针摘要在 TopY+74，中间留一行空隙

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
	const float ScaleY = static_cast<float>(Canvas->SizeY) / static_cast<float>(Rig->InternalHeight);
	const bool bInteger = FMath::Abs(ScaleX - FMath::RoundToFloat(ScaleX)) < 0.001f;

	// 暗角压在画面上、HUD 下面。
	DrawVignette(ScaleX, ScaleY);

	// -rvcleanhud：截图只要画面本身，连正式 HUD 也不画。
	if (bCleanHud)
	{
		return;
	}

	// 所有 HUD 元素都按内部像素布局，用 ScaleX 当倍率（保持方形像素）
	const float Pixel = ScaleX;
	const float InternalH = static_cast<float>(Rig->InternalHeight);

	if (ARVPlayerChar* Player = Cast<ARVPlayerChar>(GetOwningPawn()))
	{
		DrawPlayerBar(Player, Pixel);
		DrawWeaponSlots(Player, Pixel, InternalH);
	}

	DrawEnemyBars(GameMode, Rig, Pixel);
	DrawDamageNumbers(GameMode, Rig, Pixel);
	DrawCellsCounter(GameMode, Pixel, static_cast<float>(Rig->InternalWidth));
	DrawInteractPrompt(GameMode, Pixel, static_cast<float>(Rig->InternalWidth), InternalH);
	DrawDeathBanner(GameMode, Pixel, static_cast<float>(Rig->InternalWidth), InternalH);

	if (bDebugHud)
	{
		DrawDebugOverlay(ScaleX, bInteger);
	}
}
