// Copyright KopherBit. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "RoadNetSurfaceTypes.h"
#include "RoadNetMarking.generated.h"

class URoadNetOutlineComponent;
class UProceduralMeshComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;
struct FRoadNetMeshData;

/**
 * One editable RoadNet road marking (created by RoadNetSurfaceImporter → Create Editable Pieces).
 *
 * Edit the Outline spline in the viewport like a surface piece (drag, Alt+drag to duplicate a point):
 *  - lines (lane lines, stop lines, double yellow): the spline is the CENTRE LINE; width, parallel lines and the dash
 *    pattern come from Line;
 *  - crosswalks: the spline is the (green) base; the white stripes are laid out from Crosswalk — count, width, gap,
 *    margin — centred on the base and clipped to it. They follow the base when it is reshaped;
 *  - grids: the spline is the frame; diagonals from Grid.
 * Export Json writes the result back as boxes; Finalize To StaticMesh freezes it.
 */
UCLASS(hidecategories = (Rendering, Physics, Collision, LOD, Cooking, Replication, Input, HLOD, Networking))
class CLONEROADNET_API ARoadNetMarking : public AActor
{
	GENERATED_BODY()

public:
	ARoadNetMarking();

	// ---------------------------------------------------------------------
	// Identity (set by the importer)
	// ---------------------------------------------------------------------

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet|Marking")
	FString Project;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet|Marking")
	FString MarkingId;

	/** markings[] entries this actor replaces (a chained dashed line has several; export keeps the first). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet|Marking")
	TArray<FString> SourceIds;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet|Marking")
	FName Kind;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet|Marking")
	ERoadNetMarkingShape Shape = ERoadNetMarkingShape::Line;

	// ---------------------------------------------------------------------
	// Pattern
	// ---------------------------------------------------------------------

	/** Paint height above the map plane (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Marking", meta = (ClampMin = "0.0"))
	float Height = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Marking", meta = (EditCondition = "Shape == ERoadNetMarkingShape::Line", EditConditionHides))
	FRoadNetLineSetting Line;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Marking", meta = (EditCondition = "Shape == ERoadNetMarkingShape::Crosswalk", EditConditionHides))
	FRoadNetCrosswalkSetting Crosswalk;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Marking", meta = (EditCondition = "Shape == ERoadNetMarkingShape::Grid", EditConditionHides))
	FRoadNetGridSetting Grid;

	/** Crosswalk: set StripeCount to as many stripes as the current base holds (width / gap kept), then rebuild. */
	UFUNCTION(CallInEditor, BlueprintCallable, Category = "RoadNet|Marking")
	void AutoFitStripes();

	/** Rebuild the mesh (stripes are re-arranged on the current base). */
	UFUNCTION(CallInEditor, BlueprintCallable, Category = "RoadNet|Marking")
	void RebuildMesh();

	// ---------------------------------------------------------------------
	// Look
	// ---------------------------------------------------------------------

	/** Paint material. Empty = colour preview. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Marking")
	TObjectPtr<UMaterialInterface> PaintMaterial;

	/** Crosswalk base material. Empty = colour preview. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Marking", meta = (EditCondition = "Shape == ERoadNetMarkingShape::Crosswalk", EditConditionHides))
	TObjectPtr<UMaterialInterface> BaseMaterial;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet|Marking")
	FColor PaintColor = FColor::White;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet|Marking")
	FColor BaseColor = FColor::Green;

	/** Map space → world (the importer's transform when the marking was created). */
	UPROPERTY()
	FTransform MapTransform;

	// ---------------------------------------------------------------------
	// Importer interface
	// ---------------------------------------------------------------------

	void InitFromShape(const FString& InProject, const FRoadNetMarkingShape& InShape, float InHeight, const FColor& InPaintColor,
		const FColor& InBaseColor, UMaterialInterface* InPaintMaterial, UMaterialInterface* InBaseMaterial, const FTransform& InMapTransform);

	/** Current shape in map space (points from the outline, pattern from the details). */
	void GetMapShape(FRoadNetMarkingShape& Out) const;

protected:
	virtual void OnConstruction(const FTransform& Transform) override;

private:
	UPROPERTY(VisibleAnywhere, Category = "RoadNet|Marking")
	TObjectPtr<URoadNetOutlineComponent> Outline;

	UPROPERTY(VisibleAnywhere, Category = "RoadNet|Marking")
	TObjectPtr<UProceduralMeshComponent> SurfaceMesh;

	/* Shape data that is not edited in the details. */
	UPROPERTY()
	FName PaintColorName;

	UPROPERTY()
	FVector2D Axis = FVector2D(1.0, 0.0);

	UPROPERTY()
	float JsonZ = 5.0f;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> FallbackPaint;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> FallbackBase;

	/* Last reported number of dropped stripes (only report changes). */
	int32 LastDroppedStripes = 0;

	UMaterialInterface* ResolveMaterial(UMaterialInterface* Assigned, TObjectPtr<UMaterialInstanceDynamic>& Fallback, const FColor& Color);
};
