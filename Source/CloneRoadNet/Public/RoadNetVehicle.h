// Copyright KopherBit. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "RoadNetDriver.h"
#include "RoadNetVehicle.generated.h"

class USceneComponent;
class USkeletalMesh;
class UPoseableMeshComponent;
class UStaticMesh;
class UStaticMeshComponent;
class UBoxComponent;

/**
 * A car of ARoadNetTrafficManager. Its Driver decides how hard to accelerate / brake from what the manager tells it
 * (Perception); the manager then moves it kinematically along the drive.json waypoints. A skeletal car mesh is shown as a poseable mesh so its wheel bones
 * (Wheel_Front_Left ...) can spin and steer without an animation blueprint. A box blocks queries (traces / lidar);
 * nothing simulates physics.
 */
UCLASS(NotPlaceable, hidecategories = (Physics, LOD, Cooking, Replication, Input, HLOD, Networking))
class CLONEROADNET_API ARoadNetVehicle : public AActor
{
	GENERATED_BODY()

public:
	ARoadNetVehicle();

	/** Use SkeletalMesh if set, else StaticMesh. MeshOffset places the mesh relative to the waypoint (ground, lane
	    centre). Paint (optional) goes to the vector parameters ParamNames of slots whose material name contains
	    one of SlotKeywords. */
	void SetupMesh(USkeletalMesh* SkeletalMesh, UStaticMesh* StaticMesh, const FTransform& MeshOffset,
		const FLinearColor* Paint, const TArray<FString>& SlotKeywords, const TArray<FName>& ParamNames);

	/** Bumper-to-bumper length of the mesh (0 if unknown). */
	float GetMeshLength() const { return MeshLength; }

	/** Spin the wheels by the distance driven and steer the front wheels from the heading change (degrees). */
	void UpdateWheels(float Distance, float YawDelta, float DeltaSeconds);

	/** Current speed (cm/s), mirrored from the manager for debugging. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	float Speed = 0.0f;

	/** Why the car is slowing down / waiting (Free, Follow, Red, Yellow, Junction, Yield, Blocked). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	FName State;

	/** This car's own brain (a copy of one of the manager's Drivers; its settings can be tweaked while playing). */
	UPROPERTY(EditAnywhere, Instanced, BlueprintReadOnly, Category = "RoadNet")
	TObjectPtr<URoadNetDriver> Driver;

	/** What the driver saw in the last frame. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet")
	FRoadNetPerception Perception;

	/** Hand this car to another driver (e.g. a rule-breaking one, or an external controller). */
	UFUNCTION(BlueprintCallable, Category = "RoadNet")
	void SetDriver(URoadNetDriver* NewDriver) { Driver = NewDriver; }

private:
	UPROPERTY(VisibleAnywhere, Category = "RoadNet")
	TObjectPtr<USceneComponent> SceneRoot;

	UPROPERTY(VisibleAnywhere, Category = "RoadNet")
	TObjectPtr<UPoseableMeshComponent> PoseableMesh;

	UPROPERTY(VisibleAnywhere, Category = "RoadNet")
	TObjectPtr<UStaticMeshComponent> StaticMeshComponent;

	UPROPERTY(VisibleAnywhere, Category = "RoadNet")
	TObjectPtr<UBoxComponent> Collision;

	struct FWheel
	{
		FName Bone;
		/** Reference-pose rotation in component space. */
		FQuat BaseRotation = FQuat::Identity;
		bool bFront = false;
	};
	TArray<FWheel> Wheels;

	float MeshLength = 0.0f;
	float WheelRadius = 35.0f;
	float WheelBase = 270.0f;
	/** Accumulated spin (radians) and current steering angle (degrees). */
	float SpinAngle = 0.0f;
	float SteerAngle = 0.0f;
};
