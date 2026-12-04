#pragma once

#include "CoreMinimal.h"

/** 地格尺寸（uu）。100uu = 25 像素，正好是 4uu 网格的整数倍。 */
constexpr float RV_CELL_SIZE = 100.0f;

/** 地格取值。 */
enum class ERVCell : uint8
{
	Empty = 0,
	Solid = 1,
	Platform = 2   // 薄板：目前仍按实心处理，单向穿行留到 M4
};

enum class ERVDoorSide : uint8
{
	Left,
	Right
};

/** 装饰件种类。纯视觉，**永远无碰撞**。 */
enum class ERVDeco : uint8
{
	Pipe,     // 'p' 管道：贴墙的横管
	Rubble,   // 'r' 碎石：地面上的小石堆
	Torch,    // 'f' 旗帜火把：墙上的火把
	Chain     // 'c' 锁链：从天花板垂下
};

struct FRVDecoration
{
	int32 X = 0;
	int32 Y = 0;
	ERVDeco Kind = ERVDeco::Pipe;
};

struct FRVDoorway
{
	ERVDoorSide Side = ERVDoorSide::Left;
	/** 门洞最下面一格，从房间地板往上数（格）。 */
	int32 Y = 1;
	int32 Height = 3;
};

/**
 * 一个手工房间块。用 ASCII 地图描述：
 *   '#' 实心  '-' 薄板  '.' 空  '<' 左侧门洞  '>' 右侧门洞
 *   装饰（只画不挡）：'p' 管道  'r' 碎石  'f' 火把  'c' 锁链
 * 行从上到下，列从左到右；内部统一转成「Y 从底部数起」的数组。
 *
 * **装饰符号不进 `Cells`**（一律当 Empty），所以碰撞、Validate、布局指纹、box 数全都不受影响。
 */
struct FRVRoomChunk
{
	FName Id;
	FString Tag;        // start / straight / end / treasure / shop
	int32 Width = 0;
	int32 Height = 0;
	TArray<uint8> Cells;
	TArray<FRVDoorway> Doors;
	TArray<FRVDecoration> Decorations;

	uint8 CellAt(int32 X, int32 Y) const
	{
		if (X < 0 || X >= Width || Y < 0 || Y >= Height)
		{
			return static_cast<uint8>(ERVCell::Solid);   // 越界当墙，防止算漏
		}
		return Cells[(Height - 1 - Y) * Width + X];
	}

	bool IsSolid(int32 X, int32 Y) const
	{
		return CellAt(X, Y) == static_cast<uint8>(ERVCell::Solid);
	}

	bool FindDoor(ERVDoorSide Side, FRVDoorway& Out) const
	{
		for (const FRVDoorway& Door : Doors)
		{
			if (Door.Side == Side)
			{
				Out = Door;
				return true;
			}
		}
		return false;
	}
};

/** 一次生成的结果：房间块 + 在网格上的原点。 */
struct FRVRoomPlacement
{
	int32 ChunkIndex = 0;
	FIntPoint Origin = FIntPoint::ZeroValue;   // 左下角，单位：格
};

struct FRVLevelLayout
{
	int32 Seed = 0;
	TArray<FRVRoomPlacement> Rooms;
	FIntPoint Min = FIntPoint::ZeroValue;
	FIntPoint Max = FIntPoint::ZeroValue;
	FVector PlayerStart = FVector::ZeroVector;

	/** 布局指纹，用来判断「同一种子是否生成完全一致」。 */
	uint32 HashLayout() const;
};
