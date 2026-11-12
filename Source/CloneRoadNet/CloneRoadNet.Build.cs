using UnrealBuildTool;

public class CloneRoadNet : ModuleRules
{
	public CloneRoadNet(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"ProceduralMeshComponent",
			"GeometryCore"      // polygon triangulation (FDelaunay2 / FGeneralPolygon2d)
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Json"              // *.surface.ue5.json parsing
		});

		/* Editor-only: baking the preview into saved StaticMesh / MaterialInstance assets and spawning actors. */
		if (Target.bBuildEditor == true)
		{
			PrivateDependencyModuleNames.AddRange(new string[]
			{
				"MeshDescription",
				"StaticMeshDescription",
				"AssetRegistry"
			});
		}
	}
}
