#pragma once

#include "Components/ActorComponent.h"
#include "CoreMinimal.h"
#include "RVBlobShadow.generated.h"

class UStaticMeshComponent;
class UMaterialInstanceDynamic;

/**
 * 脚下的 blob shadow：一块**不透明**深色薄片，每帧往下打一条射线贴到地面上。
 *
 * 为什么不用半透明：480x270 的低分辨率下半透明会糊成一片（DevPlan §3.2 坑 5），
 * 而且像素管线关掉了 TAA，混合出来的边缘不干净。
 *
 * 射线只查 WorldStatic 物体类型 —— 地形是 BlockAll（物体类型 WorldStatic），
 * 角色胶囊是 Pawn、装饰件无碰撞，都不该被影子"踩"上去。
 */
UCLASS(ClassGroup = (RV), meta = (BlueprintSpawnableComponent))
class ROGUEVANIA_API URVBlobShadowComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	URVBlobShadowComponent();

	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType,
		FActorComponentTickFunction* ThisTickFunction) override;

	bool HasGround() const { return bHasGround; }
	float GetGroundZ() const { return GroundZ; }

	UPROPERTY(EditAnywhere, Category = "RV")
	float ShadowWidth = 64.0f;

	UPROPERTY(EditAnywhere, Category = "RV")
	float ShadowHeight = 16.0f;

	/** 影子所在的世界 Y。必须在地形前表面之前（相机在 -Y），否则会被地形吃掉。 */
	UPROPERTY(EditAnywhere, Category = "RV")
	float ShadowY = -150.0f;

	UPROPERTY(EditAnywhere, Category = "RV")
	float MaxDrop = 1500.0f;

	/** 离地超过这个高度就不画影子。 */
	UPROPERTY(EditAnywhere, Category = "RV")
	float HideAbove = 900.0f;

private:
	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> Plate;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> MID;

	float GroundZ = 0.0f;
	bool bHasGround = false;
};
