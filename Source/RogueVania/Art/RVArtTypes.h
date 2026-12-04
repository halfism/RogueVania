#pragma once

#include "CoreMinimal.h"

/** 一个方块：中心与尺寸（uu），相对所属部件的枢轴。 */
struct FRVArtBox
{
	FVector Center = FVector::ZeroVector;
	FVector Size = FVector(10.0f, 10.0f, 10.0f);
	/** 覆盖部件默认的调色板角色；空则用部件的 color。 */
	FName Role;
	/** 方块自身的欧拉角（度）：[pitch, yaw, roll]。缺省不转。 */
	FRotator Rotation = FRotator::ZeroRotator;
};

/** 一个可动部件。部件层级就是骨骼：parent 指向另一个部件的 id。 */
struct FRVArtPart
{
	FName Id;
	FName Parent;
	/** 关节位置，相对父部件枢轴。 */
	FVector Pivot = FVector::ZeroVector;
	/** 部件的静止朝向（度）：[pitch, yaw, roll]。动画是在它之上叠加 pitch。 */
	FRotator Rotation = FRotator::ZeroRotator;
	FName ColorRole;
	TArray<FRVArtBox> Boxes;
};

struct FRVArtSpec
{
	FName Name;
	float Height = 100.0f;
	TMap<FName, FLinearColor> Palette;
	TArray<FRVArtPart> Parts;
};

namespace RVArtLibrary
{
	/** 从 Content/Art/<Name>.json 读部件表。读不到返回 false 并打日志。 */
	bool LoadSpec(const FString& SpecName, FRVArtSpec& OutSpec);

	/** 清掉已解析的部件表缓存（控制台命令 rv.reloadart）。已经建好的骨架不会重建。 */
	void ClearCache();
}
