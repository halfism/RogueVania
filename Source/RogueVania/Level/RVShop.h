#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "RVShop.generated.h"

class UStaticMeshComponent;
class UMaterialInstanceDynamic;
class URVProgression;
class ARVPlayerChar;

/**
 * 商店台（B7）。
 *
 * 三格货架，从便宜到贵：治疗 / 加血上限 / 移速。走"一格一件、按 F 买左起第一个没卖掉的"，
 * 不做三选一菜单 —— 480x270 摆不下价格与描述，而且"依次点亮"本身就是进度感。
 *
 * 花的是 RunCells（本轮还没带回枢纽的），所以买东西和"活着走出去"是对冲的，
 * 这是本作唯一的局内经济张力来源。
 */
UCLASS()
class ROGUEVANIA_API ARVShop : public AActor
{
	GENERATED_BODY()

public:
	ARVShop();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	static constexpr float InteractRadius = 140.0f;

	bool IsPlayerInRange(const ARVPlayerChar* Player) const;
	FString GetPrompt(const URVProgression* Progression, FLinearColor& OutColor) const;
	bool Interact(URVProgression* Progression, ARVPlayerChar* Player);

	/** 探针：还剩几件没卖。 */
	int32 GetUnsoldCount() const;
	int32 GetSoldCount() const;
	/** 探针：直接买第 Index 件（跳过"最近的"逻辑）。 */
	bool BuyIndex(int32 Index, URVProgression* Progression, ARVPlayerChar* Player);
	/** 探针：部件数。 */
	int32 GetPartCount() const { return 9; }

	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<UStaticMeshComponent> Base;

	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<UStaticMeshComponent> Top;

	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<UStaticMeshComponent> Tray[3];

	/** 三件商品：未售时是各自的主题色，卖掉后压成暗灰。 */
	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<UStaticMeshComponent> Goods[3];

	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<UStaticMeshComponent> Halo;

private:
	void RefreshVisual();
	const struct FRVShopItem* GetItem(int32 Index) const;

	bool bSold[3] = { false, false, false };
	float AnimTime = 0.0f;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> GoodsMID[3];

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> HaloMID;
};
