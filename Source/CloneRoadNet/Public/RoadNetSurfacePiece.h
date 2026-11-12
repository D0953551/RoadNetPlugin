// Copyright KopherBit. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "RoadNetSurfaceTypes.h"
#include "RoadNetSurfacePiece.generated.h"

class URoadNetOutlineComponent;
class UProceduralMeshComponent;
class UTextRenderComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;

/**
 * One editable RoadNet surface polygon (created by RoadNetSurfaceImporter → Create Editable Pieces).
 *
 * Select it and edit the Outline spline in the viewport: drag points to reshape / stretch, Alt+drag a point to
 * duplicate it, right-click for add / delete. The surface (and Pavement curb walls) rebuilds live. Points that carry
 * a RoadNet point id shared with neighbouring pieces move those neighbours' points too (bLinkSharedPoints), so seams
 * stay closed. Write edits back with the importer's Export Json, freeze them with Finalize To StaticMesh.
 */
UCLASS(hidecategories = (Rendering, Physics, Collision, LOD, Cooking, Replication, Input, HLOD, Networking))
class CLONEROADNET_API ARoadNetSurfacePiece : public AActor
{
	GENERATED_BODY()

public:
	ARoadNetSurfacePiece();

	// ---------------------------------------------------------------------
	// Identity (set by the importer)
	// ---------------------------------------------------------------------

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet|Piece")
	FString Project;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet|Piece")
	FString PolygonId;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet|Piece")
	FName Label;

	/** How this piece is built (height / curb walls / collision / seg class). Editable per piece. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Piece")
	FRoadNetCategorySetting CategorySetting;

	/** Surface material (the per-label MI_ asset). Empty = label colour preview. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Piece")
	TObjectPtr<UMaterialInterface> Material;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet|Piece")
	FColor Color = FColor::White;

	/** Map space → world (the importer's transform when the piece was created). */
	UPROPERTY()
	FTransform MapTransform;

	// ---------------------------------------------------------------------
	// Editing
	// ---------------------------------------------------------------------

	/** Moving a point that has a RoadNet id also moves the same id on every other piece of this project. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Edit")
	bool bLinkSharedPoints = true;

	/** Show each outline point's index and RoadNet id (yellow = shared id, cyan = new point not exported yet). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Edit")
	bool bShowPointLabels = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet|Edit",
		meta = (EditCondition = "bShowPointLabels", ClampMin = "1.0"))
	float PointLabelSize = 60.0f;

	/** Force a rebuild of the surface mesh and labels. */
	UFUNCTION(CallInEditor, BlueprintCallable, Category = "RoadNet|Edit")
	void RebuildMesh();

	// ---------------------------------------------------------------------
	// Importer interface
	// ---------------------------------------------------------------------

	void InitFromPolygon(const FString& InProject, const FRoadNetSurfacePolygon& Polygon, const FRoadNetCategorySetting& InCategory,
		const FColor& InColor, UMaterialInterface* InMaterial, const FTransform& InMapTransform);

	/** Current outline in map space with the RoadNet id of each point (None = new point). */
	void GetMapPolygon(FRoadNetSurfacePolygon& Out) const;

	/** Give a new point its RoadNet id (Export Json does this for points added in UE). */
	void AssignPointId(int32 PointIndex, FName Id);

	/** Move every point carrying Id to WorldLocation without propagating further (called by a linked neighbour). */
	void ApplyLinkedPoint(FName Id, const FVector& WorldLocation);

protected:
	virtual void OnConstruction(const FTransform& Transform) override;

private:
	UPROPERTY(VisibleAnywhere, Category = "RoadNet|Piece")
	TObjectPtr<URoadNetOutlineComponent> Outline;

	UPROPERTY(VisibleAnywhere, Category = "RoadNet|Piece")
	TObjectPtr<UProceduralMeshComponent> SurfaceMesh;

	/** Last known LOCAL position of every id'd point — diffed after an edit to find which shared points moved. */
	UPROPERTY()
	TMap<FName, FVector> CachedIdPositions;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UTextRenderComponent>> PointLabels;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> FallbackMaterial;

	/** Diff the outline against CachedIdPositions, push moved shared points to neighbours, refresh the cache. */
	void SyncLinkedPoints();

	void RefreshCache();
	void UpdatePointLabels();
};
