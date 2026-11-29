using UnrealBuildTool;
using System.Collections.Generic;

public class RogueVaniaEditorTarget : TargetRules
{
	public RogueVaniaEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("RogueVania");
	}
}
