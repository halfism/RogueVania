#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "RVChest.generated.h"

class UStaticMeshComponent;
class UMaterialInstanceDynamic;
class URVProgression;
class ARVPlayerChar;

/**
 * 宝箱（B7）。
 *
 * 两种形态共用一个类：
 *   LockCost == 0 —— 普通箱，走近按 F 直接开，掉 Cells 个细胞。
 *   LockCost  > 0 —— 封印箱，先花 Cells 买不下来的 LockCost 个**本轮**细胞开锁，再按 F 开箱，
 *                    里面给更多（小赌：花 8 换 12）。锁着的时候盖子上有一道暗红封印条。
 *
 * 为什么开锁花 RunCells 而不是 BankCells：局内的诱惑应该动"还没带回去的钱"，
 * 这样"开不开这个箱子"才是真正的风险决策（开了就得活着走出去才划算）。
 *
 * 视觉两态：关门=木箱压盖、铁箍、无光；开门=盖上抬 + 箱内金光 + 光晕。
 * 全部方块拼，无贴图无碰撞（不能挡住跑动，也不能改 M3 的碰撞 box 数）。
 */
UCLASS()
class ROGUEVANIA_API ARVChest : public AActor
{
	GENERATED_BODY()

public:
	ARVChest();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	/** 交互半径（uu）。 */
	static constexpr float InteractRadius = 120.0f;

	/** 生成后调用：箱子里的细胞数、开锁价（0 = 不锁）。 */
	void InitChest(int32 InCells, int32 InLockCost);

	bool IsPlayerInRange(const ARVPlayerChar* Player) const;
	FString GetPrompt(const URVProgression* Progression, FLinearColor& OutColor) const;
	bool Interact(URVProgression* Progression, ARVPlayerChar* Player);

	/** 直接开箱（跳过按 F 的那一步，开锁价也忽略）—— 探针与演示用。 */
	void Open();

	bool IsOpened() const { return bOpened; }
	bool IsLocked() const { return LockCost > 0 && !bUnlocked; }
	int32 GetCells() const { return Cells; }
	int32 GetLockCost() const { return LockCost; }
	/** 探针：部件数。 */
	int32 GetPartCount() const { return 7; }

	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<UStaticMeshComponent> Body;

	/** 盖子：开启后上抬并略微后移（不做真铰链旋转 —— 480x270 下 12° 的转角读不出来，只会像歪了）。 */
	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<UStaticMeshComponent> Lid;

	/** 横向铁腰带。不做两根竖箍：10uu 宽的竖条在 480x270 下只会变成两道灰线，读不出"木箱"。 */
	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<UStaticMeshComponent> Band;

	/** 箱内金光：关门时藏在盖下，开门才露出来。平涂材质。 */
	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<UStaticMeshComponent> Core;

	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<UStaticMeshComponent> Halo;

	/** 封印：一横一竖搭成十字。单根竖条太容易看成"箱子上的红贴纸"。 */
	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<UStaticMeshComponent> SealH;

	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<UStaticMeshComponent> SealV;

private:
	void RefreshVisual();

	int32 Cells = 5;
	int32 LockCost = 0;
	bool bUnlocked = true;
	bool bOpened = false;
	float AnimTime = 0.0f;
	/** 0..1 开盖进度，用来做 0.25s 的抬盖插值。 */
	float OpenAlpha = 0.0f;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> BodyMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> CoreMID;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> HaloMID;
};
