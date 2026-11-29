#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "RVPixelRig.generated.h"

class USceneCaptureComponent2D;
class UTextureRenderTarget2D;

/**
 * M0 的核心：把整个 3D 场景渲染到一张 480x270 的 RT 上，再由 HUD 最近邻放大到窗口。
 *
 * 为什么不用 r.ScreenPercentage：那样只有 3D 是低分辨率，UI 仍是原生分辨率，
 * 「像素块 + 锐利矢量文字」会割裂。走 RT 后 HUD 也画在同一张 480x270 的图上。
 */
UCLASS()
class ROGUEVANIA_API ARVPixelRig : public AActor
{
	GENERATED_BODY()

public:
	ARVPixelRig();

	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<USceneCaptureComponent2D> Capture;

	UPROPERTY(Transient)
	TObjectPtr<UTextureRenderTarget2D> RenderTarget;

	/** 内部渲染宽度（像素）。480 * 4 = 1920。 */
	UPROPERTY(EditAnywhere, Category = "RV|Pixel")
	int32 InternalWidth = 480;

	/** 内部渲染高度（像素）。270 * 4 = 1080。 */
	UPROPERTY(EditAnywhere, Category = "RV|Pixel")
	int32 InternalHeight = 270;

	/** 1 个像素等于多少 UE 单位。4uu/px => 角色 200uu 高 = 50px。 */
	UPROPERTY(EditAnywhere, Category = "RV|Pixel")
	float UUPerPixel = 4.0f;

	/** 相机离焦点多远（必须能被 UUPerPixel 整除，否则量化失效）。 */
	UPROPERTY(EditAnywhere, Category = "RV|Pixel")
	float CameraDistance = 2000.0f;

	/** 建 RT、绑相机、关掉所有会糊掉像素的特性。BeginPlay 自动调用一次。 */
	UFUNCTION(BlueprintCallable, Category = "RV")
	void SetupRig();

	/** 正交视野宽度（uu）= InternalWidth * UUPerPixel。 */
	UFUNCTION(BlueprintPure, Category = "RV")
	float GetOrthoWidthUU() const { return InternalWidth * UUPerPixel; }

	/** 把世界坐标吸附到像素网格。相机不做这个就会全屏亚像素抖动。 */
	UFUNCTION(BlueprintPure, Category = "RV")
	FVector QuantizeToPixelGrid(const FVector& WorldLocation) const;

	/** 设置镜头跟随的焦点（世界坐标）。默认原点。 */
	UFUNCTION(BlueprintCallable, Category = "RV")
	void SetFocusPoint(const FVector& WorldFocus);

	/** 立刻把相机吸附到焦点上。Tick 会调它，探针也直接调（不依赖帧序）。 */
	void SnapToFocus();

	virtual void Tick(float DeltaSeconds) override;

protected:
	virtual void BeginPlay() override;

private:
	FVector FocusPoint = FVector::ZeroVector;
	bool bFocusValid = false;
};
