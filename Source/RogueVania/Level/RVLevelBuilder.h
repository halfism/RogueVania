#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Level/RVLevelTypes.h"
#include "RVLevelBuilder.generated.h"

/**
 * 把「房间块 + 地格」翻译成几何体。
 *
 * 每行连续实心格合并成一个 box（14x10 的房间 387 格 -> 约 120 个 box），
 * 每个 box 是一个 AStaticMeshActor。
 *
 * 为什么不用 InstancedStaticMesh：实测在「正交 SceneCapture」下 ISM 完全不渲染
 * （碰撞在、包围盒也对，就是画不出来）。换成普通静态网格组件是验证过的路径，
 * 当前规模下多出来的绘制调用可以接受；等真的撞到性能墙再回来查 ISM 的正交裁剪路径。
 */
UCLASS()
class ROGUEVANIA_API ARVLevelBuilder : public AActor
{
	GENERATED_BODY()

public:
	ARVLevelBuilder();

	void BuildLevel(const FRVLevelLayout& Layout);
	void ClearLevel();

	int32 GetBoxCount() const { return Boxes.Num(); }

	/** 地形厚度（世界 Y 方向）。 */
	UPROPERTY(EditAnywhere, Category = "RV")
	float Depth = 240.0f;

private:
	void AddBox(const FVector& Center, const FVector& Size, bool bPlatform);
	void BuildRoom(const FRVRoomPlacement& Placement);
	void SpawnBackdrop(const FRVLevelLayout& Layout);

	UPROPERTY(Transient)
	TArray<TObjectPtr<AActor>> Boxes;

	UPROPERTY(Transient)
	TObjectPtr<class UStaticMesh> CubeMesh;

	UPROPERTY(Transient)
	TObjectPtr<class UMaterialInstanceDynamic> SolidMID;

	UPROPERTY(Transient)
	TObjectPtr<class UMaterialInstanceDynamic> PlatformMID;

	UPROPERTY(Transient)
	TObjectPtr<class UMaterialInstanceDynamic> BackdropMID;

	UPROPERTY(Transient)
	TObjectPtr<AActor> Backdrop;
};
