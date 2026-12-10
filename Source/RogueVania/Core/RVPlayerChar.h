#pragma once

#include "CoreMinimal.h"
#include "Combat/RVDamageable.h"
#include "GameFramework/Pawn.h"
#include "RVPlayerChar.generated.h"

class UCapsuleComponent;
class UStaticMeshComponent;
class USceneComponent;
class URVMovementComponent;
class URVWeaponComponent;
class URVArtRigComponent;
class URVBlobShadowComponent;

UCLASS()
class ROGUEVANIA_API ARVPlayerChar : public APawn, public IRVDamageable
{
	GENERATED_BODY()

public:
	ARVPlayerChar();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	// IRVDamageable
	virtual void ReceiveHit(const FRVHitInfo& Info) override;
	virtual int32 GetTeam() const override { return 1; }
	virtual bool IsAlive() const override { return !bDead && Health > 0.0f; }

	float GetHealth() const { return Health; }
	float GetMaxHealth() const { return MaxHealth; }
	/** 翻滚无敌 + 受击后的短暂无敌。 */
	bool IsInvulnerable() const;
	FVector GetRespawnPoint() const { return RespawnPoint; }
	void SetRespawnPoint(const FVector& In) { RespawnPoint = In; }
	void ResetHealth();

	// ---- 死亡流程（M5）----
	/** 死亡中：停止移动与输入，等着 GameMode 把自己送回起点。 */
	bool IsDead() const { return bDead; }
	/** 真正进入死亡态（由 ReceiveHit 在血量归零时调用，探针也可直接调）。 */
	void Die();
	/** 在指定位置复活：满血、清无敌计时、恢复移动与输入。 */
	void ReviveAt(const FVector& Location);

	/** 解锁"最大生命 +25"时调用：上限与当前血量一起加，并补满。 */
	void AddMaxHealth(float Delta);

	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<UCapsuleComponent> Capsule;

	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<USceneComponent> VisualRoot;

	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<UStaticMeshComponent> Body;

	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<UStaticMeshComponent> Visor;

	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<URVMovementComponent> Move;

	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<URVWeaponComponent> Weapon;

	/** 部件化方块骨架：Content/Art/player.json */
	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<URVArtRigComponent> ArtRig;

	/** 脚下的 blob shadow。 */
	UPROPERTY(VisibleAnywhere, Category = "RV")
	TObjectPtr<URVBlobShadowComponent> BlobShadow;

	/** 探针接管输入时置 true，跳过键盘轮询与朝向更新。 */
	bool bSimulatedInput = false;

	/** 部件骨架建成功时置 true：朝向翻转改走 rig 的 X 镜像，VisualRoot 不再转 180°。 */
	bool bArtRigActive = false;

	/** 探针用：按固定步长推进无敌/闪白计时器。 */
	void StepTimers(float DeltaSeconds);

	/** 演出用：把手动无敌顶到至少这么多秒（截图摆拍时避免被围殴打成闪白剪影）。 */
	void SetInvulnerable(float Seconds);

	/**
	 * 表现层：起跳/落地尘土 + 翻滚残影。纯视觉，不改物理。
	 *
	 * 之所以用"上一帧状态快照"判断而不是监听移动组件的事件：
	 * 移动组件的 Tick 与角色 Tick 的先后顺序不稳定，事件会漏或重。
	 * 快照法两种顺序都对 —— 只要求"状态变化在下一帧被看到"。
	 */
	void TickFx(float DeltaSeconds);

	/** 胶囊中心相对脚底的高度，摆位置时用。 */
	float GetHalfHeight() const;

	UPROPERTY(EditAnywhere, Category = "RV")
	float MaxHealth = 100.0f;

	/** 受击后的无敌时长。 */
	UPROPERTY(EditAnywhere, Category = "RV")
	float HurtInvulnTime = 0.8f;

private:
	void PollInput(float DeltaSeconds);
	void ApplyFacing();
	void AnimateArt(float DeltaSeconds);
	void TickTunePanel(float DeltaSeconds, class APlayerController* PC);

	float Health = 100.0f;
	float InvulnTimer = 0.0f;
	float FlashTimer = 0.0f;
	float AnimTime = 0.0f;
	FVector RespawnPoint = FVector::ZeroVector;
	bool bDead = false;

	UPROPERTY(Transient)
	TObjectPtr<class UMaterialInstanceDynamic> BodyMID;

	bool bPrevJump = false;
	bool bPrevRoll = false;
	bool bPrevAttack = false;
	bool bPrevInteract = false;
	int32 PanelLastDir = 0;
	float PanelDelay = 0.0f;
	float PanelRepeat = 0.0f;

	// --- TickFx 用的状态快照 ---
	bool bFxWasOnGround = true;
	float FxPrevVZ = 0.0f;
	int32 RollGhostCount = 0;
};
