// Copyright KopherBit. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "RoadNetSurfaceTypes.h"

/** Reads and writes the RoadNet Studio v2 base (roadnet-ue5-base) and marking (roadnet-ue5-marking) layers. */
namespace RoadNetSurfaceParser
{
	/** Parse a *.base.ue5.json: labels[], reference[] and regions[] (both become polygons). Replaces OutData's
	    polygons / labels / project / SourceFile. False + OutError on failure. */
	CLONEROADNET_API bool LoadBase(const FString& FilePath, FRoadNetSurfaceData& OutData, FString& OutError);

	/** Parse a *.marking.ue5.json: colors and markings[]. Replaces OutData's markings / colours / MarkingSourceFile. */
	CLONEROADNET_API bool LoadMarking(const FString& FilePath, FRoadNetSurfaceData& OutData, FString& OutError);

	/**
	 * Write polygon edits back into a base file: reference[] / regions[] entries whose id is in EditedPolygons get new
	 * "points" / "point_ids" (every point must already carry an id). Everything else is written back verbatim.
	 */
	CLONEROADNET_API bool WritePolygonEdits(const FString& SourceFile, const FString& TargetFile,
		const TArray<FRoadNetSurfacePolygon>& EditedPolygons, FString& OutError);

	/**
	 * Write marking edits back into a marking file: entries whose id is in EditedMarkings get new "boxes" (and
	 * "width_cm" when > 0); entries listed in RemovedMarkingIds are deleted (merged into another marking).
	 */
	CLONEROADNET_API bool WriteMarkingEdits(const FString& SourceFile, const FString& TargetFile,
		const TArray<FRoadNetMarkingData>& EditedMarkings, const TSet<FString>& RemovedMarkingIds, FString& OutError);
}
