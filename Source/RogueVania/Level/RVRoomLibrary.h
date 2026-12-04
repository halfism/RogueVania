#pragma once

#include "CoreMinimal.h"
#include "Level/RVLevelTypes.h"

/**
 * 手工房间块库。用 ASCII 地图写，改一块地形就是改几行字符串。
 * 首版 14 块：起点 / 终点 / 11 块直通 / 宝箱 / 商店。
 */
namespace RVRoomLibrary
{
	const TArray<FRVRoomChunk>& Chunks();

	void CollectByTag(const FString& Tag, TArray<int32>& OutIndices);

	/** 自检：行等宽、每块有门、门洞脚下有地板。返回问题列表，空表示通过。 */
	void Validate(TArray<FString>& OutProblems);
}
