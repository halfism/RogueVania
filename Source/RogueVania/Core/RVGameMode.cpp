#include "Core/RVGameMode.h"

#include "Components/SceneCaptureComponent2D.h"
#include "Core/RVHUD.h"
#include "Core/RVPixelRig.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/TextureRenderTarget.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "GameFramework/DefaultPawn.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "RogueVania.h"
#include "TimerManager.h"
#include "UnrealClient.h"

namespace
{
	/** 屏幕上某种主色的包围盒，用来把「多少像素」量出来。 */
	struct FRVBBox
	{
		int32 MinX = TNumericLimits<int32>::Max();
		int32 MinY = TNumericLimits<int32>::Max();
		int32 MaxX = -1;
		int32 MaxY = -1;

		bool IsValid() const { return MaxX >= MinX && MaxY >= MinY; }
		int32 Width() const { return IsValid() ? (MaxX - MinX + 1) : 0; }
		int32 Height() const { return IsValid() ? (MaxY - MinY + 1) : 0; }
	};

	/**
	 * 扫一遍像素，量出「某个通道明显压过另外两个通道」的区域。
	 * 阈值按 2 倍关系判，能容忍色调映射带来的通道串扰。
	 */
	void MeasureChannel(const TArray<FColor>& Pixels, int32 W, int32 H, int32 Channel, FRVBBox& Out)
	{
		for (int32 Y = 0; Y < H; ++Y)
		{
			for (int32 X = 0; X < W; ++X)
			{
				const FColor C = Pixels[Y * W + X];
				const int32 Values[3] = { C.R, C.G, C.B };
				const int32 Dominant = Values[Channel];
				if (Dominant < 100)
				{
					continue;
				}
				if (Values[(Channel + 1) % 3] * 2 > Dominant)
				{
					continue;
				}
				if (Values[(Channel + 2) % 3] * 2 > Dominant)
				{
					continue;
				}
				Out.MinX = FMath::Min(Out.MinX, X);
				Out.MinY = FMath::Min(Out.MinY, Y);
				Out.MaxX = FMath::Max(Out.MaxX, X);
				Out.MaxY = FMath::Max(Out.MaxY, Y);
			}
		}
	}
}

ARVGameMode::ARVGameMode()
{
	PlayerControllerClass = APlayerController::StaticClass();
	DefaultPawnClass = ADefaultPawn::StaticClass();
	HUDClass = ARVHUD::StaticClass();
}

void ARVGameMode::BeginPlay()
{
	Super::BeginPlay();

	BuildM0Scene();

	if (!FParse::Param(FCommandLine::Get(), TEXT("rvprobe")))
	{
		return;
	}

	// 抓一帧要等渲染线程真的采过一次，1.5s 足够稳。
	FTimerHandle HProbe;
	FTimerHandle HShot;
	FTimerHandle HQuit;
	GetWorldTimerManager().SetTimer(HProbe, this, &ARVGameMode::RunProbe, 1.5f, false);
	GetWorldTimerManager().SetTimer(HShot, this, &ARVGameMode::TakeShot, 2.0f, false);
	GetWorldTimerManager().SetTimer(HQuit, this, &ARVGameMode::DoQuit, 3.5f, false);
}

void ARVGameMode::BuildM0Scene()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	PixelRig = World->SpawnActor<ARVPixelRig>(ARVPixelRig::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator);
	if (PixelRig)
	{
		// 焦点抬高 500，让 z=0 的物品落在画面内而不是压着下边缘。
		PixelRig->SetFocusPoint(FVector(0.0f, 0.0f, 500.0f));
	}

	// 三个尺寸标杆：200uu / 400uu / 100uu，应当分别是 50 / 100 / 25 像素。
	SpawnTestBox(FVector(0.0f, 0.0f, 100.0f), 200.0f, FLinearColor(1.0f, 0.0f, 0.0f));
	SpawnTestBox(FVector(-500.0f, 0.0f, 200.0f), 400.0f, FLinearColor(0.0f, 0.0f, 1.0f));
	SpawnTestBox(FVector(600.0f, 0.0f, 50.0f), 100.0f, FLinearColor(0.0f, 1.0f, 0.0f));

	// 玩家相机在这里只是占位，真正的画面来自 SceneCapture。
	if (APlayerController* PC = World->GetFirstPlayerController())
	{
		if (APawn* P = PC->GetPawn())
		{
			P->SetActorLocation(FVector(0.0f, -3000.0f, 500.0f));
			P->SetActorRotation(FRotator(0.0f, 90.0f, 0.0f));
		}
	}
}

void ARVGameMode::SpawnTestBox(const FVector& Center, float SizeUU, const FLinearColor& Tint)
{
	UWorld* World = GetWorld();
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (!World || !Cube)
	{
		return;
	}

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AStaticMeshActor* Actor = World->SpawnActor<AStaticMeshActor>(
		AStaticMeshActor::StaticClass(), Center, FRotator::ZeroRotator, Params);
	if (!Actor)
	{
		return;
	}

	Actor->SetMobility(EComponentMobility::Movable);
	UStaticMeshComponent* Mesh = Actor->GetStaticMeshComponent();
	Mesh->SetStaticMesh(Cube);
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetCastShadow(false);
	// 引擎基础 Cube 边长 100uu，所以缩放 = 目标尺寸 / 100。
	Mesh->SetWorldScale3D(FVector(SizeUU / 100.0f));
	Mesh->SetWorldLocation(Center);

	UMaterialInterface* BaseMat = LoadObject<UMaterialInterface>(
		nullptr, TEXT("/Game/Materials/M_RVFlat.M_RVFlat"));
	if (!BaseMat)
	{
		BaseMat = UMaterial::GetDefaultMaterial(MD_Surface);
	}

	if (UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(BaseMat, Actor))
	{
		MID->SetVectorParameterValue(TEXT("Tint"), Tint);
		// MID 由组件的 OverrideMaterials 持有，不会被 GC 收走。
		Mesh->SetMaterial(0, MID);
	}
}

