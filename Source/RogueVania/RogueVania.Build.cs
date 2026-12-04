using UnrealBuildTool;

public class RogueVania : ModuleRules
{
	public RogueVania(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		// 单模块、无 Public/Private 分区时 UBT 不会自动把模块根目录加进来，
		// 结果只有「同目录」的头文件能被 MSVC 找到。显式加，让 Core/ Util/ 这种
		// 子目录写法（#include "Core/RVPixelRig.h"）成立。
		PublicIncludePaths.Add(ModuleDirectory);

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"InputCore",
			"RenderCore",
			"RHI",
			"ApplicationCore",
			"Json"   // 美术部件表是 JSON，运行时直接读
		});
	}
}
