#pragma once

#include "CoreMinimal.h"
#include "Level/RVLevelTypes.h"

/**
 * 关卡生成器：起点房 -> 若干直通房 -> 终点房，按门洞高度串成一条链。
 *
 * 生成过程是纯函数（给定种子，输出唯一的布局），不碰 World，
 * 所以可以在探针里连续跑 50 关做校验，不会污染场景。
 */
namespace RVLevelGenerator
{
	FRVLevelLayout Generate(int32 Seed, int32 RoomCount);

	/** 校验连通性 / 重叠 / 门对齐 / 出生点。通过返回 true。 */
	bool Validate(const FRVLevelLayout& Layout, FString& OutError);

	/** 把网格坐标换成世界坐标。 */
	FORCEINLINE FVector CellToWorld(const FIntPoint& Cell)
	{
		return FVector(Cell.X * RV_CELL_SIZE, 0.0f, Cell.Y * RV_CELL_SIZE);
	}
}
