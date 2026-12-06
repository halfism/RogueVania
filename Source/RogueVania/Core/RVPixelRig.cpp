#include "Core/RVPixelRig.h"

#include "Camera/CameraTypes.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Engine/Scene.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "RogueVania.h"

ARVPixelRig::ARVPixelRig()
{
	PrimaryActorTick.bCanEverTick = true;
	// 相机必须在所有移动完成后再吸附，否则会晚一帧。
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;

	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Root->SetMobility(EComponentMobility::Movable);
	RootComponent = Root;

	Capture = CreateDefaultSubobject<USceneCaptureComponent2D>(TEXT("Capture"));
	Capture->SetupAttachment(Root);
	Capture->SetMobility(EComponentMobility::Movable);
	// 组件的前方是 +X，yaw=90 让它朝 +Y：横版镜头看进屏幕。
	Capture->SetRelativeRotation(FRotator(0.0f, 90.0f, 0.0f));
	Capture->bCaptureEveryFrame = true;
	Capture->bCaptureOnMovement = true;
	Capture->CaptureSource = ESceneCaptureSource::SCS_FinalColorLDR;
}

void ARVPixelRig::BeginPlay()
{
	Super::BeginPlay();
	SetupRig();
	SetFocusPoint(FVector::ZeroVector);
}

void ARVPixelRig::SetupRig()
{
	RenderTarget = UKismetRenderingLibrary::CreateRenderTarget2D(
		this,
		InternalWidth,
		InternalHeight,
		ETextureRenderTargetFormat::RTF_RGBA8,
		FLinearColor::Black,
		false);

	if (!RenderTarget)
	{
		UE_LOG(LogRV, Error, TEXT("[RV] RenderTarget creation failed"));
		return;
	}

	// 最近邻：这是「像素」两个字的全部技术含量所在。
	RenderTarget->Filter = TF_Nearest;
	RenderTarget->AddressX = TA_Clamp;
	RenderTarget->AddressY = TA_Clamp;
	RenderTarget->bAutoGenerateMips = false;

	Capture->TextureTarget = RenderTarget;
	Capture->ProjectionType = ECameraProjectionMode::Orthographic;
	Capture->OrthoWidth = GetOrthoWidthUU();
	// 5.8 的裁剪面由 OrthoWidth 推出来（bAutoCalculateOrthoPlanes）。
	// 但 bUpdateOrthoPlanes 会每帧挪视点，横版镜头一挪就是全屏抖，必须关掉。
	Capture->bAutoCalculateOrthoPlanes = true;
	Capture->bUpdateOrthoPlanes = false;
	Capture->bEnableOrthographicTiling = false;

	FEngineShowFlags& SF = Capture->ShowFlags;
	SF.SetAntiAliasing(false);
	SF.SetTemporalAA(false);
	SF.SetBloom(false);
	SF.SetMotionBlur(false);
	SF.SetDepthOfField(false);
	SF.SetLensFlares(false);
	SF.SetVignette(false);
	SF.SetScreenSpaceReflections(false);
	SF.SetAmbientOcclusion(false);
	SF.SetEyeAdaptation(false);
	SF.SetAtmosphere(false);
	SF.SetFog(false);
	// 关掉电影色调曲线：像素画的调色板要「写什么色就是什么色」。
	// 开着的时候 ACES 的暗部 toe 会把次要通道压成 0（实测线性 0.016 → 输出 0），
	// 高光段又会把饱和色冲淡（线性 0.80/0.19/0.21 → sRGB 220/128/131 的粉色），
	// 调色板根本没法按目标色值写。关掉之后输出 = sRGB(线性)，反推是精确的。
	SF.SetTonemapper(false);

	FPostProcessSettings& PP = Capture->PostProcessSettings;
	PP.bOverride_BloomIntensity = true;
	PP.BloomIntensity = 0.0f;
	PP.bOverride_MotionBlurAmount = true;
	PP.MotionBlurAmount = 0.0f;
	PP.bOverride_VignetteIntensity = true;
	PP.VignetteIntensity = 0.0f;
	PP.bOverride_AutoExposureMethod = true;
	PP.AutoExposureMethod = EAutoExposureMethod::AEM_Manual;
	PP.bOverride_AutoExposureBias = true;
	PP.AutoExposureBias = 0.0f;

	UE_LOG(LogRV, Display, TEXT("[RV] PixelRig ready: RT %dx%d, ortho %.0fuu, %.2fuu/px"),
		InternalWidth, InternalHeight, GetOrthoWidthUU(), UUPerPixel);
}

FVector ARVPixelRig::QuantizeToPixelGrid(const FVector& WorldLocation) const
{
	const float G = FMath::Max(UUPerPixel, 0.001f);
	return FVector(
		FMath::GridSnap(WorldLocation.X, G),
		FMath::GridSnap(WorldLocation.Y, G),
		FMath::GridSnap(WorldLocation.Z, G));
}

void ARVPixelRig::SetFocusPoint(const FVector& WorldFocus)
{
	FocusPoint = WorldFocus;
	bFocusValid = true;
}

void ARVPixelRig::SnapToFocus()
{
	if (!bFocusValid)
	{
		return;
	}
	const FVector QuantizedFocus = QuantizeToPixelGrid(FocusPoint);
	SetActorLocation(QuantizedFocus + FVector(0.0f, -CameraDistance, 0.0f));
}

void ARVPixelRig::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	SnapToFocus();
}
