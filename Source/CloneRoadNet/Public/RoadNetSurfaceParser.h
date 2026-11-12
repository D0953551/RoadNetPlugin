// Copyright KopherBit. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "RoadNetSurfaceTypes.h"

/** Reads and writes RoadNet Studio "roadnet-ue5-surface" exports. */
namespace RoadNetSurfaceParser
{
	/** Parse a *.surface.ue5.json file. reference[] and regions[] both become polygons. False + OutError on failure. */
	CLONEROADNET_API bool LoadFromFile(const FString& FilePath, FRoadNetSurfaceData& OutData, FString& OutError);

	/**
	 * Write edits back: reads SourceFile and saves the result to TargetFile.
	 *  - reference[] / regions[] entries whose id is in EditedPolygons get new "points" / "point_ids" (every point must
	 *    already carry an id);
	 *  - markings[] entries whose id is in EditedMarkings get new "boxes" (and "width_cm" when > 0);
	 *  - markings[] entries listed in RemovedMarkingIds are deleted (merged into another marking).
	 * Everything else (labels, untouched entries and numbers) is written back verbatim.
	 */
	CLONEROADNET_API bool WriteEdits(const FString& SourceFile, const FString& TargetFile,
		const TArray<FRoadNetSurfacePolygon>& EditedPolygons, const TArray<FRoadNetMarkingData>& EditedMarkings,
		const TSet<FString>& RemovedMarkingIds, FString& OutError);
}
