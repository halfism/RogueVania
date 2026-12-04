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
	virtual bool IsAlive() const override { return Health > 0.0f; }

	float GetHealth() const { return Health; }
	float GetMaxHealth() const { return MaxHealth; }
	/** 翻滚无敌 + 受击后的短暂无敌。 */
	bool IsInvulnerable() const;
	FVector GetRespawnPoint() const { return RespawnPoint; }
	void SetRespawnPoint(const FVector& In) { RespawnPoint = In; }
	void ResetHealth();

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

	UPROPERTY(Transient)
	TObjectPtr<class UMaterialInstanceDynamic> BodyMID;

	bool bPrevJump = false;
	bool bPrevRoll = false;
	bool bPrevAttack = false;
	int32 PanelLastDir = 0;
	float PanelDelay = 0.0f;
	float PanelRepeat = 0.0f;
};
