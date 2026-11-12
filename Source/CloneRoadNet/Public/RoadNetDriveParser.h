// Copyright KopherBit. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "RoadNetDriveTypes.h"

/** Which values of a FRoadNetDriveData changed and must be written back. */
struct FRoadNetDriveEdits
{
	/** waypoints[id].location */
	TSet<int32> Locations;
	/** waypoints[id].yaw */
	TSet<int32> Yaws;
	/** waypoints[id].s_cm */
	TSet<int32> Distances;
	/** lanes[i].length_cm (index into Data.Lanes) — the s_cm of the lane's last waypoint. */
	TSet<int32> LaneLengths;

	bool IsEmpty() const { return Locations.Num() == 0 && Yaws.Num() == 0 && Distances.Num() == 0 && LaneLengths.Num() == 0; }
};

/** Reads and writes RoadNet Studio "roadnet-ue5-drive" exports. */
namespace RoadNetDriveParser
{
	/** Parse a *.drive.ue5.json file (waypoints[], lanes[], turns[], signals[]). False + OutError on failure. */
	CLONEROADNET_API bool LoadFromFile(const FString& FilePath, FRoadNetDriveData& OutData, FString& OutError);

	/** Read SourceFile, replace the values listed in Edits with the ones in Data and save to TargetFile.
	    Everything else (and every untouched number) is written back verbatim. */
	CLONEROADNET_API bool WriteEdits(const FString& SourceFile, const FString& TargetFile, const FRoadNetDriveData& Data,
		const FRoadNetDriveEdits& Edits, FString& OutError);
}
