#pragma once

#include "CoreMinimal.h"
#include "GameFramework/MovementComponent.h"
#include "Core/RVTypes.h"
#include "RVMovementComponent.generated.h"

/**
 * 横版平台移动。刻意不用 UCharacterMovementComponent：
 * coyote time / 跳跃缓冲 / 可变跳跃高度 / 翻滚无敌帧都要绕开它实现，
 * 与其和它打架，不如自己写 200 行，每个数从哪来一目了然。
 *
 * 时间基准是**固定步长 1/120s**，与帧率解耦。探针直接调 StepFixed，
 * 所以验收结论和显卡帧率无关。
 */
UCLASS(ClassGroup = (RV), meta = (BlueprintSpawnableComponent))
class ROGUEVANIA_API URVMovementComponent : public UMovementComponent
{
	GENERATED_BODY()

public:
	URVMovementComponent();

	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	void SetInput(const FRVInputState& In) { Input = In; }

	/** 推进一个固定步长。 */
	void StepFixed(float Dt);

	/** 连续推进 N 步；输入边沿只在第一步生效。探针用。 */
	void SimulateSteps(int32 Count, float Dt, const FRVInputState& In);

	/** 归零速度与所有计时器，并把胶囊放到指定位置。 */
	void ResetState(const FVector& WorldLocation);

	void SetSimulatedExternal(bool bIn) { bSimulatedExternal = bIn; }
	bool IsSimulatedExternal() const { return bSimulatedExternal; }

	FVector GetRVVelocity() const { return Velocity; }

	/** 受击/击退用：直接给一个水平速度，之后由正常的加减速接管。 */
	void ApplyKnockback(float VelX) { Velocity.X = VelX; }
	bool IsOnGround() const { return bOnGround; }
	/** 脚下踩的是单向薄板（而不是实心地形）。下穿与"能不能落上去"都看这个。 */
	bool IsOnOneWay() const { return bOnOneWay; }
	bool IsRolling() const { return bRolling; }
	bool IsInvulnerable() const;
	ERVMoveState GetMoveState() const;
	int32 GetFacing() const { return Facing; }
	/** 直接指定朝向（探针、传送、AI 会用）。 */
	void SetFacing(int32 InFacing) { Facing = (InFacing >= 0) ? 1 : -1; }
	float GetRollElapsed() const;
	float GetCoyoteTimer() const { return CoyoteTimer; }
	float GetJumpBufferTimer() const { return JumpBufferTimer; }

	// ---- 二段跳（M5 解锁项）----
	/** 解锁后置 true。未解锁时跳跃行为与 M1 完全一致（连一个额外分支都不走）。 */
	void SetAirJumpEnabled(bool bIn) { bAirJumpEnabled = bIn; }
	bool IsAirJumpEnabled() const { return bAirJumpEnabled; }
	/** 本次滞空已经用掉几次空中跳（落地清零）。探针用来验"只能二段，不能三段"。 */
	int32 GetAirJumpsUsed() const { return AirJumpsUsed; }
	/** 空跳上限：首版只有 1（= 二段跳）。 */
	int32 MaxAirJumps = 1;

	/** 胶囊尺寸（与 ARVPlayerChar 的 capsule 保持一致）。 */
	UPROPERTY(EditAnywhere, Category = "RV")
	float CapsuleRadius = 28.0f;

	UPROPERTY(EditAnywhere, Category = "RV")
	float CapsuleHalfHeight = 100.0f;

	/** 向下探测地面时多看多少 uu。 */
	UPROPERTY(EditAnywhere, Category = "RV")
	float GroundProbe = 4.0f;

	/** 水平最高速倍率（敌人按 archetype 区分快慢；玩家保持 1）。不影响翻滚距离。 */
	UPROPERTY(EditAnywhere, Category = "RV")
	float SpeedScale = 1.0f;

private:
	void LatchEdges();
	void UpdateGround();
	void StartRoll();
	/** 站在单向薄板上按 下+跳：给一小段"无视薄板"的时间，从缝里漏下去。 */
	bool TryDropThrough();

	FVector Velocity = FVector::ZeroVector;
	FRVInputState Input;

	bool bOnGround = false;
	bool bOnOneWay = false;
	bool bRolling = false;
	bool bJumpCutApplied = false;
	bool bRollQueued = false;
	bool bSimulatedExternal = false;
	bool bAirJumpEnabled = false;

	/** > 0 时向下射线无视单向薄板（正在主动下穿）。 */
	float DropThroughTimer = 0.0f;

	int32 AirJumpsUsed = 0;

	int32 Facing = 1;
	float CoyoteTimer = 0.0f;
	float JumpBufferTimer = 0.0f;
	float RollTimer = 0.0f;
	float RollCooldown = 0.0f;
	int32 RollDir = 1;
	float Accumulator = 0.0f;
};
