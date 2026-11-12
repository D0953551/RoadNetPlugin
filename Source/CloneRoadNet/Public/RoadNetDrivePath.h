// Copyright KopherBit. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "RoadNetDrivePath.generated.h"

class URoadNetOutlineComponent;
class ARoadNetTrafficManager;
class ULineBatchComponent;

/**
 * The waypoints of one lane or junction turn as an editable spline (created by RoadNetTrafficManager →
 * Create Editable Waypoints).
 *
 * Drag points in the viewport to fine-tune them; the manager's data (and its debug drawing) follows live, so Play
 * uses the new positions right away. Points can only be moved: adding or deleting points is undone, and the height
 * stays at the exported Z. Write the edits back with the manager's Export Json.
 *
 * The spline floats EditLift above the waypoints (and the manager's blue / purple lines) and every point is drawn in
 * white, so the editable paths stand out.
 */
UCLASS(NotPlaceable, hidecategories = (Rendering, Physics, Collision, LOD, Cooking, Replication, Input, HLOD, Networking))
class CLONEROADNET_API ARoadNetDrivePath : public AActor
{
	GENERATED_BODY()

public:
	ARoadNetDrivePath();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet|Path")
	FString Project;

	/** lanes[] / turns[] id. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet|Path")
	FString PathId;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet|Path")
	bool bTurn = false;

	/** Waypoint id of every spline point, in driving order. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet|Path")
	TArray<int32> WaypointIds;

	/** The manager whose data this path edits. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet|Path")
	TObjectPtr<ARoadNetTrafficManager> Manager;

	void Init(ARoadNetTrafficManager* InManager, const FString& InProject, const FString& InPathId, bool bInTurn, const TArray<int32>& InWaypointIds);

	/** World location of spline point Index. */
	FVector GetPointLocation(int32 Index) const;

	/** Put every point back on the manager's current waypoint locations. */
	void SyncFromManager();

	/** Height of the editable spline above the waypoints (cm). */
	static constexpr float EditLift = 60.0f;

protected:
	virtual void OnConstruction(const FTransform& Transform) override;

private:
	UPROPERTY(VisibleAnywhere, Category = "RoadNet|Path")
	TObjectPtr<URoadNetOutlineComponent> Path;

	/** White lines + a dot per waypoint (always visible in the editor, not only when selected). */
	UPROPERTY(VisibleAnywhere, Category = "RoadNet|Path")
	TObjectPtr<ULineBatchComponent> Visual;

	void DrawVisual();
};
