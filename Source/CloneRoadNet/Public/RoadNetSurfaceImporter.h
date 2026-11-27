// Copyright KopherBit. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Engine/EngineTypes.h"
#include "RoadNetSurfaceTypes.h"
#include "RoadNetSurfaceImporter.generated.h"

class UProceduralMeshComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UStaticMesh;
class ARoadNetSurfacePiece;
class ARoadNetMarking;
struct FRoadNetMeshData;

/**
 * Editor-only importer for the RoadNet Studio v2 base layer (*.base.ue5.json: roads, junctions, walkways, zones) and
 * marking layer (*.marking.ue5.json).
 *
 * 1. Load Json              → every polygon is previewed live, coloured with the label colour from the export.
 * 2. Create Editable Pieces → one RoadNetSurfacePiece per polygon under  RoadNet_<Project> → <Category>.
 *                             Reshape outlines in the viewport (drag / Alt+drag duplicate); shared vertices move together.
 *                             With bImportMarkings, one RoadNetMarking per marking under RoadNet_<Project> → Marking → <kind>.
 * 3. Export Json            → write the edited outlines back into the base / marking json (new points get new RoadNet
 *                             ids; a .bak copy is made first).
 * 4. Finalize To StaticMesh → each piece becomes a StaticMesh asset (/Game/RoadNet/<Project>/<Category>/SM_...) and a
 *                             plain StaticMeshActor in the same place. Per-label MI_ materials are created once and then
 *                             left alone, so materials you assign to them survive re-imports.
 *
 * Keep this actor at the world origin: map coordinates (and drive.json / SUMO data) then line up 1:1.
 * The actor is editor-only and is stripped from cooked builds; finalized assets/actors do not depend on it.
 */
UCLASS(BlueprintType, hidecategories = (Rendering, Physics, Collision, LOD, Cooking, Replication, Input, HLOD, Networking))
class CLONEROADNET_API ARoadNetSurfaceImporter : public AActor
{
	GENERATED_BODY()

public:
	ARoadNetSurfaceImporter();

	// ---------------------------------------------------------------------
	// Source
	// ---------------------------------------------------------------------

	/** RoadNet Studio base layer (*.base.ue5.json, format version 2). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Source", meta = (FilePathFilter = "json"))
	FFilePath BaseJsonFile;

	/** Marking layer (*.marking.ue5.json). Empty = <project>.marking.ue5.json next to the base file. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Source", meta = (FilePathFilter = "json"))
	FFilePath MarkingJsonFile;

	/** (Re)read the base and marking files and rebuild the preview. */
	UFUNCTION(CallInEditor, BlueprintCallable, Category = "RoadNet|Source")
	void LoadJson();

	/** Last loaded data (kept with the level so the preview survives reloads without the file). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet|Source")
	FRoadNetSurfaceData Data;

	// ---------------------------------------------------------------------
	// Categories
	// ---------------------------------------------------------------------

	/** Label → category mapping and how each category is built. Labels not listed go to "Other" (flat, no class). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Categories")
	TArray<FRoadNetCategorySetting> Categories;

	/** Replace Categories (and the crosswalk base material) with the plugin defaults — e.g. after an update added
	    new default settings that an importer placed earlier does not have yet. */
	UFUNCTION(CallInEditor, BlueprintCallable, Category = "RoadNet|Categories")
	void ResetCategoriesToDefaults();

	// ---------------------------------------------------------------------
	// Markings
	// ---------------------------------------------------------------------

	/** Preview / create / finalize the markings[] of the export too (one RoadNetMarking per marking). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Markings")
	bool bImportMarkings = true;

	/** Paint height above the map plane (cm). The export's 5 cm floats visibly; 1 cm still clears the road. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Markings", meta = (ClampMin = "0.0"))
	float MarkingHeight = 1.0f;

	/** Crosswalk pattern given to new crosswalks (each one can be changed afterwards). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Markings")
	FRoadNetCrosswalkSetting CrosswalkDefaults;

	/** Cross-hatch pattern given to new grid markings. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Markings")
	FRoadNetGridSetting GridDefaults;

	/** Crosswalk base material (same green as Sidewalk). Empty = a colour instance from CrosswalkBaseColor. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Markings")
	TSoftObjectPtr<UMaterialInterface> CrosswalkBaseMaterial;

	/** Colour of the crosswalk base when no material is set (Taiwan green; MI_Marking_CrosswalkBase). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Markings")
	FColor CrosswalkBaseColor = FColor(0x2E, 0x9B, 0x6C);

	// ---------------------------------------------------------------------
	// Preview
	// ---------------------------------------------------------------------

	/** Show the live procedural preview. Turned off automatically once pieces are created (they take over). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Preview")
	bool bShowPreview = true;

	/** Rebuild the preview from Data + Categories. */
	UFUNCTION(CallInEditor, BlueprintCallable, Category = "RoadNet|Preview")
	void RebuildPreview();

