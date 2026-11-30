#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "RVPlayerChar.generated.h"

class UCapsuleComponent;
class UStaticMeshComponent;
class USceneComponent;
class URVMovementComponent;
class URVWeaponComponent;

UCLASS()
class ROGUEVANIA_API ARVPlayerChar : public APawn
{
	GENERATED_BODY()

public:
	ARVPlayerChar();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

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

	/** 探针接管输入时置 true，跳过键盘轮询与朝向更新。 */
	bool bSimulatedInput = false;

	/** 胶囊中心相对脚底的高度，摆位置时用。 */
	float GetHalfHeight() const;

private:
	void PollInput(float DeltaSeconds);
	void ApplyFacing();
	void TickTunePanel(float DeltaSeconds, class APlayerController* PC);

	bool bPrevJump = false;
	bool bPrevRoll = false;
	bool bPrevAttack = false;
	int32 PanelLastDir = 0;
	float PanelDelay = 0.0f;
	float PanelRepeat = 0.0f;
};
