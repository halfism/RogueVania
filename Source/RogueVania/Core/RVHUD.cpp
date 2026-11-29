#include "Core/RVHUD.h"

#include "Core/RVGameMode.h"
#include "Core/RVPixelRig.h"
#include "Engine/Canvas.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Kismet/GameplayStatics.h"
#include "RogueVania.h"

void ARVHUD::DrawHUD()
{
	Super::DrawHUD();

	if (!Canvas)
	{
		return;
	}

	ARVGameMode* GameMode = Cast<ARVGameMode>(UGameplayStatics::GetGameMode(this));
	ARVPixelRig* Rig = GameMode ? GameMode->PixelRig.Get() : nullptr;
	if (!Rig || !Rig->RenderTarget)
	{
		return;
	}

	// 整张 480x270 的 RT 铺满视口。BLEND_Opaque 会把原生分辨率的 3D 画面整个盖掉。
	DrawTexture(
		Rig->RenderTarget,
		0.0f, 0.0f,
		static_cast<float>(Canvas->SizeX), static_cast<float>(Canvas->SizeY),
		0.0f, 0.0f, 1.0f, 1.0f,
		FLinearColor::White,
		BLEND_Opaque);

	const float ScaleX = static_cast<float>(Canvas->SizeX) / static_cast<float>(Rig->InternalWidth);
	const bool bInteger = FMath::Abs(ScaleX - FMath::RoundToFloat(ScaleX)) < 0.001f;

	// 注意：这两行诊断文字是**原生分辨率**画的，不符合像素规则。
	// 真正的 HUD 要画进 RT 里（见计划文档 3.2）。M0 阶段留在这儿只是为了验收。
	static bool bLoggedViewport = false;
	if (!bLoggedViewport)
	{
		bLoggedViewport = true;
		UE_LOG(LogRV, Display, TEXT("[RV] viewport %dx%d, upscale x%.3f (%s)"),
			Canvas->SizeX, Canvas->SizeY, ScaleX,
			bInteger ? TEXT("integer") : TEXT("NON-INTEGER"));
	}

	DrawText(
		FString::Printf(TEXT("RT %dx%d -> %dx%d   upscale x%.3f  %s"),
			Rig->InternalWidth, Rig->InternalHeight, Canvas->SizeX, Canvas->SizeY,
			ScaleX, bInteger ? TEXT("[integer]") : TEXT("[NON-INTEGER]")),
		FLinearColor(0.55f, 0.85f, 0.95f),
		20.0f, 14.0f, nullptr, 1.3f, false);

	if (GameMode && !GameMode->ProbeSummary.IsEmpty())
	{
		const FLinearColor Color = (GameMode->ProbeFail == 0)
			? FLinearColor(0.25f, 1.0f, 0.35f)
			: FLinearColor(1.0f, 0.25f, 0.2f);
		DrawText(GameMode->ProbeSummary, Color, 20.0f, 44.0f, nullptr, 1.3f, false);
	}
}
