// Copyright KopherBit. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "RoadNetDriveTypes.h"
#include "RoadNetDriver.generated.h"

/**
 * What one car knows about its surroundings this frame, gathered by ARoadNetTrafficManager (the "world").
 * Distances are along the car's route, in cm; speeds in cm/s.
 */
USTRUCT(BlueprintType)
struct CLONEROADNET_API FRoadNetPerception
{
	GENERATED_BODY()

	// --- Self ---------------------------------------------------------------

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet|Self")
	float Speed = 0.0f;

	/** Bumper-to-bumper length. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet|Self")
	float Length = 480.0f;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet|Self")
	float DeltaSeconds = 0.0f;

	/** Speed limits ahead: X = distance to where the limit starts, Y = limit (cm/s). Only where the limit changes. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet|Self")
	TArray<FVector2D> SpeedLimits;

	// --- Car in front -------------------------------------------------------

	/** Bumper-to-bumper gap to the car in front on the route (very large if none in sight). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet|Leader")
	float LeaderGap = UE_BIG_NUMBER;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet|Leader")
	float LeaderSpeed = 0.0f;

	// --- Next junction ------------------------------------------------------

	/** A junction is in sight; the fields below describe it. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet|Junction")
	bool bJunctionAhead = false;

	/** Index of the turn this car will take (FRoadNetDriveData::Turns). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet|Junction")
	int32 Turn = INDEX_NONE;

	/** s (straight) / r / l / t (u-turn). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet|Junction")
	FName TurnDir;

	/** Signal id, or None at an unsignalised junction. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet|Junction")
	FName Signal;

	/** Light of this car's movement (Green when unsignalised). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet|Junction")
	ERoadNetLight Light = ERoadNetLight::Green;

	/** Front bumper → stop line (< 0 once over it). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet|Junction")
	float StopLineGap = UE_BIG_NUMBER;

	/** No car between this one and the stop line (cars behind another one usually just follow it). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet|Junction")
	bool bFirstInLine = false;

	/** This car holds the turn (see FRoadNetDriveCommand::bReserveJunction). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet|Junction")
	bool bReserved = false;

	/** Another car holds a turn crossing / merging with ours. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet|Junction")
	bool bTurnTaken = false;

	/** Seconds until the next higher-priority conflicting car reaches the junction (very large if none). Priority:
	    signals G over g over red; unsignalised straight over right over left. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet|Junction")
	float YieldEta = UE_BIG_NUMBER;

	/** Free space behind the nearest slow / stopped car after the junction exit (very large if free; < 0 if a car
	    stands inside the junction). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "RoadNet|Junction")
	float ExitRoom = UE_BIG_NUMBER;
};

/** A driver's decision for this frame. */
USTRUCT(BlueprintType)
struct CLONEROADNET_API FRoadNetDriveCommand
{
	GENERATED_BODY()

	/** cm/s² (the world clamps the speed at 0; cars never reverse). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet")
	float Acceleration = 0.0f;

	/** Shown on the vehicle (Free, Follow, Red, ...). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet")
	FName State;

	/** Claim the next junction's turn: conflicting cars see bTurnTaken until this car has left it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet")
	bool bReserveJunction = false;

	/** Give a claim back while still in front of the stop line (e.g. the light changed). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RoadNet")
	bool bReleaseJunction = false;
};

/**
 * The brain of one car. ARoadNetTrafficManager gives every new car its own copy of one of its Drivers (picked by
 * Weight), and each frame hands it a FRoadNetPerception; the driver answers with a FRoadNetDriveCommand.
 *
 * Subclass it (C++ or Blueprint, override Drive) for cars that behave differently, or assign one to a single car at
 * runtime with ARoadNetVehicle::SetDriver.
 */
UCLASS(Abstract, Blueprintable, BlueprintType, EditInlineNew, DefaultToInstanced, CollapseCategories)
class CLONEROADNET_API URoadNetDriver : public UObject
{
	GENERATED_BODY()

public:
	/** How often new cars get this driver, relative to the other Drivers of the manager. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Driver", meta = (ClampMin = "0.0"))
	float Weight = 1.0f;

	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category = "RoadNet")
	FRoadNetDriveCommand Drive(const FRoadNetPerception& Perception);
	virtual FRoadNetDriveCommand Drive_Implementation(const FRoadNetPerception& Perception) { return FRoadNetDriveCommand(); }
};

/**
 * A law-abiding driver: IDM car-following, slows down for lower speed limits ahead, stops at red / yellow, gives way
 * by priority, does not enter a junction it could not leave, and reserves its turn before entering.
 */
UCLASS(meta = (DisplayName = "Default Driver"))
class CLONEROADNET_API URoadNetDefaultDriver : public URoadNetDriver
{
	GENERATED_BODY()

public:
	/** Multiplier on the speed limits. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Driver", meta = (ClampMin = "0.1", ClampMax = "2.0"))
	float SpeedFactor = 1.0f;

	/** Acceleration (cm/s²). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Driver", meta = (ClampMin = "10.0"))
	float MaxAcceleration = 200.0f;

	/** Comfortable braking (cm/s²) — also used to slow down before curves and stop lines. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Driver", meta = (ClampMin = "10.0"))
	float ComfortDeceleration = 300.0f;

	/** Hardest braking allowed (cm/s²). At red / yellow a car that would need more than this drives on. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Driver", meta = (ClampMin = "10.0"))
	float MaxDeceleration = 800.0f;

	/** Gap kept to the car in front when stopped (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Driver", meta = (ClampMin = "0.0"))
	float MinGap = 250.0f;

	/** Time gap kept to the car in front while driving (s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Driver", meta = (ClampMin = "0.1"))
	float TimeHeadway = 1.5f;

	/** Give way to a higher-priority car that reaches the junction within this many seconds. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Driver", meta = (ClampMin = "0.0"))
	float YieldTime = 4.0f;

	/** Reserve the turn once the stop line is this much closer than the braking distance (cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Driver", meta = (ClampMin = "0.0"))
	float ReserveDistance = 1500.0f;

	virtual FRoadNetDriveCommand Drive_Implementation(const FRoadNetPerception& Perception) override;

protected:
	/** Go / stop at the next junction: the stop reason (None = drive on); sets the reservation flags of Out. */
	virtual FName DecideJunction(const FRoadNetPerception& P, FRoadNetDriveCommand& Out) const;

	/** Intelligent Driver Model acceleration towards V0 behind something at Gap moving at LeaderSpeed. */
	float Idm(float V, float V0, float Gap, float LeaderSpeed) const;
};
