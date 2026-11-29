#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "RVHUD.generated.h"

UCLASS()
class ROGUEVANIA_API ARVHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;
};
