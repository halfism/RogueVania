#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Level/RVLevelTypes.h"
#include "RVLevelBuilder.generated.h"

class UStaticMesh;
class UMaterialInstanceDynamic;

/**
 * 把「房间块 + 地格」翻译成几何体。
 *
 * 每行连续实心格合并成一个 box（14x10 的房间 387 格 -> 约 120 个 box），
 * 每个 box 是一个 AStaticMeshActor。
 *
 * 为什么不用 InstancedStaticMesh：实测在「正交 SceneCapture」下 ISM 完全不渲染
 * （碰撞在、包围盒也对，就是画不出来）。换成普通静态网格组件是验证过的路径，
 * 当前规模下多出来的绘制调用可以接受；等真的撞到性能墙再回来查 ISM 的正交裁剪路径。
 *
 * B3 起分三类 actor：
 *   - `Boxes`  地形，有碰撞。box 数**必须**和 B3 之前一模一样（装饰件不许混进来）。
 *   - `Decos`  装饰 / 门框，**强制无碰撞**（M2 木桩挡路的教训）。
 *   - `ParallaxLayers` 背景视差层的父 actor，每帧按相机 X 平移。
 */
UCLASS()
class ROGUEVANIA_API ARVLevelBuilder : public AActor
{
	GENERATED_BODY()

public:
	ARVLevelBuilder();

	void BuildLevel(const FRVLevelLayout& Layout);
	void ClearLevel();

	/** 每帧喂相机 X（世界坐标），驱动背景视差层。偏移量会吸附到 4uu 像素网格。 */
	void UpdateParallax(float CameraX);

	int32 GetBoxCount() const { return Boxes.Num(); }
	int32 GetDecoCount() const { return Decos.Num(); }
	int32 GetGlowCount() const { return Glows.Num(); }
	int32 GetParallaxLayerCount() const { return ParallaxLayers.Num(); }
	/** 单向薄板数量（M6）。探针用它确认"薄板确实退出了 Pawn 通道"。 */
	int32 GetOneWayCount() const { return OneWayCount; }
	float GetParallaxFactor(int32 Index) const;
	/** 所有装饰/门框 actor 都必须是无碰撞。 */
	bool AllDecosNoCollision() const;

	/** 地形厚度（世界 Y 方向）。 */
	UPROPERTY(EditAnywhere, Category = "RV")
	float Depth = 240.0f;

private:
	void AddBox(const FVector& Center, const FVector& Size, UMaterialInstanceDynamic* MID,
		bool bOneWay = false);
	void AddDeco(const FVector& Center, const FVector& Size, UMaterialInstanceDynamic* MID,
		AActor* Parent = nullptr);
	/** 加色光晕：一块正对相机的薄板，材质自己算径向衰减。不进 Decos（探针按无碰撞统计装饰）。 */
	void AddGlow(const FVector& Center, const FVector& Size, const FLinearColor& Color, float Gain);
	UMaterialInstanceDynamic* MakeMID(const FLinearColor& Color);

	void BuildRoom(const FRVRoomPlacement& Placement);
	void SpawnBackdrop(const FRVLevelLayout& Layout);
	void SpawnDecorations(const FRVRoomChunk& Chunk, const FVector& RoomOrigin);
	void SpawnDoorFrames(const FRVRoomChunk& Chunk, const FVector& RoomOrigin);
	void SpawnParallax(const FRVLevelLayout& Layout);

	UPROPERTY(Transient)
	TArray<TObjectPtr<AActor>> Boxes;

	UPROPERTY(Transient)
	TArray<TObjectPtr<AActor>> Decos;

	/** 加色光晕板（无碰撞，不参与装饰统计）。 */
	UPROPERTY(Transient)
	TArray<TObjectPtr<AActor>> Glows;

	int32 OneWayCount = 0;

	UPROPERTY(Transient)
	TArray<TObjectPtr<AActor>> ParallaxLayers;

	TArray<float> ParallaxFactors;
	/** 每层父 actor 的原始 X（视差偏移是加在它上面的）。 */
	TArray<float> ParallaxBaseX;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMesh> CubeMesh;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> SurfaceMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> BodyMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> DeepMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> PlatformMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> BackdropMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> PipeMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> RubbleMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> ChainMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> FlameMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> DoorMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> FrameMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> FarMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> MidMID;

	UPROPERTY(Transient)
	TObjectPtr<AActor> Backdrop;

	/** -rvnodeco：关掉装饰与门框；-rvflat：地形退回单色。 */
	bool bNoDeco = false;
	bool bFlatTerrain = false;
};
