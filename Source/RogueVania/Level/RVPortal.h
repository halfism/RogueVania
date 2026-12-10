#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "RVPortal.generated.h"

class UStaticMeshComponent;
class UMaterialInstanceDynamic;
class ARVPlayerChar;

/**
 * 终点传送门（B7）。
 *
 * 之前"通关"是走出终点房右边缘 40uu —— 一个看不见的墙。现在有了门：
 * 走进 70uu 内自动传送（不需要按 F，传送门是走进去就走的），视觉上
 * 三层同心发光矩形做漩涡，奇偶层反向缩放，读起来像在转。
 *
 * 无碰撞：门框如果是实体，会把玩家挡在门外 40uu 处，反而让判定变得别扭。
 */
UCLASS()
class ROGUEVANIA_API ARVPortal : public AActor
{
	GENERATED_BODY()

public:
	ARVPortal();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	/** 触发半径（uu）。比门洞窄 10uu，走到门框里侧才算"进去"。 */
	static constexpr float TriggerRadius = 70.0f;

	bool IsPlayerInside(const ARVPlayerChar* Player) const;
	void SetActive(bool bInActive);
	bool IsActive() const { return bActive; }

	/** 探针：部件数。 */
	int32 GetPartCount() const { return 8; }

	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<UStaticMeshComponent> FrameL;

	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<UStaticMeshComponent> FrameR;

	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<UStaticMeshComponent> FrameTop;

	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<UStaticMeshComponent> FrameBase;

	/** 三层漩涡：外紫 / 中青 / 内白。加色叠起来中心才是亮的。 */
	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<UStaticMeshComponent> SwirlOuter;

	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<UStaticMeshComponent> SwirlMid;

	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<UStaticMeshComponent> SwirlInner;

	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<UStaticMeshComponent> Halo;

private:
	bool bActive = true;
	float AnimTime = 0.0f;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> SwirlMIDs[3];
};
