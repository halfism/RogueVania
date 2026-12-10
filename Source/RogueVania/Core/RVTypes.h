#pragma once

#include "CoreMinimal.h"

enum class ERVMoveState : uint8
{
	Idle,
	Run,
	Jump,
	Fall,
	Roll,
	Hurt,
	Dead
};

/** 一帧的输入快照。Pressed 是边沿，只在一帧为真。 */
struct FRVInputState
{
	float MoveX = 0.0f;        // -1 左 / +1 右
	bool bJumpHeld = false;    // 按住（可变跳跃高度要用）
	bool bJumpPressed = false; // 按下沿
	bool bRollPressed = false; // 按下沿
	bool bDownHeld = false;    // 按住下：站在单向薄板上按 下+跳 会从缝里漏下去

	void ClearEdges()
	{
		bJumpPressed = false;
		bRollPressed = false;
	}
};
