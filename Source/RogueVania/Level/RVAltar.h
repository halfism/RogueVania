#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "RVAltar.generated.h"

class UStaticMeshComponent;
class UMaterialInstanceDynamic;
class URVProgression;
class ARVPlayerChar;

/**
 * 枢纽解锁台。
 *
 * 摆在起点房（本作的"枢纽"就是起点房）：一座台子绑定一个解锁项，
 * 玩家走近按 F 花 BankCells 买。买完晶石点亮、光晕亮起，效果立刻生效。
 *
 * 为什么不做成 UI 菜单：像素 roguelite 的枢纽应该是**可走动的地方**而不是一屏列表，
 * 而且 480x270 下画一列带价格与描述的菜单本来就挤。做成世界里的物件，
 * 玩家要"走过去、看一眼价格、按一下"，节奏更对，顺便给 B7 的商店/宝箱立了模板。
 */
UCLASS()
class ROGUEVANIA_API ARVAltar : public AActor
{
	GENERATED_BODY()

public:
	ARVAltar();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	/** 交互半径（uu）。比玩家胶囊宽一点，站在台前就能触发。 */
	static constexpr float InteractRadius = 130.0f;

	/** 生成后调用：绑定解锁项（id 见 RVUnlock）。 */
	void InitUnlock(FName InUnlockId);

	FName GetUnlockId() const { return UnlockId; }
	int32 GetCost() const;
	FString GetLabel() const;
	bool IsUnlocked() const;

	/** 玩家在交互范围内。 */
	bool IsPlayerInRange(const ARVPlayerChar* Player) const;

	/**
	 * 按 F 的那一下。
	 * 返回 true 表示这次真的买到了（调用方据此播放成功反馈）；
	 * 已解锁 / 细胞不足都返回 false，原因在 Progression->GetLastFailReason()。
	 */
	bool Interact(URVProgression* Progression, ARVPlayerChar* Player);

	/** 按存档状态刷新晶石颜色与光晕可见性。BeginPlay 与每次交互后都调。 */
	void RefreshVisual();

	/** 探针：部件数（底座/柱/晶石/光晕）。 */
	int32 GetPartCount() const { return 4; }

	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<UStaticMeshComponent> Base;

	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<UStaticMeshComponent> Pillar;

	/** 晶石：未解锁暗、已解锁亮。发光件，必须平涂材质。 */
	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<UStaticMeshComponent> Crystal;

	/** 光晕：只有已解锁才显示。 */
	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<UStaticMeshComponent> Halo;

private:
	FName UnlockId;
	float AnimTime = 0.0f;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> CrystalMID;
};
