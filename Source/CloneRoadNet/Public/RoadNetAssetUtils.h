// Copyright KopherBit. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

struct FRoadNetMeshData;
class UStaticMesh;
class UMaterialInterface;
class UWorld;
class AActor;

/** Helpers shared by the importers: names, generated assets and grouping actors. */
namespace RoadNetAssetUtils
{
	/** Asset / actor names: keep letters, digits and underscores. */
	CLONEROADNET_API FString SanitizeName(const FString& In);

#if WITH_EDITOR
	/** MaterialInstanceConstant <Folder>/<AssetName> (BasicShapeMaterial + Color). Created once, never overwritten,
	    so materials the user re-parents or textures survive re-imports. */
	CLONEROADNET_API UMaterialInterface* GetOrCreateColorMaterial(const FString& Folder, const FString& AssetName, const FColor& Color);

	/** Create or overwrite the StaticMesh asset <Folder>/<AssetName>; one material slot per section (empty sections
	    are skipped). bCollision = complex-as-simple collision. Null on failure. */
	CLONEROADNET_API UStaticMesh* BakeStaticMesh(const FString& Folder, const FString& AssetName,
		const TArray<const FRoadNetMeshData*>& Sections, const TArray<UMaterialInterface*>& Materials, bool bCollision);

	/** Spawn an empty grouping actor (scene root only). Under Parent when set, else at Transform in the "RoadNet" folder. */
	CLONEROADNET_API AActor* SpawnGroupActor(UWorld* World, AActor* Parent, const FTransform& Transform,
		const FString& Label, const TArray<FName>& Tags);
#endif
}
