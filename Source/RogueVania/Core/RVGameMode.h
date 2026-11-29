#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "RVGameMode.generated.h"

class ARVPixelRig;

UCLASS()
class ROGUEVANIA_API ARVGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ARVGameMode();

	virtual void BeginPlay() override;

	UPROPERTY(Transient)
	TObjectPtr<ARVPixelRig> PixelRig;

	/** 探针结果，HUD 直接显示在角上。 */
	UPROPERTY(Transient)
	FString ProbeSummary;

	UPROPERTY(Transient)
	int32 ProbePass = 0;

	UPROPERTY(Transient)
	int32 ProbeFail = 0;

protected:
	void BuildM0Scene();
	void RunProbe();
	void TakeShot();
	void DoQuit();

	void SpawnTestBox(const FVector& Center, float SizeUU, const FLinearColor& Tint);
};