	// ---------------------------------------------------------------------
	// Pieces (edit) → Export / Finalize
	// ---------------------------------------------------------------------

	/** Content folder for the output; assets go to <OutputPath>/<Project>/<Category>/ and <...>/Materials/. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Output")
	FString OutputPath = TEXT("/Game/RoadNet");

	/** Spawn one editable RoadNetSurfacePiece per polygon, grouped by category. Replaces every actor previously
	    generated for this project (pieces and finalized actors). Editor-only. */
	UFUNCTION(CallInEditor, BlueprintCallable, Category = "RoadNet|Output")
	void CreateEditablePieces();

	/** Write every piece's outline (points + point_ids) back into the base json and every marking into the marking
	    json (each overwritten after a .bak copy). Points added in UE get new ids (p<n>) which are stored on the
	    pieces too, so later exports stay consistent. Re-exporting from RoadNet Studio (F7) overwrites these edits. */
	UFUNCTION(CallInEditor, BlueprintCallable, Category = "RoadNet|Output")
	void ExportJson();

	/** Turn every piece of this project into a StaticMesh asset + StaticMeshActor (same place, tags, group).
	    New assets are left unsaved — Save All to keep them. Editor-only. */
	UFUNCTION(CallInEditor, BlueprintCallable, Category = "RoadNet|Output")
	void FinalizeToStaticMesh();

	/** Delete every actor generated for the loaded project (pieces, finalized actors, groups). Assets are kept. */
	UFUNCTION(CallInEditor, BlueprintCallable, Category = "RoadNet|Output")
	void ClearGeneratedActors();

protected:
	virtual void OnConstruction(const FTransform& Transform) override;

private:
	UPROPERTY(VisibleAnywhere, Category = "RoadNet|Preview")
	TObjectPtr<UProceduralMeshComponent> PreviewMesh;

	/** Preview colour material per key (label, or Marking_<colour>) — dynamic instances of BasicShapeMaterial. */
	UPROPERTY(Transient)
	TMap<FName, TObjectPtr<UMaterialInstanceDynamic>> PreviewMaterials;

	/** Category for a label (falls back to a flat, class-less "Other"). */
	const FRoadNetCategorySetting& ResolveCategory(FName Label) const;

	/** Annotation colour of a label (white if the export did not declare it). */
	FColor LabelColor(FName Label) const;

	/** Paint colour of a marking colour name (colors, with white / yellow / red fallbacks). */
	FColor MarkingColor(FName ColorName) const;

	UMaterialInterface* GetPreviewMaterial(FName Key, const FColor& Color);

	/** Append the markings to the preview (one section per paint colour + one for crosswalk bases). */
	void AddMarkingsToPreview(int32& Section);

	/** Every RoadNetMarking of the loaded project in this world. */
	TArray<ARoadNetMarking*> GatherMarkings() const;

	/** Tag shared by every actor generated for the loaded project. */
	FName ProjectTag() const;

	/** <OutputPath>/<Project>. */
	FString ProjectFolder() const;

	/** Every RoadNetSurfacePiece of the loaded project in this world. */
	TArray<ARoadNetSurfacePiece*> GatherPieces() const;

#if WITH_EDITOR
	/** Per-label MaterialInstanceConstant (BasicShapeMaterial + label colour). Created once, never overwritten. */
	UMaterialInterface* GetOrCreateLabelMaterial(const FString& Folder, FName Label);

	/** MaterialInstanceConstant <Folder>/<AssetName> with Color. Created once, never overwritten. */
	UMaterialInterface* GetOrCreateColorMaterial(const FString& Folder, const FString& AssetName, const FColor& Color);

	/** Create or overwrite a StaticMesh asset; one material section per mesh data (empty sections are skipped). */
	UStaticMesh* BakeMeshAsset(const FString& Folder, const FString& AssetName, const TArray<const FRoadNetMeshData*>& Sections,
		const TArray<UMaterialInterface*>& Materials, bool bCollision);

	/** Spawn the RoadNetMarking actors under Root → Marking → <kind>. Returns how many were created. */
	int32 CreateMarkings(AActor* RootActor);

	/** Bake every RoadNetMarking of the project into StaticMesh actors. */
	void FinalizeMarkings(int32& NumBaked, int32& NumFailed);

	/** Spawn an empty grouping actor (scene root only), optionally attached under Parent. */
	AActor* SpawnGroupActor(AActor* Parent, const FString& Label, const TArray<FName>& GroupTags);
#endif
};
