// Copyright KopherBit. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "RoadNetSurfaceTypes.h"
#include "RoadNetSurfaceMeshBuilder.h"

/** Road markings: export boxes ⇄ editable shapes, and shapes → flat paint geometry (map space, cm). */
namespace RoadNetMarkingBuilder
{
	/**
	 * Turn the export's markings into editable shapes:
	 *  - ribbon boxes → centre line + FRoadNetLineSetting (a marking with several boxes, e.g. double yellow, becomes
	 *    one centre line with LineCount = boxes);
	 *  - white_dash segments that line up are chained into ONE dashed line (dash length / gap measured from the data);
	 *  - crosswalk / grid → outline + pattern (crosswalk stripe count fitted with CrosswalkDefaults);
	 *  - anything else → filled outline.
	 */
	CLONEROADNET_API void MakeShapes(const TArray<FRoadNetMarkingData>& Markings, const FRoadNetCrosswalkSetting& CrosswalkDefaults,
		const FRoadNetGridSetting& GridDefaults, TArray<FRoadNetMarkingShape>& OutShapes);

	/**
	 * Paint geometry of a shape at PaintZ. Crosswalk bases go to OutBase (stripes then sit BaseLift higher).
	 * OutDroppedStripes (optional) = crosswalk stripes that fell outside the base. False when nothing was built.
	 */
	CLONEROADNET_API bool BuildShape(const FRoadNetMarkingShape& Shape, float PaintZ, const FColor& PaintColor, const FColor& BaseColor,
		FRoadNetMeshData& OutPaint, FRoadNetMeshData& OutBase, int32* OutDroppedStripes = nullptr);

	/** Export form of a shape: the boxes (points + metre UVs) at Z — painted ribbons for lines, the outline otherwise. */
	CLONEROADNET_API void ShapeToBoxes(const FRoadNetMarkingShape& Shape, float Z, TArray<FRoadNetMarkingBox>& OutBoxes);

	/** How many crosswalk stripes fit across the shape's outline with its width / gap. */
	CLONEROADNET_API int32 FitStripeCount(const FRoadNetMarkingShape& Shape);

	/** Bounds centre (XY) of the shape's points, Z = 0. */
	CLONEROADNET_API FVector ComputePivot(const TArray<FVector>& Points);

	/** CloneSegCapture class for a marking kind (LaneLineDashed, Crosswalk, ...). None for unknown kinds. */
	CLONEROADNET_API FName SegClassForKind(FName Kind);

	/** Lift of crosswalk stripes over the base (cm). */
	constexpr float BaseLift = 0.5f;
}
