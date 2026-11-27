// Copyright KopherBit. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Engine/EngineTypes.h"
#include "RoadNetBuildingTypes.h"
#include "RoadNetBuildingImporter.generated.h"

class UProceduralMeshComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;

/** What one generated StaticMesh / actor holds. */
UENUM(BlueprintType)
enum class ERoadNetBuildingUnit : uint8
{
	/** One mesh per group (few actors, the default). */
	Group,
	/** One mesh per building, under a group actor. */
	Building
};

/**
 * Editor-only importer for RoadNet Studio building exports (*.building.ue5.json): LOD1 buildings (footprint
 * extruded by its height, flat roof).
 *
 * 1. Load Json           → every building is previewed live, one colour per group.
 * 2. Groups              → untick the groups you do not want.
 * 3. Generate Buildings  → one StaticMesh asset (/Game/RoadNet/<Project>/Building/SM_Building_<Group>) and one
 *                          StaticMeshActor per enabled group, under RoadNet → RoadNet_<Project>_Building.
 *                          Walls and roof are separate material slots.
 *
 * Keep this actor at the world origin (same as the surface importer) so buildings line up with the roads.
 */
UCLASS(BlueprintType, hidecategories = (Rendering, Physics, Collision, LOD, Cooking, Replication, Input, HLOD, Networking))
class CLONEROADNET_API ARoadNetBuildingImporter : public AActor
{
	GENERATED_BODY()

public:
	ARoadNetBuildingImporter();

	// ---------------------------------------------------------------------
	// Source
	// ---------------------------------------------------------------------

	/** RoadNet Studio building export (*.building.ue5.json). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Source", meta = (FilePathFilter = "json"))
	FFilePath BuildingJsonFile;

	/** (Re)read BuildingJsonFile and rebuild the preview. Groups keep their Enabled flag. */
	UFUNCTION(CallInEditor, BlueprintCallable, Category = "RoadNet|Source")
	void LoadJson();

	/** Last loaded data (kept with the level so the preview survives reloads without the file). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet|Source")
	FRoadNetBuildingData Data;

	// ---------------------------------------------------------------------
	// Groups
	// ---------------------------------------------------------------------

	/** Groups of the loaded file (filled by Load Json). Untick to skip a group in the preview and Generate. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Groups", meta = (TitleProperty = "Id"))
	TArray<FRoadNetBuildingGroup> Groups;

	UFUNCTION(CallInEditor, BlueprintCallable, Category = "RoadNet|Groups")
	void EnableAllGroups();

	UFUNCTION(CallInEditor, BlueprintCallable, Category = "RoadNet|Groups")
	void DisableAllGroups();

	// ---------------------------------------------------------------------
	// Building
	// ---------------------------------------------------------------------

	/** Multiplies every height (1 = as exported). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Building", meta = (ClampMin = "0.01"))
	float HeightScale = 1.0f;

	/** Wall material. Empty = MI_Building_Wall (a colour instance, created once in <Project>/Materials). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Building")
	TSoftObjectPtr<UMaterialInterface> WallMaterial;

	/** Roof material. Empty = MI_Building_Roof. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Building")
	TSoftObjectPtr<UMaterialInterface> RoofMaterial;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Building")
	FColor WallColor = FColor(0xC8, 0xC4, 0xBC);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Building")
	FColor RoofColor = FColor(0x8A, 0x8A, 0x8A);

	/** Collision on the generated meshes (complex as simple — blocks traces, cars and the camera). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Building")
	bool bCollision = true;

	// ---------------------------------------------------------------------
	// Preview
	// ---------------------------------------------------------------------

	/** Show the live procedural preview. Turned off automatically after Generate (the meshes take over). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Preview")
	bool bShowPreview = true;

	/** Rebuild the preview from Data + Groups. */
	UFUNCTION(CallInEditor, BlueprintCallable, Category = "RoadNet|Preview")
	void RebuildPreview();

	// ---------------------------------------------------------------------
	// Output
	// ---------------------------------------------------------------------

	/** Content folder for the output; meshes go to <OutputPath>/<Project>/Building/, materials to <...>/Materials/. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Output")
	FString OutputPath = TEXT("/Game/RoadNet");

	/** One mesh per group (default) or per building. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Output")
	ERoadNetBuildingUnit Unit = ERoadNetBuildingUnit::Group;

	/** Bake the enabled groups into StaticMesh assets + StaticMeshActors. Replaces the buildings generated before
	    for this project. New assets are left unsaved — Save All to keep them. Editor-only. */
	UFUNCTION(CallInEditor, BlueprintCallable, Category = "RoadNet|Output")
	void GenerateBuildings();

	/** Delete every building actor generated for the loaded project. Assets are kept. */
	UFUNCTION(CallInEditor, BlueprintCallable, Category = "RoadNet|Output")
	void ClearGeneratedActors();

protected:
	virtual void OnConstruction(const FTransform& Transform) override;

private:
	UPROPERTY(VisibleAnywhere, Category = "RoadNet|Preview")
	TObjectPtr<UProceduralMeshComponent> PreviewMesh;

	/** Preview colour per group — dynamic instances of BasicShapeMaterial. */
	UPROPERTY(Transient)
	TMap<FName, TObjectPtr<UMaterialInstanceDynamic>> PreviewMaterials;

	/** Group setting of a group id (null when the group is not listed). */
	const FRoadNetBuildingGroup* FindGroup(FName Id) const;

	/** Distinct preview colour of the group at Index. */
	static FColor GroupColor(int32 Index);

	/** Top of a building after HeightScale (cm). */
	float TopZ(const FRoadNetBuilding& Building) const;

	FName ProjectTag() const;

	/** <OutputPath>/<Project>. */
	FString ProjectFolder() const;
};