void ARVGameMode::RunProbe()
{
	ProbePass = 0;
	ProbeFail = 0;

	ARVPixelRig* Rig = PixelRig;
	if (!Rig || !Rig->RenderTarget)
	{
		UE_LOG(LogRV, Error, TEXT("[RVPROBE] FAIL no-rig"));
		ProbeSummary = TEXT("RVPROBE_FAIL no-rig");
		ProbeFail = 1;
		return;
	}

	UTextureRenderTarget2D* RT = Rig->RenderTarget;

	auto Check = [this](bool bOk, const FString& Name, const FString& Detail)
	{
		if (bOk)
		{
			++ProbePass;
			UE_LOG(LogRV, Display, TEXT("[RVPROBE] PASS %s  %s"), *Name, *Detail);
		}
		else
		{
			++ProbeFail;
			UE_LOG(LogRV, Error, TEXT("[RVPROBE] FAIL %s  %s"), *Name, *Detail);
		}
	};

	Check(RT->SizeX == Rig->InternalWidth && RT->SizeY == Rig->InternalHeight, TEXT("rt-size"),
		FString::Printf(TEXT("%dx%d"), RT->SizeX, RT->SizeY));

	Check(FMath::IsNearlyEqual(Rig->Capture->OrthoWidth, 1920.0f, 0.5f), TEXT("ortho-width-1920uu"),
		FString::Printf(TEXT("%.1f"), Rig->Capture->OrthoWidth));

	Check(RT->Filter == TF_Nearest, TEXT("rt-filter-nearest"),
		RT->Filter == TF_Nearest ? TEXT("TF_Nearest") : TEXT("NOT nearest"));

	// 相机量化：1.7 / -3.1 / 5.9 应当吸到 0 / -4 / 4。
	const FVector Q = Rig->QuantizeToPixelGrid(FVector(1.7f, -3.1f, 5.9f));
	Check(Q.Equals(FVector(0.0f, -4.0f, 4.0f), 0.01f), TEXT("camera-quantize-4uu"),
		FString::Printf(TEXT("(%.1f, %.1f, %.1f)"), Q.X, Q.Y, Q.Z));

	FTextureRenderTargetResource* Res = RT->GameThread_GetRenderTargetResource();
	TArray<FColor> Pixels;
	if (!Res || !Res->ReadPixels(Pixels) || Pixels.Num() != RT->SizeX * RT->SizeY)
	{
		Check(false, TEXT("pixel-readback"), FString::Printf(TEXT("got %d px"), Pixels.Num()));
	}
	else
	{
		FRVBBox Red;
		FRVBBox Green;
		FRVBBox Blue;
		MeasureChannel(Pixels, RT->SizeX, RT->SizeY, 0, Red);
		MeasureChannel(Pixels, RT->SizeX, RT->SizeY, 1, Green);
		MeasureChannel(Pixels, RT->SizeX, RT->SizeY, 2, Blue);

		Check(FMath::Abs(Red.Width() - 50) <= 1 && FMath::Abs(Red.Height() - 50) <= 1,
			TEXT("200uu-shows-50px"), FString::Printf(TEXT("%dx%d"), Red.Width(), Red.Height()));
		Check(FMath::Abs(Blue.Width() - 100) <= 1 && FMath::Abs(Blue.Height() - 100) <= 1,
			TEXT("400uu-shows-100px"), FString::Printf(TEXT("%dx%d"), Blue.Width(), Blue.Height()));
		Check(FMath::Abs(Green.Width() - 25) <= 1 && FMath::Abs(Green.Height() - 25) <= 1,
			TEXT("100uu-shows-25px"), FString::Printf(TEXT("%dx%d"), Green.Width(), Green.Height()));
	}

	ProbeSummary = FString::Printf(TEXT("probe pass=%d fail=%d"), ProbePass, ProbeFail);
	if (ProbeFail == 0)
	{
		UE_LOG(LogRV, Display, TEXT("RVPROBE_OK pass=%d"), ProbePass);
	}
	else
	{
		UE_LOG(LogRV, Error, TEXT("RVPROBE_FAIL pass=%d fail=%d"), ProbePass, ProbeFail);
	}
}

void ARVGameMode::TakeShot()
{
	FScreenshotRequest::RequestScreenshot(
		FPaths::ProjectSavedDir() / TEXT("M0_Pixel.png"), false, false);
	UE_LOG(LogRV, Display, TEXT("[RVPROBE] screenshot requested"));
}

void ARVGameMode::DoQuit()
{
	UE_LOG(LogRV, Display, TEXT("RV_EXIT_BEGIN"));
	UKismetSystemLibrary::QuitGame(this, GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr,
		EQuitPreference::Quit, false);
}
