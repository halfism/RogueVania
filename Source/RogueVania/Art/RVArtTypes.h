#pragma once

#include "CoreMinimal.h"

/** 一个方块：中心与尺寸（uu），相对所属部件的枢轴。 */
struct FRVArtBox
{
	FVector Center = FVector::ZeroVector;
	FVector Size = FVector(10.0f, 10.0f, 10.0f);
	/** 覆盖部件默认的调色板角色；空则用部件的 color。 */
	FName Role;
};

/** 一个可动部件。部件层级就是骨骼：parent 指向另一个部件的 id。 */
struct FRVArtPart
{
	FName Id;
	FName Parent;
	/** 关节位置，相对父部件枢轴。 */
	FVector Pivot = FVector::ZeroVector;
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
}
