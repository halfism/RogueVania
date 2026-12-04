#pragma once

#include "CoreMinimal.h"
#include "Combat/RVCombatTypes.h"
#include "UObject/Interface.h"
#include "RVDamageable.generated.h"

/**
 * 「能被砍的东西」。玩家、敌人、木桩都实现它，这样武器组件不用知道对面具体是什么。
 * 阵营用来挡友伤：玩家 1，敌人/木桩 2。
 */
UINTERFACE(MinimalAPI)
class URVDamageable : public UInterface
{
	GENERATED_BODY()
};

class ROGUEVANIA_API IRVDamageable
{
	GENERATED_BODY()

public:
	virtual void ReceiveHit(const FRVHitInfo& Info) = 0;
	virtual int32 GetTeam() const { return 0; }
	virtual bool IsAlive() const { return true; }
};
