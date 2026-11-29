using UnrealBuildTool;
using System.Collections.Generic;

public class RogueVaniaTarget : TargetRules
{
	public RogueVaniaTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		// 不要打开 bUseLoggingInShipping：引擎是安装版，Shipping 的 Core 库编译时
		// 已关掉日志，打开会让 UE_LOG 变成无法解析的外部符号。
		ExtraModuleNames.Add("RogueVania");
	}
}
